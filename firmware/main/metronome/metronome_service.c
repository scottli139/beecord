#include "metronome_service.h"

#include <string.h>

static bool rec_busy_now(metronome_service_t *s)
{
    return (s->hooks.rec_busy != NULL) && s->hooks.rec_busy(s->hooks.ctx);
}

static void persist_once(metronome_service_t *s)
{
    if (!s->cfg_dirty || s->hooks.store_save_u32 == NULL) {
        return;
    }
    const uint32_t word = metronome_model_pack_config(&s->model);
    s->stat_store_saves++;
    if (s->hooks.store_save_u32(word, s->hooks.ctx) == 0) {
        s->cfg_dirty = false;
        s->need_flush_on_close = false;
    }
}

static uint32_t next_gen(uint32_t cur)
{
    cur++;
    return cur == 0u ? 1u : cur;
}

void metronome_service_init(metronome_service_t *s, const metronome_service_hooks_t *hooks)
{
    if (s == NULL) {
        return;
    }
    memset(s, 0, sizeof(*s));
    metronome_model_init(&s->model);
    if (hooks != NULL) {
        s->hooks = *hooks;
    }
    if (s->hooks.store_load_u32 != NULL) {
        uint32_t word = 0;
        if (s->hooks.store_load_u32(&word, s->hooks.ctx) == 0) {
            (void)metronome_model_apply_config_u32(&s->model, word);
        }
    }
    metronome_seq_init(&s->seq, s->model.bpm, s->model.beats_per_bar, s->model.accent_first);
}

metronome_start_result_t metronome_service_start(metronome_service_t *s)
{
    if (s == NULL) {
        return METRONOME_START_AUDIO_ERROR;
    }
    if (rec_busy_now(s)) {
        s->stat_blocked_rec++;
        metronome_model_stop(&s->model, METRONOME_STOP_RECORDING);
        return METRONOME_START_BLOCKED_REC;
    }
    if (s->hooks.start_block_reason != NULL) {
        const int br = s->hooks.start_block_reason(s->hooks.ctx);
        if (br != 0) {
            metronome_model_stop(&s->model, (metronome_stop_reason_t)br);
            if (br == (int)METRONOME_STOP_RECORDING) {
                s->stat_blocked_rec++;
                return METRONOME_START_BLOCKED_REC;
            }
            return METRONOME_START_BLOCKED_SCREEN;
        }
    }
    if (s->model.state == METRONOME_STATE_RUNNING) {
        return METRONOME_START_OK;
    }
    if (s->hooks.stream_start == NULL) {
        metronome_model_stop(&s->model, METRONOME_STOP_AUDIO_ERROR);
        return METRONOME_START_AUDIO_ERROR;
    }

    const uint32_t gen = next_gen(s->cur_gen);
    // 先推进代数与模型态再发非阻塞启动请求：即便对端立刻回调，代数与状态也已就位。
    s->cur_gen = gen;
    s->live_gen = gen;
    s->anchor_valid = false;
    s->t_postlead0_us = 0;
    s->need_flush_on_close = true;
    metronome_seq_init(&s->seq, s->model.bpm, s->model.beats_per_bar, s->model.accent_first);
    (void)metronome_model_start(&s->model, false);

    if (s->hooks.stream_start(s->model.vol, gen, s->hooks.ctx) != 0) {
        s->live_gen = 0u;
        s->need_flush_on_close = false;
        s->anchor_valid = false;
        metronome_model_stop(&s->model, METRONOME_STOP_AUDIO_ERROR);
        return METRONOME_START_AUDIO_ERROR;
    }

    s->stat_start_calls++;
    return METRONOME_START_OK;
}

void metronome_service_stop(metronome_service_t *s, metronome_stop_reason_t reason)
{
    if (s == NULL) {
        return;
    }
    metronome_model_stop(&s->model, reason);
    s->anchor_valid = false;
    s->t_postlead0_us = 0;
    if (s->hooks.stream_request_stop != NULL) {
        s->hooks.stream_request_stop((uint8_t)reason, s->hooks.ctx);
    }
    if (s->live_gen == 0u) {
        s->need_flush_on_close = false;
        persist_once(s);
    } else {
        s->need_flush_on_close = true;
    }
}

void metronome_service_flush_on_leave(metronome_service_t *s)
{
    if (s == NULL) {
        return;
    }
    persist_once(s);
}

bool metronome_service_set_bpm(metronome_service_t *s, int32_t bpm)
{
    if (s == NULL) {
        return false;
    }
    if (!metronome_model_set_bpm(&s->model, bpm)) {
        return false;
    }
    metronome_seq_set_bpm(&s->seq, s->model.bpm);
    s->cfg_dirty = true;
    return true;
}

bool metronome_service_adjust_bpm(metronome_service_t *s, int32_t delta)
{
    if (s == NULL) {
        return false;
    }
    if (!metronome_model_adjust_bpm(&s->model, delta)) {
        return false;
    }
    metronome_seq_set_bpm(&s->seq, s->model.bpm);
    s->cfg_dirty = true;
    return true;
}

