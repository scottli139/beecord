#include "lpm_service.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "board.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "audio/buzz_audio.h"
#include "audio/buzz_recorder.h"
#include "ble/buzz_ble.h"
#include "ota/buzz_fw.h"
#include "sys/beep_play.h"
#include "ui/screen_pwr.h"
#include "ui/ui_rec.h"

static const char *TAG = "lpm";

static lpm_policy_t s_policy;
static bool s_policy_inited;
static int s_req_mode = -1;
static int s_pm_min_freq_target = 160; // P2 允许轻睡档的 DFS min_freq_mhz（RAM，仅 80/160 可调）
static uint64_t s_p2_autorevert_at_ms; // 非 0 表示 autotest 自动回 mode 1 的截止 esp_timer ms
static uint32_t s_p2_err_base_cfg;
static uint32_t s_p2_err_base_lock;
static uint32_t s_pm_cfg_err_cnt;
static uint32_t s_pm_lock_err_cnt;

#if defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
// 纯计数链接器包装（不插 idle/tick hook，不改变 esp_vApplicationIdleHook 任何分支）：
// 直接统计 vApplicationSleep 进入次数与 xExpectedIdleTime 分布，以及真实 esp_light_sleep_start 调用次数、结果与睡眠 us。
static volatile uint32_t s_vs_calls;
static volatile uint32_t s_vs_idle_ticks_sum;
static volatile uint32_t s_vs_idle_ticks_min = 0xFFFFFFFFu;
static volatile uint32_t s_vs_idle_ticks_max;
static volatile uint32_t s_ls_calls;
static volatile uint32_t s_ls_ok;
static volatile uint32_t s_ls_err;
static volatile uint32_t s_ls_last_err;
static volatile uint32_t s_ls_dt_us_sum;
static volatile uint32_t s_ls_dt_us_max;

void __real_vApplicationSleep(TickType_t xExpectedIdleTime);

