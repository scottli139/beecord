// 节拍器服务状态机宿主单测：录音硬互斥、5B 独立发声、NVS 合并写与失败重试、
// 会话代数防旧回调串扰、音频失败重试、打断原因映射与无自动恢复、PCM 填充与铃/拍序列。
#include <string.h>

#include "../main/metronome/metronome_service.h"
#include "test.h"

typedef struct {
    bool rec_busy;
    bool beep_enabled; // 仅作全局提示音开关模拟对照：服务绝不读取它
    bool fail_stream_start;
    int stream_start_calls;
    int stream_stop_calls;
    int set_vol_calls;
    uint8_t last_vol;
    uint32_t last_session_id;

    bool has_stored;
    uint32_t stored_word;
    bool fail_save;
    int load_calls;
    int save_calls;
    int block_reason; // start_block_reason 附加阻断原因码（0=允许）
} fake_env_t;

static bool h_rec_busy(void *ctx)
{
    return ((fake_env_t *)ctx)->rec_busy;
}

static int h_stream_start(uint8_t vol, uint32_t sid, void *ctx)
{
    fake_env_t *e = ctx;
    e->stream_start_calls++;
    if (e->fail_stream_start) {
        return -1;
    }
    e->last_vol = vol;
    e->last_session_id = sid;
    return 0;
}

static void h_stream_request_stop(uint8_t reason, void *ctx)
{
    (void)reason;
    ((fake_env_t *)ctx)->stream_stop_calls++;
}

static int h_stream_set_vol(uint8_t vol, void *ctx)
{
    fake_env_t *e = ctx;
    e->set_vol_calls++;
    e->last_vol = vol;
    return 0;
}

static int h_store_load(uint32_t *out, void *ctx)
{
    fake_env_t *e = ctx;
    e->load_calls++;
    if (!e->has_stored) {
        return -1;
    }
    *out = e->stored_word;
    return 0;
}

static int h_store_save(uint32_t word, void *ctx)
{
    fake_env_t *e = ctx;
    e->save_calls++;
    if (e->fail_save) {
        return -1;
    }
    e->stored_word = word;
    e->has_stored = true;
    return 0;
}

static int h_start_block_reason(void *ctx)
{
    return ((fake_env_t *)ctx)->block_reason;
}

static void make_env(metronome_service_t *s, fake_env_t *e)
{
    memset(e, 0, sizeof(*e));
    e->beep_enabled = true;
    const metronome_service_hooks_t hooks = {
        .ctx = e,
        .rec_busy = h_rec_busy,
        .stream_start = h_stream_start,
        .stream_request_stop = h_stream_request_stop,
        .stream_set_vol = h_stream_set_vol,
        .store_load_u32 = h_store_load,
        .store_save_u32 = h_store_save,
        .start_block_reason = h_start_block_reason,
    };
    metronome_service_init(s, &hooks);
}

static void close_current(metronome_service_t *s)
{
    const uint32_t g = metronome_service_cur_gen(s);
    metronome_service_on_stream_closed(s, g, true, s->model.stop_reason, 0);
}

