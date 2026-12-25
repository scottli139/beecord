#include "metronome_runtime.h"

#include <stdatomic.h>

#include "metronome_service.h"
#include "screen_pwr.h"
#include "ui_rec.h"

#ifdef ESP_PLATFORM
#include "beep_play.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "metronome_store_esp.h"
#else
#include <pthread.h>
#include "audio/buzz_recorder.h"
#endif

static metronome_service_t s_svc;
static bool s_inited;

#ifdef ESP_PLATFORM
static SemaphoreHandle_t s_mu;

static void rt_lock_init_once(void)
{
    if (s_mu == NULL) {
        s_mu = xSemaphoreCreateRecursiveMutex();
    }
}

static void rt_lock(void)
{
    rt_lock_init_once();
    if (s_mu != NULL) {
        (void)xSemaphoreTakeRecursive(s_mu, portMAX_DELAY);
    }
}

static void rt_unlock(void)
{
    if (s_mu != NULL) {
        (void)xSemaphoreGiveRecursive(s_mu);
    }
}
#else
static pthread_mutex_t s_mu;
static bool s_mu_ready;

static void rt_lock_init_once(void)
{
    if (!s_mu_ready) {
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
        (void)pthread_mutex_init(&s_mu, &attr);
        pthread_mutexattr_destroy(&attr);
        s_mu_ready = true;
    }
}

static void rt_lock(void)
{
    rt_lock_init_once();
    (void)pthread_mutex_lock(&s_mu);
}

static void rt_unlock(void)
{
    (void)pthread_mutex_unlock(&s_mu);
}
#endif

// 供流写临界段内 stop_check 无锁读取的镜像（只存原子变量，绝不取 s_mu）。
static atomic_bool s_rt_running = ATOMIC_VAR_INIT(false);
static atomic_int s_rt_stop_reason = ATOMIC_VAR_INIT(METRONOME_STOP_USER);
static bool s_hold_applied;

static void sync_mirrors_locked(void)
{
    const bool running = metronome_service_is_running(&s_svc);
    int r = s_svc.model.stop_reason;
    if (r == METRONOME_STOP_NONE) {
        r = METRONOME_STOP_USER;
    }
    atomic_store_explicit(&s_rt_running, running, memory_order_relaxed);
    atomic_store_explicit(&s_rt_stop_reason, r, memory_order_relaxed);

    if (running != s_hold_applied) {
        // screen_pwr_set_keep_awake_hold 为纯原子位操作，不取 LVGL 锁、不调 trigger_activity。
        screen_pwr_set_keep_awake_hold(SCREEN_PWR_HOLD_METRONOME, running);
        s_hold_applied = running;
    }
}

static bool rt_rec_busy(void *ctx)
{
    (void)ctx;
    return ui_rec_is_rec_busy_or_starting();
}

static int rt_start_block_reason(void *ctx)
{
    (void)ctx;
    if (screen_pwr_is_off()) {
        return (int)METRONOME_STOP_SCREEN_OFF;
    }
    return 0;
}

static int h_stream_set_vol(uint8_t vol_level, void *ctx)
{
    (void)ctx;
#ifdef ESP_PLATFORM
    const esp_err_t ret = beep_play_stream_set_vol_pct(
        (int)metronome_model_vol_to_codec_vol(vol_level));
    return ret == ESP_OK ? 0 : -1;
#else
    (void)vol_level;
    return 0;
#endif
}

#ifdef ESP_PLATFORM
static int h_stream_start(uint8_t vol_level, uint32_t session_id, void *ctx)
{
    (void)ctx;
    return beep_play_stream_start((int)metronome_model_vol_to_codec_vol(vol_level),
                                  session_id) == ESP_OK
               ? 0
               : -1;
}

static void h_stream_request_stop(uint8_t stop_reason, void *ctx)
{
    (void)ctx;
    beep_play_stream_request_stop((int)stop_reason);
}

static int h_store_load(uint32_t *out, void *ctx)
{
    (void)ctx;
    return metronome_store_esp_load_u32(out);
}

static int h_store_save(uint32_t word, void *ctx)
{
    (void)ctx;
    return metronome_store_esp_save_u32(word);
}

static int esp_cbs_stop_check(void *ctx)
{
    (void)ctx;
    // 在 s_spk_mux 内被调用：只读原子与录音占用内存字段，绝不获取 s_mu / LVGL / med 锁。
    if (rt_rec_busy(NULL)) {
        return METRONOME_STOP_RECORDING;
    }
    if (screen_pwr_is_off()) {
        return METRONOME_STOP_SCREEN_OFF;
    }
    if (!atomic_load_explicit(&s_rt_running, memory_order_relaxed)) {
        const int r = atomic_load_explicit(&s_rt_stop_reason, memory_order_relaxed);
        return r != 0 ? r : METRONOME_STOP_USER;
    }
    return 0;
}

