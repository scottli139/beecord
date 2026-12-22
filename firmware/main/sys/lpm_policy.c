#include "lpm_policy.h"

#include <stddef.h>

bool lpm_policy_should_pause_lvgl(bool allow, bool screen_off, bool queue_empty,
                                  bool overlay_active, bool already_paused)
{
    return allow && screen_off && queue_empty && !overlay_active && !already_paused;
}

void lpm_policy_clear_fuse(lpm_policy_t *s)
{
    if (s == NULL) {
        return;
    }
    s->mic_consec_fail = 0u;
    s->mic_idle_fused = false;
    s->mic_idle_armed = false;
}

void lpm_policy_init(lpm_policy_t *s, uint8_t boot_mode, uint32_t cap_mask)
{
    if (s == NULL) {
        return;
    }
    s->mask = 0u;
    s->mic_idle_armed = false;
    s->mic_idle_since_ms = 0u;
    s->mic_consec_fail = 0u;
    s->mic_idle_fused = false;
    (void)lpm_policy_set_mode(s, boot_mode, cap_mask);
}

bool lpm_policy_set_mode(lpm_policy_t *s, uint8_t mode, uint32_t cap_mask)
{
    if (s == NULL) {
        return false;
    }
    uint32_t preset;
    switch (mode) {
    case 0u:
        preset = 0u;
        break;
    case 1u:
        preset = LPM_MASK_P1;
        break;
    case 2u:
        preset = LPM_MASK_P2;
        break;
    default:
        return false;
    }
    s->mask = preset & cap_mask;
    s->mic_idle_armed = false;
    if (mode == 0u) {
        // 硬回退档同时清熔断，保证恢复麦常开与完整旧行为
        lpm_policy_clear_fuse(s);
    }
    return true;
}

uint32_t lpm_policy_set_mask(lpm_policy_t *s, uint32_t raw_mask, uint32_t cap_mask)
{
    if (s == NULL) {
        return 0u;
    }
    s->mask = raw_mask & cap_mask;
    s->mic_idle_armed = false;
    return s->mask;
}

void lpm_policy_note_mic_open_result(lpm_policy_t *s, bool ok)
{
    if (s == NULL) {
        return;
    }
    if (ok) {
        s->mic_consec_fail = 0u;
        return;
    }
    if (s->mic_consec_fail < 255u) {
        s->mic_consec_fail++;
    }
    if (s->mic_consec_fail >= LPM_MIC_FAIL_FUSE_THRESHOLD) {
        s->mic_idle_fused = true;
        s->mic_idle_armed = false;
    }
}

lpm_policy_out_t lpm_policy_step(lpm_policy_t *s, const lpm_policy_in_t *in)
{
    lpm_policy_out_t out = {0};
    if (s == NULL || in == NULL) {
        return out;
    }
    out.mask = s->mask;

    const bool busy = !in->recorder_idle || in->rec_starting || in->ble_active ||
                      in->fw_busy || in->overlay_active;
    if (busy) {
        out.state = LPM_STATE_BUSY;
    } else if (!in->screen_off) {
        out.state = LPM_STATE_ACTIVE;
    } else if ((s->mask & LPM_MASK_PM_TICKLESS) != 0u && in->pm_tickless_compiled) {
        out.state = LPM_STATE_LP_TICKLESS;
    } else {
        out.state = LPM_STATE_LP_PREP;
    }

    const bool in_lp = (out.state == LPM_STATE_LP_PREP || out.state == LPM_STATE_LP_TICKLESS);
    if (out.state == LPM_STATE_ACTIVE || out.state == LPM_STATE_BUSY) {
        out.hold_cpu_freq_max = true;
        out.hold_no_light_sleep = true;
    }

    out.want_lvgl_pause = in_lp && !in->overlay_active &&
                          (s->mask & LPM_MASK_LVGL_PAUSE) != 0u;
    out.pm_tickless_active = (out.state == LPM_STATE_LP_TICKLESS);

    const bool mic_eligible = in_lp &&
                              (s->mask & LPM_MASK_MIC_IDLE_CLOSE) != 0u &&
                              in->recorder_idle && !in->rec_starting &&
                              !in->beep_busy && !in->overlay_active &&
                              !s->mic_idle_fused;
    if (!mic_eligible) {
        s->mic_idle_armed = false;
        s->mic_idle_since_ms = in->now_ms;
    } else if (!s->mic_idle_armed) {
        s->mic_idle_armed = true;
        s->mic_idle_since_ms = in->now_ms;
    }

    const uint64_t elapsed_ms = (in->now_ms >= s->mic_idle_since_ms)
                                    ? (in->now_ms - s->mic_idle_since_ms)
                                    : 0u;
    out.mic_allow_idle_close = mic_eligible && s->mic_idle_armed &&
                               elapsed_ms >= LPM_MIC_IDLE_CLOSE_DELAY_MS;
    return out;
}
