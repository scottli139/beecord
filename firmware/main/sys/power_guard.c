#include "power_guard.h"

#include <stddef.h>
#include <string.h>

static bool time_reached(uint32_t now_s, uint32_t target_s)
{
    return (int32_t)(now_s - target_s) >= 0;
}

void pwr_key_fsm_init(pwr_key_fsm_t *fsm)
{
    if (fsm != NULL) {
        memset(fsm, 0, sizeof(*fsm));
    }
}

uint8_t pwr_key_fsm_step(pwr_key_fsm_t *fsm, bool status_valid, uint8_t irq_status,
                         int64_t now_ms, uint8_t *clear_mask)
{
    if (clear_mask != NULL) {
        *clear_mask = status_valid ? (uint8_t)(irq_status & 0x0Fu) : 0u;
    }
    if (fsm == NULL) {
        return PWR_KEY_FSM_ACT_NONE;
    }
    const bool up_edge = status_valid && (irq_status & 0x01u) != 0u;
    if (status_valid) {
        if ((irq_status & 0x02u) != 0u && !fsm->down) {
            fsm->down = true;
            fsm->warn_fired = false;
            fsm->down_ms = now_ms;
        }
        if ((irq_status & 0x04u) != 0u && !fsm->down) {
            // 漏掉按下沿时用 1.5s IRQLEVEL 回推按下起点
            fsm->down = true;
            fsm->warn_fired = false;
            fsm->down_ms = now_ms - 1500LL;
        }
    }

    uint8_t action = PWR_KEY_FSM_ACT_NONE;
    if (fsm->down && !fsm->warn_fired && !up_edge &&
        (now_ms - fsm->down_ms) >= PWR_KEY_FSM_LONG_WARN_MS) {
        fsm->warn_fired = true;
        action = PWR_KEY_FSM_ACT_LONG_WARN;
    }

    if (status_valid) {
        if (up_edge) {
            fsm->down = false;
        }
        if ((irq_status & 0x08u) != 0u && !fsm->warn_fired) {
            fsm->down = false;
            if (action == PWR_KEY_FSM_ACT_NONE) {
                action = PWR_KEY_FSM_ACT_CLICK;
            }
        } else if (up_edge && fsm->warn_fired && action == PWR_KEY_FSM_ACT_NONE) {
            action = PWR_KEY_FSM_ACT_CANCEL_WARN;
        }
    }
    return action;
}

static bool band_crossed(uint16_t a, uint16_t b)
{
    static const uint16_t k_bands[] = {4000u, 3800u, 3700u, 3600u, 3500u, 3400u};
    for (size_t i = 0; i < sizeof(k_bands) / sizeof(k_bands[0]); ++i) {
        const uint16_t t = k_bands[i];
        if ((a < t && b >= t) || (a >= t && b < t)) {
            return true;
        }
    }
    return false;
}

void power_guard_init(power_guard_t *g)
{
    if (g == NULL) {
        return;
    }
    memset(g, 0, sizeof(*g));
    power_init(&g->power, NULL);
}

uint8_t power_guard_adc_ctrl_target(uint8_t current)
{
    return (uint8_t)(POWER_GUARD_ADC_REQUIRED_MASK | (current & 0x02u));
}

bool power_guard_adc_ctrl_bad(uint8_t adc_ctrl)
{
    return (adc_ctrl & POWER_GUARD_ADC_CTRL_DEBUG_MASK) != 0u ||
           (adc_ctrl & POWER_GUARD_ADC_REQUIRED_MASK) != POWER_GUARD_ADC_REQUIRED_MASK;
}

bool power_guard_vbat_h_bad(uint8_t reg34)
{
    return (reg34 & POWER_GUARD_VBAT_H_DBG_MASK) != 0u;
}

bool power_guard_ts_h_bad(uint8_t reg36)
{
    return (reg36 & POWER_GUARD_TS_H_DBG_MASK) != 0u;
}

bool power_guard_values_valid(uint8_t reg34, uint16_t vbat_mv, uint8_t raw_pct)
{
    return !power_guard_vbat_h_bad(reg34) && vbat_mv >= 2600u && vbat_mv <= 4600u &&
           raw_pct <= 100u;
}

void power_guard_dcdc_cfg_expected(uint8_t out[POWER_GUARD_DCDC_CFG_LEN])
{
    static const uint8_t k_expected[POWER_GUARD_DCDC_CFG_LEN] = {
        0x0Fu, 0x00u, 0x12u, 0x28u, 0x46u, 0x64u,
    };
    if (out != NULL) {
        memcpy(out, k_expected, sizeof(k_expected));
    }
}

bool power_guard_dcdc_cfg_bad(const uint8_t cfg[POWER_GUARD_DCDC_CFG_LEN])
{
    static const uint8_t k_expected[POWER_GUARD_DCDC_CFG_LEN] = {
        0x0Fu, 0x00u, 0x12u, 0x28u, 0x46u, 0x64u,
    };
    if (cfg == NULL) {
        return true;
    }
    return memcmp(cfg, k_expected, sizeof(k_expected)) != 0;
}

static bool repair_cooldown_begin(power_guard_t *g, uint32_t now_s)
{
    if (time_reached(now_s, g->next_repair_uptime_s)) {
        g->next_repair_uptime_s = now_s + 5u;
        return true;
    }
    return false;
}

bool power_guard_request_repair(power_guard_t *g, uint32_t now_s)
{
    if (g == NULL) {
        return false;
    }
    return repair_cooldown_begin(g, now_s);
}