bool metronome_service_set_meter_button(metronome_service_t *s, uint8_t lever)
{
    if (s == NULL) {
        return false;
    }
    if (lever != 0u && lever != 2u && lever != 3u && lever != 4u && lever != 6u) {
        return false;
    }
    const uint8_t old_bar = s->model.beats_per_bar;
    const uint8_t old_accent = s->model.accent_first;
    (void)metronome_model_set_meter_button(&s->model, lever);
    if (s->model.beats_per_bar == old_bar && s->model.accent_first == old_accent) {
        return true; // 当前档重复点击为纯 no-op，不重置小节相位、不写脏标记
    }
    metronome_seq_set_meter(&s->seq, s->model.beats_per_bar, s->model.accent_first);
    s->cfg_dirty = true;
    return true;
}

void metronome_service_cycle_vol(metronome_service_t *s)
{
    if (s == NULL) {
        return;
    }
    metronome_model_cycle_vol(&s->model);
    s->cfg_dirty = true;
    if (s->model.state == METRONOME_STATE_RUNNING && s->hooks.stream_set_vol != NULL) {
        (void)s->hooks.stream_set_vol(s->model.vol, s->hooks.ctx);
    }
}

bool metronome_service_is_running(const metronome_service_t *s)
{
    return s != NULL && s->model.state == METRONOME_STATE_RUNNING;
}

uint32_t metronome_service_cur_gen(const metronome_service_t *s)
{
    return s != NULL ? s->cur_gen : 0u;
}

void metronome_service_on_stream_opened(metronome_service_t *s, uint32_t session_id,
                                        uint64_t t_postlead0_us)
{
    if (s == NULL || session_id != s->cur_gen ||
        s->model.state != METRONOME_STATE_RUNNING) {
        return;
    }
    s->t_postlead0_us = t_postlead0_us;
    s->anchor_valid = true;
}

void metronome_service_on_stream_closed(metronome_service_t *s, uint32_t session_id,
                                        bool opened, int stop_reason, int stream_err)
{
    if (s == NULL) {
        return;
    }
    if (session_id != s->cur_gen) {
        // 旧会话迟到回调：若正是当前 live_gen 持有者则释放 live 计数并做该会话收尾，不改新会话模型状态。
        if (session_id == s->live_gen) {
            s->live_gen = 0u;
        }
        return;
    }

    // opened=false 且 stream_err==0 表示开前被停止水位取消（正常取消，非音频故障）；
    // 只有实际写流错误或明确音频打开失败才算失败。
    const bool failed = stream_err != 0 || stop_reason == METRONOME_STOP_AUDIO_ERROR;
    (void)opened;
    if (s->model.state == METRONOME_STATE_RUNNING || failed) {
        if (failed) {
            metronome_model_stop(&s->model, METRONOME_STOP_AUDIO_ERROR);
        } else {
            metronome_stop_reason_t r = (metronome_stop_reason_t)stop_reason;
            if (r == METRONOME_STOP_NONE || r == METRONOME_STOP_AUDIO_ERROR) {
                r = METRONOME_STOP_USER;
            }
            metronome_model_stop(&s->model, r);
        }
    }
    if (session_id == s->live_gen) {
        s->live_gen = 0u;
    }
    s->anchor_valid = false;
    s->t_postlead0_us = 0;

    // 正常停止合并写一次 NVS（本回调运行于流任务，不在 LVGL 线程做 Flash 写）。
    // 音频打开失败且参数未脏时不写；若失败前用户刚改过参数，仍合并保存一次参数。
    if (s->need_flush_on_close || s->cfg_dirty) {
        s->need_flush_on_close = false;
        persist_once(s);
    }
}

bool metronome_service_can_write(const metronome_service_t *s)
{
    if (s == NULL || s->model.state != METRONOME_STATE_RUNNING) {
        return false;
    }
    return !rec_busy_now((metronome_service_t *)s);
}

size_t metronome_service_render_pcm(metronome_service_t *s, uint32_t session_id,
                                    uint64_t stream_pos, size_t max_samples, int16_t *out)
{
    if (s == NULL || out == NULL || max_samples == 0u) {
        return 0;
    }
    if (session_id != s->cur_gen || s->model.state != METRONOME_STATE_RUNNING) {
        memset(out, 0, max_samples * sizeof(int16_t));
        return max_samples;
    }
    // 正常流循环严格顺序消费：seq.cursor == stream_pos。若遇外部异常跳位，仍按顺序流推进不回头。
    (void)stream_pos;
    return metronome_seq_pull(&s->seq, out, max_samples);
}

bool metronome_service_get_visual(const metronome_service_t *s, uint64_t now_us,
                                  float *out_phase_beats, uint8_t *out_beat_index,
                                  float *out_angle_deg)
{
    if (s == NULL) {
        return false;
    }
    const bool running = metronome_service_is_running(s);
    float phase = 0.0f;
    uint8_t beat_index = 0u;
    if (running) {
        uint64_t audible_samples = 0;
        if (s->anchor_valid && now_us > s->t_postlead0_us) {
            audible_samples = ((now_us - s->t_postlead0_us) * METRONOME_SAMPLE_RATE) /
                              1000000ULL;
        }
        phase = metronome_seq_phase_at(&s->seq, audible_samples, &beat_index);
    } else {
        beat_index = 0u;
    }
    if (out_phase_beats != NULL) {
        *out_phase_beats = phase;
    }
    if (out_beat_index != NULL) {
        *out_beat_index = beat_index;
    }
    if (out_angle_deg != NULL) {
        *out_angle_deg = running ? metronome_pendulum_angle_deg(phase) : 0.0f;
    }
    return running;
}
