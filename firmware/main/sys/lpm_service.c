#include "lpm_service.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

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

// 供各阶段实现执行器同步（P0 纯观测不执行任何副作用）。
static void apply_policy_side_effects_locked(const lpm_policy_out_t *out)
{
    (void)out;
}

void lpm_service_init(void)
{
    policy_lock();
    if (!s_policy_inited) {
        lpm_policy_init(&s_policy, (uint8_t)LPM_BOOT_DEFAULT_MODE, LPM_CAP_EXECUTABLE_MASK);
        s_req_mode = (int)LPM_BOOT_DEFAULT_MODE;
        s_policy_inited = true;
    }
    collect_inputs(&s_last_in);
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
           mode_str(s_req_mode), (unsigned long)out.mask, (unsigned long)LPM_CAP_EXECUTABLE_MASK,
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
           mode_str(s_req_mode), (unsigned long)out.mask, (unsigned long)LPM_CAP_EXECUTABLE_MASK,
           state_name(out.state), (int)in.pm_tickless_compiled);
    printf("out: lvglPauseWant=%d micCloseAllow=%d cpuMax=%d noLS=%d tickless=%d\n",
           (int)out.want_lvgl_pause, (int)out.mic_allow_idle_close,
           (int)out.hold_cpu_freq_max, (int)out.hold_no_light_sleep,
           (int)out.pm_tickless_active);
    printf("in: scrOff=%d lvglPaused=%d micOpen=%d recIdle=%d starting=%d ble=%d fwBusy=%d ovly=%d beepBusy=%d\n",
           (int)in.screen_off, (int)in.lvgl_paused_now, (int)in.mic_hw_open_now,
           (int)in.recorder_idle, (int)in.rec_starting, (int)in.ble_active,
           (int)in.fw_busy, (int)in.overlay_active, (int)in.beep_busy);
    printf("micIdle: fused=%d consecFail=%u\n", (int)fused, (unsigned)consec_fail);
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
    if (!lpm_policy_set_mode(&s_policy, mode, LPM_CAP_EXECUTABLE_MASK)) {
        policy_unlock();
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t eff_mask = s_policy.mask;
    s_req_mode = (int)mode;
    collect_inputs(&s_last_in);
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    policy_unlock();
    ESP_LOGI(TAG, "pm mode set to %u (RAM only, effective mask=0x%" PRIx32 ")", (unsigned)mode, eff_mask);
    return ESP_OK;
}

esp_err_t lpm_service_set_mask(uint32_t raw_mask)
{
    lpm_service_init();
    policy_lock();
    const uint32_t eff = lpm_policy_set_mask(&s_policy, raw_mask, LPM_CAP_EXECUTABLE_MASK);
    s_req_mode = raw_preset_label(raw_mask);
    collect_inputs(&s_last_in);
    s_last_out = lpm_policy_step(&s_policy, &s_last_in);
    apply_policy_side_effects_locked(&s_last_out);
    policy_unlock();
    ESP_LOGI(TAG, "pm mask set raw=0x%" PRIx32 " effective=0x%" PRIx32 " (RAM only)",
             raw_mask, eff);
    return ESP_OK;
}

void lpm_service_clear_mic_fuse(void)
{
    lpm_service_init();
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