void __wrap_vApplicationSleep(TickType_t xExpectedIdleTime)
{
    const uint32_t t = (uint32_t)xExpectedIdleTime;
    __atomic_fetch_add(&s_vs_calls, 1u, __ATOMIC_RELAXED);
    __atomic_fetch_add(&s_vs_idle_ticks_sum, t, __ATOMIC_RELAXED);
    uint32_t old_min = __atomic_load_n(&s_vs_idle_ticks_min, __ATOMIC_RELAXED);
    while (t < old_min &&
           !__atomic_compare_exchange_n(&s_vs_idle_ticks_min, &old_min, t, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    uint32_t old_max = __atomic_load_n(&s_vs_idle_ticks_max, __ATOMIC_RELAXED);
    while (t > old_max &&
           !__atomic_compare_exchange_n(&s_vs_idle_ticks_max, &old_max, t, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    __real_vApplicationSleep(xExpectedIdleTime);
}

esp_err_t __real_esp_light_sleep_start(void);

esp_err_t __wrap_esp_light_sleep_start(void)
{
    const int64_t t0 = esp_timer_get_time();
    const esp_err_t r = __real_esp_light_sleep_start();
    const uint32_t dt = (uint32_t)(esp_timer_get_time() - t0);
    __atomic_fetch_add(&s_ls_calls, 1u, __ATOMIC_RELAXED);
    if (r == ESP_OK) {
        __atomic_fetch_add(&s_ls_ok, 1u, __ATOMIC_RELAXED);
    } else {
        __atomic_fetch_add(&s_ls_err, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&s_ls_last_err, (uint32_t)r, __ATOMIC_RELAXED);
    }
    __atomic_fetch_add(&s_ls_dt_us_sum, dt, __ATOMIC_RELAXED);
    uint32_t old_max = __atomic_load_n(&s_ls_dt_us_max, __ATOMIC_RELAXED);
    while (dt > old_max &&
           !__atomic_compare_exchange_n(&s_ls_dt_us_max, &old_max, dt, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    return r;
}
#endif

// PM 锁与配置缓存字段（句柄/布尔未开 PM_ENABLE 时也声明便于统一打印，API 调用全部 #if 保护）
static esp_pm_lock_handle_t s_pm_lock_cpu_max;
static esp_pm_lock_handle_t s_pm_lock_no_ls;
static bool s_pm_cpu_max_held;
static bool s_pm_no_ls_held;
static bool s_pm_cfg_known;
static int s_pm_applied_max = 240;
static int s_pm_applied_min = 240;
static bool s_pm_applied_ls;
static lpm_policy_in_t s_last_in;
static lpm_policy_out_t s_last_out;
static SemaphoreHandle_t s_mux;
static portMUX_TYPE s_mux_init_lock = portMUX_INITIALIZER_UNLOCKED;

static const char *state_name(lpm_state_t st)
{
    switch (st) {
    case LPM_STATE_ACTIVE:
        return "ACTIVE";
    case LPM_STATE_BUSY:
        return "BUSY";
    case LPM_STATE_LP_PREP:
        return "LP_PREP";
    case LPM_STATE_LP_TICKLESS:
        return "LP_TICKLESS";
    default:
        return "?";
    }
}

static int raw_preset_label(uint32_t raw_mask)
{
    if (raw_mask == 0u) {
        return 0;
    }
    if (raw_mask == LPM_MASK_P1) {
        return 1;
    }
    if (raw_mask == LPM_MASK_P2) {
        return 2;
    }
    return -1; // custom mask
}

static const char *mode_str(int mode)
{
    switch (mode) {
    case 0:
        return "0";
    case 1:
        return "1";
    case 2:
        return "2";
    default:
        return "custom";
    }
}

static void collect_inputs(lpm_policy_in_t *in)
{
    buzz_audio_diag_t md;
    buzz_audio_get_diag(&md);

    in->now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    in->screen_off = screen_pwr_is_off();
    in->recorder_idle = (buzz_recorder_state() == BUZZ_REC_STATE_IDLE);
    // hold_cnt > 0 表示正处于 buzz_recorder_start 投递/等开工 ack 窗口：与 CUE_WAIT 一并视作 S_BUSY，
    // 保证起录命令投递前已持双锁并关闭轻睡配置，释放 hold 时 recorder 已非 IDLE 无缝接续。
    in->rec_starting = ui_rec_is_cue_wait() || (md.hold_cnt > 0u);
    in->ble_active = buzz_ble_is_running() || buzz_ble_is_connected();
    in->fw_busy = buzz_fw_busy();
    in->overlay_active = screen_pwr_is_overlay_active();
    in->beep_busy = beep_is_busy();
    in->lvgl_paused_now = screen_pwr_is_lvgl_off_paused();
    in->mic_hw_open_now = md.hw_open;
#if defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
    in->pm_tickless_compiled = true;
#else
    in->pm_tickless_compiled = false;
#endif
}

static void policy_lock(void)
{
    if (s_mux == NULL) {
        portENTER_CRITICAL(&s_mux_init_lock);
        if (s_mux == NULL) {
            s_mux = xSemaphoreCreateMutex();
        }
        portEXIT_CRITICAL(&s_mux_init_lock);
    }
    if (s_mux != NULL) {
        (void)xSemaphoreTake(s_mux, portMAX_DELAY);
    }
}

static void policy_unlock(void)
{
    if (s_mux != NULL) {
        (void)xSemaphoreGive(s_mux);
    }
}

// 可执行能力位：bit0 LVGL 暂停看板支持位；bit1 熄屏空闲关麦只在 2.16 桌面板开放（2.06 保持麦常开不动）；
// bit2 P2 轻睡本阶段未开放（cap 不含 bit2，即使 mask 设 P2 也裁掉）。
// P2 bit2 轻睡门禁（0=关闭）：build 638 实机验证 bit2 真轻睡（esp_light_sleep_start）在进入首拍即使
// USB Serial/JTAG 链路丢失且 SET_ADDRESS 连续失败、总线复位也无法恢复 EP0，触发“轻睡后串口唤不醒”安全门禁。
// 门禁关闭时 exec_cap_mask 不含 bit2：所有 pm mode 0/1/2 与 pm mask 的 effMask 均只含 bit0/bit1，
// esp_pm_configure 恒为 {240,240,false}（cfgLS=false，绝不进真轻睡），pm autotest 安全拒绝（返回不支持）。
// 仅在完成 USB Serial/JTAG 与轻睡共存的电源锁/唤醒架构并具备拔线纯电池测试条件后，才评审改为 1。
#define LPM_P2_LIGHT_SLEEP_GATE_OPEN 0

static uint32_t exec_cap_mask(void)
{
    uint32_t cap = 0u;
    if (board_display_lvgl_pause_supported()) {
        cap |= LPM_MASK_LVGL_PAUSE;
    }
#ifdef BOARD_UI_FORM_DESK
    cap |= LPM_MASK_MIC_IDLE_CLOSE;
#endif
#if CONFIG_PM_ENABLE && defined(BOARD_UI_FORM_DESK) && LPM_P2_LIGHT_SLEEP_GATE_OPEN
    cap |= LPM_MASK_PM_TICKLESS;
#endif
    return cap;
}

// 在持 s_mux 内调用：将 buzz_audio 权威连续开麦失败轮次同步到策略熔断字段（单一事实源，避免重复计数）。
static void sync_mic_fuse_locked(void)
{
    buzz_audio_diag_t md;
    buzz_audio_get_diag(&md);
    s_policy.mic_consec_fail = md.consec_round_fails;
    s_policy.mic_idle_fused = (md.consec_round_fails >= LPM_MIC_FAIL_FUSE_THRESHOLD);
}

#if CONFIG_PM_ENABLE
static void pm_ensure_locks_locked(void)
{
    if (s_pm_lock_cpu_max == NULL) {
        if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "lpm_cpu_max", &s_pm_lock_cpu_max) != ESP_OK) {
            s_pm_lock_cpu_max = NULL;
            s_pm_lock_err_cnt++;
            ESP_LOGE(TAG, "create lpm_cpu_max PM lock failed");
        }
    }
    if (s_pm_lock_no_ls == NULL) {
        if (esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "lpm_no_ls", &s_pm_lock_no_ls) != ESP_OK) {
            s_pm_lock_no_ls = NULL;
            s_pm_lock_err_cnt++;
            ESP_LOGE(TAG, "create lpm_no_ls PM lock failed");
        }
    }
}

static void pm_set_lock_held_locked(esp_pm_lock_handle_t h, bool *held, bool want)
{
    if (h == NULL || *held == want) {
        return;
    }
    const esp_err_t r = want ? esp_pm_lock_acquire(h) : esp_pm_lock_release(h);
    if (r == ESP_OK) {
        *held = want;
    } else {
        s_pm_lock_err_cnt++;
        ESP_LOGW(TAG, "PM lock %s failed: %s", want ? "acquire" : "release", esp_err_to_name(r));
    }
}
#endif

static void pm_apply_policy_pm_locked(const lpm_policy_out_t *out)
{
#if CONFIG_PM_ENABLE
    pm_ensure_locks_locked();
    // mode 0（mask==0）硬回退释放自有双锁；其余档按 FSM（亮屏/S_BUSY 持双锁，熄屏 LP 态释放）。
    // bit2 当前被 LPM_P2_LIGHT_SLEEP_GATE_OPEN 门禁关闭，out->pm_tickless_active 恒为 false，ls_en 恒 false。
    const bool want_cpu = (s_policy.mask != 0u) && out->hold_cpu_freq_max;
    const bool want_nols = (s_policy.mask != 0u) && out->hold_no_light_sleep;
    pm_set_lock_held_locked(s_pm_lock_cpu_max, &s_pm_cpu_max_held, want_cpu);
    pm_set_lock_held_locked(s_pm_lock_no_ls, &s_pm_no_ls_held, want_nols);

    int max_mhz = 240;
    int min_mhz = 240;
    bool ls_en = false;
    if (out->pm_tickless_active && (s_policy.mask & LPM_MASK_PM_TICKLESS) != 0u) {
        max_mhz = 240;
        min_mhz = (s_pm_min_freq_target == 80) ? 80 : 160; // 保守 80/160 两档，避免过低 APB/PSRAM 分频
        ls_en = true;
    }
    if (!s_pm_cfg_known || s_pm_applied_max != max_mhz || s_pm_applied_min != min_mhz ||
        s_pm_applied_ls != ls_en) {
        const esp_pm_config_t cfg = {
            .max_freq_mhz = max_mhz,
            .min_freq_mhz = min_mhz,
            .light_sleep_enable = ls_en,
        };
        const esp_err_t r = esp_pm_configure(&cfg);
        if (r == ESP_OK) {
            s_pm_applied_max = max_mhz;
            s_pm_applied_min = min_mhz;
            s_pm_applied_ls = ls_en;
            s_pm_cfg_known = true;
        } else {
            s_pm_cfg_err_cnt++;
            ESP_LOGE(TAG, "esp_pm_configure(%d,%d,%d) failed: %s",
                     max_mhz, min_mhz, (int)ls_en, esp_err_to_name(r));
        }
    }
#else
    (void)out;
#endif
}

// 单向同步纯策略允许位与集中 PM 锁/显式 esp_pm_configure（s_mux 持有期间调用；被调方均不反向拿 s_mux，锁图无环）。
static void apply_policy_side_effects_locked(const lpm_policy_out_t *out)
{
    screen_pwr_set_lvgl_pause_allowed(out->want_lvgl_pause);
    pm_apply_policy_pm_locked(out);
}

void lpm_service_init(void)
{
    policy_lock();
    if (!s_policy_inited) {
        lpm_policy_init(&s_policy, (uint8_t)LPM_BOOT_DEFAULT_MODE, exec_cap_mask());
        s_req_mode = (int)LPM_BOOT_DEFAULT_MODE;
        s_policy_inited = true;
    }
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    policy_unlock();
}

lpm_policy_out_t lpm_service_refresh(void)
{
    lpm_policy_out_t out = {0};
    lpm_service_init();
    policy_lock();
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    out = s_last_out;
    apply_policy_side_effects_locked(&s_last_out);
    policy_unlock();
    return out;
}

void lpm_service_get_diag(lpm_service_diag_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    policy_lock();
    out->req_mode = s_req_mode;
    out->eff_mask = s_last_out.mask;
    out->cap_mask = exec_cap_mask();
    out->state = (int)s_last_out.state;
    out->want_lvgl_pause = s_last_out.want_lvgl_pause;
    out->mic_allow_idle_close = s_last_out.mic_allow_idle_close;
    out->hold_cpu_freq_max = s_last_out.hold_cpu_freq_max;
    out->hold_no_light_sleep = s_last_out.hold_no_light_sleep;
    out->pm_tickless_active = s_last_out.pm_tickless_active;
    out->pm_tickless_compiled = s_last_in.pm_tickless_compiled;
    out->mic_idle_fused = s_policy.mic_idle_fused;
    out->mic_consec_fail = s_policy.mic_consec_fail;
    out->pm_min_freq_target = s_pm_min_freq_target;
    out->pm_cfg_err_cnt = s_pm_cfg_err_cnt;
    out->pm_lock_err_cnt = s_pm_lock_err_cnt;
    policy_unlock();
}

void lpm_service_print_summary(void)
{
    lpm_policy_out_t out = lpm_service_refresh();
    printf("pm: reqMode=%s effMask=0x%02lx cap=0x%02lx state=%s tickless=%d\n",
           mode_str(s_req_mode), (unsigned long)out.mask, (unsigned long)exec_cap_mask(),
           state_name(out.state), (int)out.pm_tickless_active);
}

void lpm_service_print_status(void)
{
    lpm_service_refresh();
    policy_lock();
    const lpm_policy_out_t out = s_last_out;
    const lpm_policy_in_t in = s_last_in;
    const uint8_t consec_fail = s_policy.mic_consec_fail;
    const bool fused = s_policy.mic_idle_fused;
    policy_unlock();

    printf("pm: reqMode=%s effMask=0x%02lx cap=0x%02lx state=%s pmCompiled=%d\n",
           mode_str(s_req_mode), (unsigned long)out.mask, (unsigned long)exec_cap_mask(),
           state_name(out.state), (int)in.pm_tickless_compiled);
    printf("out: lvglPauseWant=%d micCloseAllow=%d cpuMax=%d noLS=%d tickless=%d\n",
           (int)out.want_lvgl_pause, (int)out.mic_allow_idle_close,
           (int)out.hold_cpu_freq_max, (int)out.hold_no_light_sleep,
           (int)out.pm_tickless_active);
    printf("in: scrOff=%d lvglPaused=%d micOpen=%d recIdle=%d starting=%d ble=%d fwBusy=%d ovly=%d beepBusy=%d\n",
           (int)in.screen_off, (int)in.lvgl_paused_now, (int)in.mic_hw_open_now,
           (int)in.recorder_idle, (int)in.rec_starting, (int)in.ble_active,
           (int)in.fw_busy, (int)in.overlay_active, (int)in.beep_busy);
    screen_lvgl_lp_diag_t ld;
    screen_pwr_get_lvgl_lp_diag(&ld);
    printf("lvglLp: allow=%d paused=%d pauseCnt=%lu resumeCnt=%lu skipCnt=%lu kickCnt=%lu lastWakeUs=%lu pumpCalls=%lu earlyOff=%lu gateTO=%lu\n",
           (int)ld.allowed, (int)ld.paused, (unsigned long)ld.pauseCnt,
           (unsigned long)ld.resumeCnt, (unsigned long)ld.pauseSkipCnt,
           (unsigned long)ld.kickCnt, (unsigned long)ld.lastWakeUs,
           (unsigned long)ld.pumpTailCalls, (unsigned long)ld.earlyAllowOffCnt,
           (unsigned long)ld.gateTimeoutCnt);
    {
        uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        uint64_t due = s_p2_autorevert_at_ms;
        unsigned left_s = 0u;
        if (due > now_ms) {
            left_s = (unsigned)((due - now_ms + 999u) / 1000u);
        }
#if CONFIG_PM_ENABLE
        esp_pm_config_t live_cfg = {0, 0, false};
        const esp_err_t gr = esp_pm_get_configuration(&live_cfg);
        if (gr != ESP_OK) {
            live_cfg.light_sleep_enable = false;
        }
        printf("pmP2: minFreqTarget=%d p2AutoLeftSec=%u cfgMax=%d cfgMin=%d cfgLS=%d cpuMaxHeld=%d noLSHeld=%d cfgErr=%lu lockErr=%lu\n",
               s_pm_min_freq_target, left_s, live_cfg.max_freq_mhz, live_cfg.min_freq_mhz,
               (int)live_cfg.light_sleep_enable, (int)s_pm_cpu_max_held, (int)s_pm_no_ls_held,
               (unsigned long)s_pm_cfg_err_cnt, (unsigned long)s_pm_lock_err_cnt);
#else
        printf("pmP2: minFreqTarget=%d p2AutoLeftSec=%u cfgMax=-1 cfgMin=-1 cfgLS=-1 cpuMaxHeld=0 noLSHeld=0 cfgErr=0 lockErr=0\n",
               s_pm_min_freq_target, left_s);
#endif
    }
    printf("micIdle: fused=%d consecFail=%u\n", (int)fused, (unsigned)consec_fail);
    buzz_audio_diag_t md0;
    buzz_audio_get_diag(&md0);
    printf("micLp: hold=%lu wasIdleClosed=%d idleClose=%lu/%luerr idleReopen=%lu roundFailTot=%lu consecRoundFail=%u lastOpenMs=%lu maxOpenMs=%lu txQuiesce=%lu\n",
           (unsigned long)md0.hold_cnt, (int)md0.was_idle_closed,
           (unsigned long)md0.idle_close_calls, (unsigned long)md0.idle_close_errs,
           (unsigned long)md0.idle_reopens, (unsigned long)md0.open_round_fails_total,
           (unsigned)md0.consec_round_fails, (unsigned long)md0.last_open_hw_ms,
           (unsigned long)md0.max_open_hw_ms, (unsigned long)md0.idle_tx_quiesce_ok);
    printf("audio: ");
    buzz_audio_diag_t md;
    beep_play_diag_t sd;
    buzz_audio_get_diag(&md);
    beep_play_get_diag(&sd);
    printf("mic create=%" PRIu32 "/%" PRIu32 "f open=%" PRIu32 "/%" PRIu32 "f close=%" PRIu32
           " gain=%.1f | spk open=%" PRIu32 "/%" PRIu32 "f err=%" PRIu32 "\n",
           md.create_calls, md.create_failures, md.open_calls, md.open_failures,
           md.close_calls, (double)md.gain_db, sd.open_calls, sd.open_failures, sd.play_errors);
}

// 切档/冷却窗口内不强制重开已空闲关闭的麦：仅亮屏或 bit1（空闲关麦能力）被关闭时要求恢复麦开。
static bool mic_reopen_required(const lpm_policy_out_t *out)
{
    return !screen_pwr_is_off() || (out->mask & LPM_MASK_MIC_IDLE_CLOSE) == 0u;
}

esp_err_t lpm_service_set_mode(uint8_t mode)
{
    lpm_service_init();
    policy_lock();
    if (!lpm_policy_set_mode(&s_policy, mode, exec_cap_mask())) {
        policy_unlock();
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t eff_mask = s_policy.mask;
    s_p2_autorevert_at_ms = 0u; // 手动切档取消 autotest 自动回退计时
    s_req_mode = (int)mode;
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    const bool mic_allow_close = s_last_out.mic_allow_idle_close;
    const bool mic_reopen = mic_reopen_required(&s_last_out);
    policy_unlock();
    (void)buzz_audio_policy_mic_sync(mic_allow_close, mic_reopen); // 档位切换后立即同步（如 mode 0 立刻恢复麦常开）
    ESP_LOGI(TAG, "pm mode set to %u (RAM only, effective mask=0x%" PRIx32 ")", (unsigned)mode, eff_mask);
    return ESP_OK;
}

esp_err_t lpm_service_set_mask(uint32_t raw_mask)
{
    lpm_service_init();
    policy_lock();
    const uint32_t eff = lpm_policy_set_mask(&s_policy, raw_mask, exec_cap_mask());
    s_p2_autorevert_at_ms = 0u; // 手动设 mask 取消 autotest 计时
    s_req_mode = raw_preset_label(raw_mask);
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    const bool mic_allow_close = s_last_out.mic_allow_idle_close;
    const bool mic_reopen = mic_reopen_required(&s_last_out);
    policy_unlock();
    (void)buzz_audio_policy_mic_sync(mic_allow_close, mic_reopen);
    ESP_LOGI(TAG, "pm mask set raw=0x%" PRIx32 " effective=0x%" PRIx32 " (RAM only)",
             raw_mask, eff);
    return ESP_OK;
}

void lpm_service_clear_mic_fuse(void)
{
    lpm_service_init();
    buzz_audio_clear_mic_consec_fails();
    policy_lock();
    lpm_policy_clear_fuse(&s_policy);
    collect_inputs(&s_last_in);
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    policy_unlock();
    ESP_LOGI(TAG, "mic idle fuse cleared");
}

void lpm_service_background_tick(void)
{
    // 无人值守 P2 autotest 保险：到期自动回 pm mode 1，或 PM 配置/锁出错计数新增时提前熔断回 mode 1
    bool revert_now = false;
    policy_lock();
    if (s_p2_autorevert_at_ms != 0u) {
        const uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        if (now_ms >= s_p2_autorevert_at_ms) {
            s_p2_autorevert_at_ms = 0u;
            revert_now = true;
            ESP_LOGW(TAG, "P2 autotest expired -> auto revert to pm mode 1");
        } else if (s_pm_cfg_err_cnt > s_p2_err_base_cfg || s_pm_lock_err_cnt > s_p2_err_base_lock) {
            s_p2_autorevert_at_ms = 0u;
            revert_now = true;
            ESP_LOGE(TAG, "P2 PM config/lock error fuse tripped -> auto revert to pm mode 1");
        }
    }
    policy_unlock();
    if (revert_now) {
        (void)lpm_service_set_mode(1u);
        return;
    }
    (void)lpm_service_refresh();
}

bool lpm_service_mic_actuator_tick(void)
{
    const lpm_policy_out_t out = lpm_service_refresh();
    return buzz_audio_policy_mic_sync(out.mic_allow_idle_close, mic_reopen_required(&out));
}

void lpm_service_dump_timers(void)
{
    (void)esp_timer_dump(stdout);
}

void lpm_service_print_idle_stat(void)
{
#if defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
    const uint32_t vc = __atomic_load_n(&s_vs_calls, __ATOMIC_RELAXED);
    const uint32_t vs = __atomic_load_n(&s_vs_idle_ticks_sum, __ATOMIC_RELAXED);
    const uint32_t vmin = __atomic_load_n(&s_vs_idle_ticks_min, __ATOMIC_RELAXED);
    const uint32_t vmax = __atomic_load_n(&s_vs_idle_ticks_max, __ATOMIC_RELAXED);
    const uint32_t lc = __atomic_load_n(&s_ls_calls, __ATOMIC_RELAXED);
    const uint32_t lok = __atomic_load_n(&s_ls_ok, __ATOMIC_RELAXED);
    const uint32_t lerr = __atomic_load_n(&s_ls_err, __ATOMIC_RELAXED);
    const uint32_t llast = __atomic_load_n(&s_ls_last_err, __ATOMIC_RELAXED);
    const uint32_t lsum = __atomic_load_n(&s_ls_dt_us_sum, __ATOMIC_RELAXED);
    const uint32_t lmax = __atomic_load_n(&s_ls_dt_us_max, __ATOMIC_RELAXED);
    printf("idleStat: vsCalls=%" PRIu32 " vsMinT=%" PRIu32 " vsMaxT=%" PRIu32 " vsSumT=%" PRIu32
           " lsCalls=%" PRIu32 " lsOk=%" PRIu32 " lsErr=%" PRIu32 " lsLastErr=%" PRIu32
           " lsSumUs=%" PRIu32 " lsMaxUs=%" PRIu32 "\n",
           vc, vc > 0u ? vmin : 0u, vmax, vs, lc, lok, lerr, llast, lsum, lmax);
#else
    printf("idleStat: pm tickless not compiled\n");
#endif
}

void lpm_service_dump_pm_locks(void)
{
#if CONFIG_PM_ENABLE
    (void)esp_pm_dump_locks(stdout);
#else
    printf("esp_pm_dump_locks: CONFIG_PM_ENABLE not compiled\n");
#endif
}

esp_err_t lpm_service_set_min_freq(int min_freq_mhz)
{
    if (min_freq_mhz != 80 && min_freq_mhz != 160) {
        return ESP_ERR_INVALID_ARG;
    }
    lpm_service_init();
    policy_lock();
    s_pm_min_freq_target = min_freq_mhz;
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    policy_unlock();
    ESP_LOGI(TAG, "pm min_freq target set to %d MHz (RAM only)", min_freq_mhz);
    return ESP_OK;
}

esp_err_t lpm_service_start_p2_autotest(uint32_t seconds)
{
    if (seconds < 5u || seconds > 600u) {
        return ESP_ERR_INVALID_ARG;
    }
    lpm_service_init();
    policy_lock();
    const bool has_p2_cap = (exec_cap_mask() & LPM_MASK_PM_TICKLESS) != 0u;
    policy_unlock();
    if (!has_p2_cap) {
        ESP_LOGE(TAG, "P2 not in executable cap (requires PM_ENABLE build and 2.16)");
        return ESP_ERR_NOT_SUPPORTED;
    }
    const esp_err_t r = lpm_service_set_mode(2u);
    if (r != ESP_OK) {
        return r;
    }
    policy_lock();
    s_p2_err_base_cfg = s_pm_cfg_err_cnt;
    s_p2_err_base_lock = s_pm_lock_err_cnt;
    s_p2_autorevert_at_ms = (uint64_t)(esp_timer_get_time() / 1000LL) + (uint64_t)seconds * 1000ULL;
    policy_unlock();
    ESP_LOGI(TAG, "P2 autotest started for %" PRIu32 "s (auto back to pm mode 1; RAM only)", seconds);
    return ESP_OK;
}

esp_err_t lpm_service_test_lvgl_kick(uint32_t rounds)
{
    lpm_service_init();
    policy_lock();
    const bool bit0_on = (s_policy.mask & LPM_MASK_LVGL_PAUSE) != 0u;
    policy_unlock();
    if (!bit0_on || !board_display_lvgl_pause_supported() || rounds == 0u || rounds > 500u) {
        ESP_LOGW(TAG, "kick test requires LVGL pause enabled (pm mode 1) and supported board");
        return ESP_ERR_INVALID_STATE;
    }

    (void)lpm_service_refresh();
    const bool was_off = screen_pwr_is_off();
    if (!was_off) {
        (void)screen_pwr_set_on(false);
    }

    uint32_t samples_us[500];
    uint32_t done = 0u;
    uint32_t attempts = 0u;
    uint32_t merged = 0u;
    uint32_t lost_or_timeouts = 0u;
    uint32_t scr_off_lost = 0u;
    screen_lvgl_lp_diag_t d_now;

    // 进入测试前留 150ms 让 1Hz 电源消息与自然 kick 相位错开
    vTaskDelay(pdMS_TO_TICKS(15));
    while (done < rounds && attempts < rounds * 4u) {
        attempts++;
        // 等 worker 确实处于暂停态再静置 60ms（排除刚 resume 的残余相位）
        const int64_t w0 = esp_timer_get_time();
        bool paused_now = false;
        while (esp_timer_get_time() - w0 < 600000LL) {
            screen_pwr_get_lvgl_lp_diag(&d_now);
            if (d_now.paused && screen_pwr_is_off()) {
                paused_now = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        if (!paused_now) {
            lost_or_timeouts++;
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(6)); // 60ms 静置确认深度暂停

        screen_pwr_get_lvgl_lp_diag(&d_now);
        const uint32_t r0 = d_now.resumeCnt;
        screen_pwr_kick_lvgl();
        screen_pwr_get_lvgl_lp_diag(&d_now);
        if (d_now.resumeCnt != r0 + 1u) {
            // 与外部自然 kick 重叠（外部 kick 已先唤醒 worker），本轮不计样本、稍后重试
            merged++;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        const uint32_t my_resume = r0 + 1u;
        // 精确等待属于本次 resume 序号的 msg_pump 到达记录（seqlock 槽不受后续 kick 影响）
        const int64_t t0 = esp_timer_get_time();
        uint32_t wake_us = 0u;
        bool got = false;
        while (esp_timer_get_time() - t0 < 500000LL) {
            if (screen_pwr_get_wake_latency_us(my_resume, &wake_us)) {
                got = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (!got) {
            lost_or_timeouts++;
            continue;
        }
        samples_us[done++] = wake_us;
        if (!screen_pwr_is_off()) {
            scr_off_lost++;
        }
        vTaskDelay(pdMS_TO_TICKS(6)); // 轮间 60ms 间隔，不与下一轮或 1Hz kick 连发
    }

    if (!was_off) {
        (void)screen_pwr_set_on(true);
    }

    for (uint32_t i = 1; i < done; i++) {
        const uint32_t key = samples_us[i];
        int32_t j = (int32_t)i - 1;
        while (j >= 0 && samples_us[j] > key) {
            samples_us[j + 1] = samples_us[j];
            j--;
        }
        samples_us[j + 1] = key;
    }
    uint64_t sum = 0u;
    for (uint32_t i = 0; i < done; i++) {
        sum += samples_us[i];
    }
    const double mean_us = done > 0u ? (double)sum / (double)done : 0.0;
    const uint32_t p95_idx = done > 0u ? ((done - 1u) * 95u) / 100u : 0u;
    printf("kick-test n=%lu done=%lu mergedRetry=%lu failOrTimeout=%lu scrOffLost=%lu attempts=%lu\n",
           (unsigned long)rounds, (unsigned long)done, (unsigned long)merged,
           (unsigned long)lost_or_timeouts, (unsigned long)scr_off_lost,
           (unsigned long)attempts);
    if (done > 0u) {
        printf("resume-to-pump ms: min=%.2f mean=%.2f p50=%.2f p95=%.2f max=%.2f\n",
               (double)samples_us[0] / 1000.0, mean_us / 1000.0,
               (double)samples_us[done / 2u] / 1000.0, (double)samples_us[p95_idx] / 1000.0,
               (double)samples_us[done - 1u] / 1000.0);
    }
    return (done == rounds && lost_or_timeouts == 0u && scr_off_lost == 0u) ? ESP_OK : ESP_FAIL;
}