static size_t esp_cbs_fill(uint32_t session_id, uint64_t stream_pos, size_t max_samples,
                           int16_t *out, void *ctx)
{
    (void)ctx;
    rt_lock();
    const size_t n = metronome_service_render_pcm(&s_svc, session_id, stream_pos,
                                                  max_samples, out);
    rt_unlock();
    return n;
}

static void esp_cbs_on_opened(uint32_t session_id, uint64_t t_postlead0_us, void *ctx)
{
    (void)ctx;
    rt_lock();
    metronome_service_on_stream_opened(&s_svc, session_id, t_postlead0_us);
    sync_mirrors_locked();
    rt_unlock();
}

static void esp_cbs_on_closed(uint32_t session_id, bool opened, int stop_reason,
                              esp_err_t err, void *ctx)
{
    (void)ctx;
    rt_lock();
    metronome_service_on_stream_closed(&s_svc, session_id, opened, stop_reason, (int)err);
    sync_mirrors_locked();
    rt_unlock();
}
#else
// ---------- 仿真假流后端：用真实 metronome_service 与 seq 驱动音序器拍点环 ----------
static uint32_t s_sim_store_word;
static bool s_sim_has_store;
static bool s_sim_store_fail;
static bool s_sim_pending_open;
static uint32_t s_sim_pending_gen;
static bool s_sim_stream_active;
static uint32_t s_sim_stream_gen;
static bool s_sim_stop_requested;
static uint64_t s_sim_anchor_us;
static uint64_t s_sim_written_samples;
static bool s_sim_fail_open_once;
static uint32_t s_sim_stream_start_calls;
static uint32_t s_sim_opened_count;

static int sim_stream_start(uint8_t vol_level, uint32_t session_id, void *ctx)
{
    (void)vol_level;
    (void)ctx;
    s_sim_stream_start_calls++;
    s_sim_pending_open = true;
    s_sim_pending_gen = session_id;
    return 0;
}

static void sim_stream_request_stop(uint8_t stop_reason, void *ctx)
{
    (void)stop_reason;
    (void)ctx;
    s_sim_stop_requested = true;
}

static int sim_store_load(uint32_t *out, void *ctx)
{
    (void)ctx;
    if (!s_sim_has_store) {
        return -1;
    }
    *out = s_sim_store_word;
    return 0;
}

static int sim_store_save(uint32_t word, void *ctx)
{
    (void)ctx;
    if (s_sim_store_fail) {
        return -1;
    }
    s_sim_store_word = word;
    s_sim_has_store = true;
    return 0;
}

static void sim_close_active_locked(void)
{
    if (!s_sim_stream_active) {
        return;
    }
    const uint32_t g = s_sim_stream_gen;
    s_sim_stream_active = false;
    s_sim_stop_requested = false;
    metronome_service_on_stream_closed(&s_svc, g, true, s_svc.model.stop_reason, 0);
    sync_mirrors_locked();
}
#endif

void metronome_app_init(void)
{
    rt_lock();
    if (!s_inited) {
        metronome_pcm_init();
        const metronome_service_hooks_t hooks = {
            .ctx = NULL,
            .rec_busy = rt_rec_busy,
            .start_block_reason = rt_start_block_reason,
#ifdef ESP_PLATFORM
            .stream_start = h_stream_start,
            .stream_request_stop = h_stream_request_stop,
#else
            .stream_start = sim_stream_start,
            .stream_request_stop = sim_stream_request_stop,
#endif
            .stream_set_vol = h_stream_set_vol,
#ifdef ESP_PLATFORM
            .store_load_u32 = h_store_load,
            .store_save_u32 = h_store_save,
#else
            .store_load_u32 = sim_store_load,
            .store_save_u32 = sim_store_save,
#endif
        };
#ifdef ESP_PLATFORM
        const beep_play_stream_cbs_t stream_cbs = {
            .stop_check = esp_cbs_stop_check,
            .fill = esp_cbs_fill,
            .on_opened = esp_cbs_on_opened,
            .on_closed = esp_cbs_on_closed,
            .ctx = NULL,
        };
        (void)beep_play_stream_init(&stream_cbs);
#endif
        metronome_service_init(&s_svc, &hooks);
        s_hold_applied = false;
        sync_mirrors_locked();
        s_inited = true;
    }
    rt_unlock();
}