static void test_nvs_coalesce_and_reboot_load(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);
    CHECK_EQ_INT(s.model.bpm, 120);
    CHECK_EQ_INT(e.load_calls, 1);
    CHECK_EQ_INT(e.save_calls, 0);

    // 运行中连点 BPM/滑块、铃档、音量：绝不逐次写 NVS
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    metronome_service_on_stream_opened(&s, metronome_service_cur_gen(&s), 1000000ULL);
    for (int i = 0; i < 30; i++) {
        metronome_service_adjust_bpm(&s, 1);
        metronome_service_adjust_bpm(&s, -1);
    }
    metronome_service_set_bpm(&s, 137);
    metronome_service_set_meter_button(&s, 6);
    metronome_service_cycle_vol(&s); // 中 -> 高
    CHECK_EQ_INT(s.model.bpm, 137);
    CHECK_EQ_INT(s.model.beats_per_bar, 6);
    CHECK_EQ_INT(s.model.vol, METRONOME_VOL_HIGH);
    CHECK_EQ_INT(e.save_calls, 0);

    // 停止请求后等扬声器 close 完成才在流任务回调里合并写一次
    metronome_service_stop(&s, METRONOME_STOP_USER);
    CHECK_EQ_INT(e.save_calls, 0);
    close_current(&s);
    CHECK_EQ_INT(e.save_calls, 1);
    CHECK_EQ_INT(e.stored_word, metronome_model_pack_config(&s.model));

    // 重复 stop / 重复 close 回调 / 再次离页都不再重复写
    metronome_service_stop(&s, METRONOME_STOP_USER);
    close_current(&s);
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(e.save_calls, 1);

    // 重新 init（模拟重启加载 NVS）恢复全部参数
    metronome_service_t s2;
    metronome_service_init(&s2, &s.hooks);
    CHECK_EQ_INT(s2.model.bpm, 137);
    CHECK_EQ_INT(s2.model.beats_per_bar, 6);
    CHECK_EQ_INT(s2.model.accent_first, 1);
    CHECK_EQ_INT(s2.model.vol, METRONOME_VOL_HIGH);
    CHECK_EQ_INT(s2.model.state, METRONOME_STATE_STOPPED);

    // 停止态改参数后离页合并写一次
    metronome_service_set_bpm(&s2, 96);
    metronome_service_flush_on_leave(&s2);
    metronome_service_flush_on_leave(&s2);
    CHECK_EQ_INT(e.save_calls, 2);
    CHECK_EQ_INT(e.stored_word, metronome_model_pack_config(&s2.model));
}

static void test_store_failure_keeps_ram_and_retries(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);

    metronome_service_set_bpm(&s, 144);
    e.fail_save = true;
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(e.save_calls, 1);
    CHECK_EQ_INT(s.model.bpm, 144);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);

    // 下次离页重试仍失败：再试仍失败，RAM 不变；恢复成功后下一次离页落盘
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(e.save_calls, 2);
    e.fail_save = false;
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(e.save_calls, 3);
    CHECK_EQ_INT(e.stored_word, metronome_model_pack_config(&s.model));
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(e.save_calls, 3);

    // 损坏 NVS 字：回退默认参数不崩溃
    e.stored_word = 0x12345678u;
    e.has_stored = true;
    metronome_service_t s2;
    metronome_service_init(&s2, &s.hooks);
    CHECK_EQ_INT(s2.model.bpm, 120);
    CHECK_EQ_INT(s2.model.beats_per_bar, 4);
}

static void test_recording_hard_mutex(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);

    // 录音中/暂停中/起录占用统一由 rec_busy 表达：50 连点全拒，后端启动调用为 0
    e.rec_busy = true;
    for (int i = 0; i < 50; i++) {
        CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_BLOCKED_REC);
    }
    CHECK_EQ_INT(e.stream_start_calls, 0);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_RECORDING);
    // 阻断时仍允许预调参数
    CHECK(metronome_service_set_bpm(&s, 132));
    CHECK_EQ_INT(s.model.bpm, 132);

    // 录音结束也不自动恢复；用户手动点开始后才运行
    e.rec_busy = false;
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    CHECK(metronome_service_is_running(&s));
    CHECK(metronome_service_can_write(&s));

    // 运行中录音占用置位：can_write 立即为 false；停止后录音结束不自动恢复
    e.rec_busy = true;
    CHECK(!metronome_service_can_write(&s));
    metronome_service_stop(&s, METRONOME_STOP_RECORDING);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_RECORDING);
    close_current(&s);
    e.rec_busy = false;
    CHECK(!metronome_service_is_running(&s));
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_RECORDING);
    // 参数保留运行前的设定（132 与运行中改的参数）
    metronome_service_set_bpm(&s, 150);
    metronome_service_stop(&s, METRONOME_STOP_USER);
    metronome_service_flush_on_leave(&s);
    CHECK_EQ_INT(s.model.bpm, 150);
}