void power_guard_note_repair_result(power_guard_t *g, uint32_t now_s, bool ok)
{
    if (g == NULL) {
        return;
    }
    if (ok) {
        g->repair_fails = 0u;
        g->next_repair_uptime_s = now_s + 5u;
    } else {
        if (g->repair_fails < 255u) {
            g->repair_fails++;
        }
        g->next_repair_uptime_s = now_s + (g->repair_fails <= 3u ? 5u : 30u);
    }
}

static void update_vlow(power_guard_t *g, bool values_ok, uint16_t vbat_mv, bool charging,
                        bool *vlow_edge)
{
    *vlow_edge = false;
    if (!values_ok) {
        return;
    }
    if (charging) {
        g->vlow_count = 0u;
        g->vlow_release_count = 0u;
        g->vlow_confirmed = false;
        return;
    }
    if (!g->vlow_confirmed) {
        if (vbat_mv < POWER_GUARD_VLOW_MV) {
            if (g->vlow_count < 255u) {
                g->vlow_count++;
            }
        } else {
            g->vlow_count = 0u;
        }
        if (g->vlow_count >= POWER_GUARD_VLOW_CONFIRM_N) {
            g->vlow_confirmed = true;
            *vlow_edge = true;
        }
        return;
    }
    if (vbat_mv >= POWER_GUARD_VLOW_RELEASE_MV) {
        if (g->vlow_release_count < 255u) {
            g->vlow_release_count++;
        }
    } else {
        g->vlow_release_count = 0u;
    }
    if (g->vlow_release_count >= POWER_GUARD_VLOW_RELEASE_N) {
        g->vlow_confirmed = false;
        g->vlow_count = 0u;
        g->vlow_release_count = 0u;
    }
}

void power_guard_feed(power_guard_t *g, uint32_t now_s, bool sample_ok, uint8_t reg34,
                      uint16_t vbat_mv, uint8_t raw_pct, bool charging, power_guard_out_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->save_reason = DIAG_POWER_SAVE_PERIODIC;
    if (g == NULL) {
        out->ui_pct = POWER_PCT_UNKNOWN;
        return;
    }

    const bool vbat_h_bad = sample_ok && power_guard_vbat_h_bad(reg34);
    const bool values_ok = sample_ok && power_guard_values_valid(reg34, vbat_mv, raw_pct);

    bool repair_due = false;
    if (vbat_h_bad) {
        if (g->vbat_h_bad_streak < 255u) {
            g->vbat_h_bad_streak++;
        }
        if (g->vbat_h_bad_streak >= 2u && repair_cooldown_begin(g, now_s)) {
            out->actions |= POWER_GUARD_ACT_REPAIR_ADC;
        }
        repair_due = true;
    } else {
        g->vbat_h_bad_streak = 0u;
    }

    uint8_t ui_events = POWER_EVT_NONE;
    if (values_ok) {
        g->invalid_streak = 0u;
        ui_events = power_feed_sample(&g->power, (float)raw_pct, charging);
    } else {
        if (g->invalid_streak < 255u) {
            g->invalid_streak++;
        }
    }

    bool vlow_edge = false;
    update_vlow(g, values_ok, vbat_mv, charging, &vlow_edge);
    if (vlow_edge) {
        ui_events |= POWER_EVT_LOW_ON;
    }
    out->ui_events = ui_events;

    if (!sample_ok || g->invalid_streak < POWER_GUARD_INVALID_UI_STREAK) {
        out->ui_pct = power_display_pct(&g->power);
    } else {
        out->ui_pct = POWER_PCT_UNKNOWN;
    }

    if (sample_ok) {
        if (charging || (values_ok && vbat_mv >= POWER_GUARD_LOW_TRACK_RELEASE_MV)) {
            g->low_track = false;
        } else if (values_ok && vbat_mv < POWER_GUARD_LOW_TRACK_MV) {
            g->low_track = true;
        }
    }

    const uint32_t period = g->low_track ? POWER_GUARD_LOW_TRACK_PERIOD_S
                                         : POWER_GUARD_NORMAL_PERIOD_S;
    const bool period_due = !g->have_last_diag ||
                            (int32_t)(now_s - g->last_diag_uptime_s) >= (int32_t)period;
    const bool drop_due = values_ok && g->have_last_diag_vbat &&
                          (int32_t)g->last_diag_vbat_mv - (int32_t)vbat_mv >=
                              (int32_t)POWER_GUARD_DROP_DELTA_MV;
    const bool band_due = values_ok && g->have_last_diag_vbat &&
                          band_crossed(g->last_diag_vbat_mv, vbat_mv);

    const bool want_sample = period_due || drop_due || band_due || repair_due || vlow_edge;
    if (!want_sample) {
        return;
    }
    out->actions |= POWER_GUARD_ACT_SAMPLE;

    bool want_force = false;
    uint8_t reason = DIAG_POWER_SAVE_LOW_VOLT;
    if (repair_due) {
        want_force = true;
        reason = DIAG_POWER_SAVE_REPAIR;
    }
    if (vlow_edge || (g->low_track && period_due) || band_due ||
        (drop_due && vbat_mv < POWER_GUARD_LOW_TRACK_MV)) {
        want_force = true;
        if (!repair_due) {
            reason = DIAG_POWER_SAVE_LOW_VOLT;
        }
    }
    if (want_force &&
        (!g->have_force_saved ||
         (int32_t)(now_s - g->last_force_save_uptime_s) >= (int32_t)POWER_GUARD_FORCE_SAVE_MIN_S)) {
        out->actions |= POWER_GUARD_ACT_FORCE_SAVE;
        out->save_reason = reason;
        g->last_force_save_uptime_s = now_s;
        g->have_force_saved = true;
    }

    g->last_diag_uptime_s = now_s;
    g->have_last_diag = true;
    if (values_ok) {
        g->last_diag_vbat_mv = vbat_mv;
        g->have_last_diag_vbat = true;
    }
}