metronome_model_t metronome_app_model(void)
{
    rt_lock();
    metronome_app_init(); // 幂等，内部递归锁安全
    metronome_model_t m = s_svc.model;
    rt_unlock();
    return m;
}

bool metronome_app_is_running_atomic(void)
{
    return atomic_load_explicit(&s_rt_running, memory_order_relaxed);
}

metronome_start_result_t metronome_app_start(void)
{
    rt_lock();
    metronome_app_init();
    const metronome_start_result_t r = metronome_service_start(&s_svc);
    sync_mirrors_locked();
    rt_unlock();
    return r;
}

void metronome_app_stop(metronome_stop_reason_t reason)
{
    rt_lock();
    metronome_app_init();
    metronome_service_stop(&s_svc, reason);
    sync_mirrors_locked();
#ifndef ESP_PLATFORM
    sim_close_active_locked();
#endif
    rt_unlock();
}

void metronome_app_leave_page(void)
{
    rt_lock();
    metronome_app_init();
    if (metronome_service_is_running(&s_svc)) {
        metronome_service_stop(&s_svc, METRONOME_STOP_LEAVE_PAGE);
        sync_mirrors_locked();
    }
#ifndef ESP_PLATFORM
    sim_close_active_locked();
#endif
    // 运行中的会话由流任务 on_closed（非 LVGL 线程）合并写一次；停止态离页（含停止态调参）在此写一次。
    if (!s_svc.need_flush_on_close) {
        metronome_service_flush_on_leave(&s_svc);
    }
    rt_unlock();
}

void metronome_app_flush_on_leave(void)
{
    rt_lock();
    metronome_app_init();
    metronome_service_flush_on_leave(&s_svc);
    rt_unlock();
}

void metronome_app_stop_sync_for_recording(uint32_t timeout_ms)
{
#ifndef ESP_PLATFORM
    (void)timeout_ms;
#endif
    rt_lock();
    metronome_app_init();
    metronome_service_stop(&s_svc, METRONOME_STOP_RECORDING);
    sync_mirrors_locked();
    rt_unlock();

#ifdef ESP_PLATFORM
    // 在 s_mu 外有界等待流任务 close 与 on_closed（流任务内部回调需要拿 s_mu）。
    (void)beep_play_stream_stop_sync((int)METRONOME_STOP_RECORDING, timeout_ms);
#else
    rt_lock();
    sim_close_active_locked();
    rt_unlock();
#endif
}

void metronome_app_on_screen_turning_off(void)
{
    rt_lock();
    metronome_app_init();
    const bool need = metronome_service_is_running(&s_svc);
    rt_unlock();
    if (need) {
        // 手动 PWR / 自动熄屏 / 调试熄屏统一以 SCREEN_OFF 停并确认关闭（有界 150ms）。
        metronome_app_stop(METRONOME_STOP_SCREEN_OFF);
#ifdef ESP_PLATFORM
        (void)beep_play_stream_stop_sync((int)METRONOME_STOP_SCREEN_OFF, 150u);
#endif
    }
}

bool metronome_app_set_bpm(int32_t bpm)
{
    rt_lock();
    metronome_app_init();
    const bool changed = metronome_service_set_bpm(&s_svc, bpm);
    rt_unlock();
    return changed;
}

bool metronome_app_adjust_bpm(int32_t delta)
{
    rt_lock();
    metronome_app_init();
    const bool changed = metronome_service_adjust_bpm(&s_svc, delta);
    rt_unlock();
    return changed;
}

bool metronome_app_set_meter_button(uint8_t lever)
{
    rt_lock();
    metronome_app_init();
    const bool ok = metronome_service_set_meter_button(&s_svc, lever);
    rt_unlock();
    return ok;
}

void metronome_app_cycle_vol(void)
{
    rt_lock();
    metronome_app_init();
    metronome_service_cycle_vol(&s_svc);
    rt_unlock();
}

bool metronome_app_get_visual(uint64_t now_us, float *out_phase_beats,
                              uint8_t *out_beat_index, float *out_angle_deg)
{
    rt_lock();
    metronome_app_init();
    const bool running = metronome_service_get_visual(&s_svc, now_us, out_phase_beats,
                                                      out_beat_index, out_angle_deg);
    rt_unlock();
    return running;
}

bool metronome_app_rec_busy(void)
{
    return rt_rec_busy(NULL);
}

uint32_t metronome_app_store_save_count(void)
{
    rt_lock();
    metronome_app_init();
    const uint32_t n = s_svc.stat_store_saves;
    rt_unlock();
    return n;
}