static void test_global_beep_switch_independent_5b(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);
    static int16_t pcm[1600];

    e.beep_enabled = false;
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    metronome_service_on_stream_opened(&s, metronome_service_cur_gen(&s), 0ULL);
    CHECK(metronome_service_is_running(&s));
    CHECK(metronome_service_can_write(&s));

    // 全局提示音关闭时节拍器 PCM 依然输出真实点击波形（非静音）
    metronome_service_render_pcm(&s, metronome_service_cur_gen(&s), 0, 1600, pcm);
    int32_t peak = 0;
    for (size_t i = 0; i < 1600; i++) {
        const int32_t a = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (a > peak) peak = a;
    }
    CHECK(peak > 5000);

    // 运行中来回切总开关：不停止、不重启会话、不改变相位
    const uint32_t gen = metronome_service_cur_gen(&s);
    const uint64_t bells = s.seq.bells_total + s.seq.clicks_total;
    e.beep_enabled = true;
    CHECK(metronome_service_is_running(&s));
    e.beep_enabled = false;
    CHECK(metronome_service_is_running(&s));
    CHECK_EQ_INT(metronome_service_cur_gen(&s), gen);
    CHECK_EQ_INT(e.stream_stop_calls, 0);
    CHECK_EQ_INT(s.seq.bells_total + s.seq.clicks_total, bells);
}

static void test_interrupt_reasons_no_resume_and_vol(void)
{
    static const metronome_stop_reason_t reasons[] = {
        METRONOME_STOP_SCREEN_OFF, METRONOME_STOP_MED_REMINDER, METRONOME_STOP_OVERLAY,
        METRONOME_STOP_LEAVE_PAGE, METRONOME_STOP_BEEP_PREEMPT, METRONOME_STOP_USER,
    };
    for (size_t i = 0; i < sizeof(reasons) / sizeof(reasons[0]); i++) {
        metronome_service_t s;
        fake_env_t e;
        make_env(&s, &e);
        CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
        metronome_service_on_stream_opened(&s, metronome_service_cur_gen(&s), 1000ULL);
        metronome_service_stop(&s, reasons[i]);
        close_current(&s);
        CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
        CHECK_EQ_INT(s.model.stop_reason, reasons[i]);
        CHECK_EQ_INT(s.model.audio_error, 0);
        // 打断后任何时间流逝都不自动恢复，参数保留
        float ph = -1.0f;
        CHECK(!metronome_service_get_visual(&s, 999999999ULL, &ph, NULL, NULL));
        CHECK(ph == 0.0f);
        CHECK_EQ_INT(s.model.bpm, 120);
        CHECK_EQ_INT(s.model.beats_per_bar, 4);
    }

    // 运行中音量三档循环通过 stream_set_vol 立即下发且不中断
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);
    metronome_service_start(&s);
    metronome_service_cycle_vol(&s);
    CHECK_EQ_INT(e.set_vol_calls, 1);
    CHECK_EQ_INT(e.last_vol, METRONOME_VOL_HIGH);
    CHECK_EQ_INT(s.model.vol, METRONOME_VOL_HIGH);
    CHECK(metronome_service_is_running(&s));
}

