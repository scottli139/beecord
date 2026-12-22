#include "lpm_service.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "sdkconfig.h"
#include "board.h"
#include "esp_log.h"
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
    in->rec_starting = ui_rec_is_cue_wait();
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
static uint32_t exec_cap_mask(void)
{
    uint32_t cap = 0u;
    if (board_display_lvgl_pause_supported()) {
        cap |= LPM_MASK_LVGL_PAUSE;
    }
#ifdef BOARD_UI_FORM_DESK
    cap |= LPM_MASK_MIC_IDLE_CLOSE;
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

// 单向同步纯策略允许位给 screen_pwr（s_mux 持有期间调用；screen_pwr 不反向调用 lpm_service，锁图无环）。
static void apply_policy_side_effects_locked(const lpm_policy_out_t *out)
{
    screen_pwr_set_lvgl_pause_allowed(out->want_lvgl_pause);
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
    printf("micIdle: fused=%d consecFail=%u\n", (int)fused, (unsigned)consec_fail);
    buzz_audio_diag_t md0;
    buzz_audio_get_diag(&md0);
    printf("micLp: hold=%lu wasIdleClosed=%d idleClose=%lu/%luerr idleReopen=%lu roundFailTot=%lu consecRoundFail=%u lastOpenMs=%lu maxOpenMs=%lu\n",
           (unsigned long)md0.hold_cnt, (int)md0.was_idle_closed,
           (unsigned long)md0.idle_close_calls, (unsigned long)md0.idle_close_errs,
           (unsigned long)md0.idle_reopens, (unsigned long)md0.open_round_fails_total,
           (unsigned)md0.consec_round_fails, (unsigned long)md0.last_open_hw_ms,
           (unsigned long)md0.max_open_hw_ms);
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

esp_err_t lpm_service_set_mode(uint8_t mode)
{
    lpm_service_init();
    policy_lock();
    if (!lpm_policy_set_mode(&s_policy, mode, exec_cap_mask())) {
        policy_unlock();
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t eff_mask = s_policy.mask;
    s_req_mode = (int)mode;
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    const bool mic_allow_close = s_last_out.mic_allow_idle_close;
    policy_unlock();
    (void)buzz_audio_policy_mic_sync(mic_allow_close); // 档位切换后立即同步（如 mode 0 立刻恢复麦常开）
    ESP_LOGI(TAG, "pm mode set to %u (RAM only, effective mask=0x%" PRIx32 ")", (unsigned)mode, eff_mask);
    return ESP_OK;
}

esp_err_t lpm_service_set_mask(uint32_t raw_mask)
{
    lpm_service_init();
    policy_lock();
    const uint32_t eff = lpm_policy_set_mask(&s_policy, raw_mask, exec_cap_mask());
    s_req_mode = raw_preset_label(raw_mask);
    collect_inputs(&s_last_in);
    sync_mic_fuse_locked();
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    const bool mic_allow_close = s_last_out.mic_allow_idle_close;
    policy_unlock();
    (void)buzz_audio_policy_mic_sync(mic_allow_close);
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
    (void)lpm_service_refresh();
}

bool lpm_service_mic_actuator_tick(void)
{
    const lpm_policy_out_t out = lpm_service_refresh();
    return buzz_audio_policy_mic_sync(out.mic_allow_idle_close);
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