void metronome_app_seq_counts(uint64_t *bells, uint64_t *clicks)
{
    rt_lock();
    metronome_app_init();
    if (bells != NULL) *bells = s_svc.seq.bells_total;
    if (clicks != NULL) *clicks = s_svc.seq.clicks_total;
    rt_unlock();
}

#ifndef ESP_PLATFORM
void metronome_app_sim_pump(uint64_t now_us)
{
    rt_lock();
    metronome_app_init();
    if (s_sim_pending_open) {
        if (s_sim_stream_active) {
            sim_close_active_locked();
        }
        const uint32_t g = s_sim_pending_gen;
        s_sim_pending_open = false;
        if (metronome_service_is_running(&s_svc) && s_svc.cur_gen == g) {
            if (s_sim_fail_open_once) {
                s_sim_fail_open_once = false;
                metronome_service_on_stream_closed(&s_svc, g, false,
                                                   METRONOME_STOP_AUDIO_ERROR, -1);
                sync_mirrors_locked();
            } else {
                s_sim_stream_active = true;
                s_sim_stream_gen = g;
                s_sim_stop_requested = false;
                s_sim_anchor_us = now_us;
                s_sim_written_samples = 0;
                s_sim_opened_count++;
                metronome_service_on_stream_opened(&s_svc, g, now_us);
                sync_mirrors_locked();
            }
        } else {
            // 开前被取消：回调正常取消（不置 audio_error），释放 live_gen 与合并写。
            metronome_service_on_stream_closed(&s_svc, g, false,
                                               s_svc.model.stop_reason, 0);
            sync_mirrors_locked();
        }
    }

    if (s_sim_stream_active) {
        if (s_sim_stop_requested || !metronome_service_is_running(&s_svc) ||
            s_svc.cur_gen != s_sim_stream_gen) {
            sim_close_active_locked();
        } else {
            uint64_t audible = 0;
            if (now_us > s_sim_anchor_us) {
                audible = ((now_us - s_sim_anchor_us) * METRONOME_SAMPLE_RATE) /
                          1000000ULL;
            }
            const uint64_t target_written = audible + METRONOME_DMA_RING_SAMPLES;
            if (target_written > s_sim_written_samples) {
                int16_t scratch[256];
                uint64_t remain = target_written - s_sim_written_samples;
                uint64_t pos = s_sim_written_samples;
                while (remain > 0u) {
                    const size_t n = remain > 256u ? 256u : (size_t)remain;
                    metronome_service_render_pcm(&s_svc, s_sim_stream_gen, pos, n,
                                                 scratch);
                    pos += n;
                    remain -= n;
                }
                s_sim_written_samples = target_written;
            }
        }
    }
    rt_unlock();
}

void metronome_app_sim_inject_open_fail_once(void)
{
    rt_lock();
    s_sim_fail_open_once = true;
    rt_unlock();
}

void metronome_app_sim_beep_preempt(void)
{
    metronome_app_stop(METRONOME_STOP_BEEP_PREEMPT);
}

uint32_t metronome_app_sim_stream_start_calls(void)
{
    rt_lock();
    const uint32_t n = s_sim_stream_start_calls;
    rt_unlock();
    return n;
}

uint32_t metronome_app_sim_opened_count(void)
{
    rt_lock();
    const uint32_t n = s_sim_opened_count;
    rt_unlock();
    return n;
}

void metronome_app_sim_set_store_fail(bool fail)
{
    rt_lock();
    s_sim_store_fail = fail;
    rt_unlock();
}

bool metronome_app_sim_has_saved(void)
{
    rt_lock();
    const bool v = s_sim_has_store;
    rt_unlock();
    return v;
}

uint32_t metronome_app_sim_saved_word(void)
{
    rt_lock();
    const uint32_t v = s_sim_store_word;
    rt_unlock();
    return v;
}

void metronome_app_sim_reset(void)
{
    metronome_app_stop(METRONOME_STOP_USER);
    rt_lock();
    // 复位为默认参数并清空模拟 NVS（测试场景确定性起点）
    s_sim_store_word = 0;
    s_sim_has_store = false;
    s_sim_store_fail = false;
    s_sim_fail_open_once = false;
    s_sim_pending_open = false;
    s_sim_stream_active = false;
    s_sim_stop_requested = false;
    s_sim_stream_start_calls = 0;
    s_sim_opened_count = 0;
    metronome_model_init(&s_svc.model);
    metronome_seq_init(&s_svc.seq, s_svc.model.bpm, s_svc.model.beats_per_bar,
                       s_svc.model.accent_first);
    s_svc.cfg_dirty = false;
    s_svc.need_flush_on_close = false;
    s_svc.live_gen = 0;
    sync_mirrors_locked();
    rt_unlock();
}
#endif