static void test_audio_error_retry_and_stale_generation(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);

    // 异步打开失败 -> audio_error=1 / STOP_AUDIO_ERROR / 主钮语义为可重试
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    const uint32_t g1 = metronome_service_cur_gen(&s);
    metronome_service_on_stream_closed(&s, g1, false, METRONOME_STOP_NONE, -1);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.audio_error, 1);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_AUDIO_ERROR);
    CHECK(!metronome_service_is_running(&s));

    // 点“重试”启动成功 -> 清错误进入 RUNNING
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    CHECK_EQ_INT(s.model.audio_error, 0);
    CHECK(metronome_service_is_running(&s));
    const uint32_t g2 = metronome_service_cur_gen(&s);
    CHECK(g2 != g1);
    metronome_service_on_stream_opened(&s, g2, 1000000ULL);
    CHECK(metronome_service_is_running(&s));

    // 旧会话 g1 迟到的 closed/opened 回调绝不污染当前会话
    metronome_service_on_stream_closed(&s, g1, false, METRONOME_STOP_AUDIO_ERROR, -99);
    metronome_service_on_stream_opened(&s, g1, 0ULL);
    CHECK(metronome_service_is_running(&s));
    CHECK_EQ_INT(s.model.audio_error, 0);

    // 快速 stop+start：g2 停止、新 g3 运行中收到 g2 迟到 closed 不干扰 g3
    metronome_service_stop(&s, METRONOME_STOP_USER);
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    const uint32_t g3 = metronome_service_cur_gen(&s);
    CHECK(g3 != g2);
    metronome_service_on_stream_closed(&s, g2, true, METRONOME_STOP_USER, 0);
    CHECK(metronome_service_is_running(&s));
    metronome_service_on_stream_opened(&s, g3, 2000000ULL);
    // 在会后 p=0 起 120 BPM（8000 样本/拍 = 0.5s/拍）：经过 0.25s = 4000 样本 -> φ≈0.5（但要求 seq 已排 beat 0/1）
    static int16_t tmp[1600];
    for (int i = 0; i < 12; i++) metronome_service_render_pcm(&s, g3, (uint64_t)i * 1600u, 1600, tmp);
    uint8_t bidx = 0;
    float ph = 0.0f;
    CHECK(metronome_service_get_visual(&s, 2000000ULL + 250000ULL, &ph, &bidx, NULL));
    CHECK(ph > 0.49f && ph < 0.51f);
    CHECK_EQ_INT(bidx, 0);

    // stream_start 同步立即失败
    e.fail_stream_start = true;
    metronome_service_stop(&s, METRONOME_STOP_USER);
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_AUDIO_ERROR);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.audio_error, 1);
    CHECK_EQ_INT(s.live_gen, 0u);

    // 开前被停止水位取消（opened=false、err=0）：正常取消，不进入音频错误态
    e.fail_stream_start = false;
    metronome_service_start(&s);
    const uint32_t gc = metronome_service_cur_gen(&s);
    metronome_service_stop(&s, METRONOME_STOP_USER);
    metronome_service_on_stream_closed(&s, gc, false, METRONOME_STOP_USER, 0);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_USER);
    CHECK_EQ_INT(s.model.audio_error, 0);
    CHECK_EQ_INT(s.live_gen, 0u);
}

static void test_live_meter_and_bell_pattern(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);
    static int16_t buf[1600];

    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    const uint32_t gen = metronome_service_cur_gen(&s);
    metronome_service_on_stream_opened(&s, gen, 0ULL);

    // 拉满 8 小节 4/4（32 拍 ≈ 16s = 256000 样本）验证 4 拍 1 铃规律
    for (int i = 0; i < 160; i++) { // 160*1600 = 256000 样本 -> 恰好排入拍 0..31（32 拍 = 8 小节）
        metronome_service_render_pcm(&s, gen, 0, 1600, buf);
    }
    CHECK_EQ_INT(s.seq.bells_total, 8);
    CHECK_EQ_INT(s.seq.clicks_total, 24);

    // 切到无铃（保留 4 拍循环）：过边界后新拍全部普通 click 不敲铃
    metronome_service_set_meter_button(&s, 0);
    CHECK_EQ_INT(s.model.beats_per_bar, 4);
    CHECK_EQ_INT(s.model.accent_first, 0);
    const uint64_t bells_before = s.seq.bells_total;
    const uint64_t clicks_before = s.seq.clicks_total;
    for (int i = 0; i < 90; i++) { // 144000 样本 = 18 拍，确保越过 pending 边界后有大量纯拍
        metronome_service_render_pcm(&s, gen, 0, 1600, buf);
    }
    // 切换点边界处最后一小节可能含 1 次旧铃；之后至少 14 拍绝不再有新铃
    const uint64_t new_clicks = s.seq.clicks_total - clicks_before;
    CHECK(new_clicks >= 15u);
    CHECK(s.seq.bells_total - bells_before <= 1u);

    // 切 3 拍铃开：相邻新小节首个发声为铃，且与视觉 beat_index=0 的样本位置完全重合
    metronome_service_set_meter_button(&s, 3);
    CHECK_EQ_INT(s.model.beats_per_bar, 3);
    CHECK_EQ_INT(s.model.accent_first, 1);
    // 一次拉 64 拍，用 seq ring 核对每个 beat_index==0 的拍与 bell 触发顺序一致
    // 直接拉一小批一批检查 ring 中 bar=3, offset 生效后的连续 3 拍：
    uint64_t prev_bells = s.seq.bells_total;
    bool saw_bar3_bell = false;
    for (int step = 0; step < 120 && !saw_bar3_bell; step++) {
        metronome_service_render_pcm(&s, gen, 0, 1600, buf);
        if (s.seq.bells_total > prev_bells) {
            // 本次新触发的铃应对应某个 beat_index==0 的边界：检查 ring 最新拍 beat_index==0
            uint8_t bidx = 0xFF;
            const metronome_seq_beat_t *e = NULL;
            const uint32_t newest = (s.seq.ring_head + METRONOME_SEQ_RING_CAP - 1u) %
                                    METRONOME_SEQ_RING_CAP;
            e = &s.seq.ring[newest];
            (void)metronome_seq_phase_at(&s.seq, e->start_pos, &bidx);
            if (bidx == 0) saw_bar3_bell = true;
        }
        prev_bells = s.seq.bells_total;
    }
    CHECK(saw_bar3_bell);
}

static void test_screen_off_start_block(void)
{
    metronome_service_t s;
    fake_env_t e;
    make_env(&s, &e);

    // 熄屏时 start 在 service 入口即拒：不触发后端 stream_start、不开扬声器、不写 NVS
    e.block_reason = (int)METRONOME_STOP_SCREEN_OFF;
    for (int i = 0; i < 5; i++) {
        CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_BLOCKED_SCREEN);
    }
    CHECK_EQ_INT(e.stream_start_calls, 0);
    CHECK_EQ_INT(e.stream_stop_calls, 0);
    CHECK_EQ_INT(e.save_calls, 0);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_SCREEN_OFF);
    CHECK(!metronome_service_is_running(&s));

    // 录音与熄屏同时占用时录音优先（BLOCKED_REC + RECORDING 原因）
    e.rec_busy = true;
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_BLOCKED_REC);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_RECORDING);
    CHECK_EQ_INT(e.stream_start_calls, 0);
    e.rec_busy = false;

    // 亮屏后手动 start 正常打开一次扬声器；已运行时遇熄屏阻断也立即停止
    e.block_reason = 0;
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_OK);
    CHECK_EQ_INT(e.stream_start_calls, 1);
    CHECK(metronome_service_is_running(&s));
    e.block_reason = (int)METRONOME_STOP_SCREEN_OFF;
    CHECK_EQ_INT(metronome_service_start(&s), METRONOME_START_BLOCKED_SCREEN);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(e.stream_start_calls, 1);
    close_current(&s);
    CHECK_EQ_INT(s.model.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(s.model.stop_reason, METRONOME_STOP_SCREEN_OFF);
}

int main(void)
{
    RUN_TEST(test_screen_off_start_block);
    RUN_TEST(test_nvs_coalesce_and_reboot_load);
    RUN_TEST(test_store_failure_keeps_ram_and_retries);
    RUN_TEST(test_recording_hard_mutex);
    RUN_TEST(test_global_beep_switch_independent_5b);
    RUN_TEST(test_interrupt_reasons_no_resume_and_vol);
    RUN_TEST(test_audio_error_retry_and_stale_generation);
    RUN_TEST(test_live_meter_and_bell_pattern);
    return test_report();
}
