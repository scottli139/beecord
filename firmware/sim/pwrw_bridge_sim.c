#include "pwrw_bridge_sim.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "sys/diag_power.h"
#include "sys/pwrw_test_esp.h"

static pwrw_bridge_snapshot_t s_snap;
static pwrw_export_status_t s_st;
static uint32_t s_nvs_ack_seq;
static uint32_t s_ack_nvs_writes;
static uint32_t s_refresh_req_count;

static bool s_exp_live;
static uint32_t s_exp_start_ms;
static uint32_t s_exp_dur_ms;
static int s_exp_live_outcome = PWRW_EXPORT_ST_DONE;
static char s_exp_out_fail_file[32] = "medical_events.json";
static char s_exp_out_fail_reason[48] = "ESP_ERR_TIMEOUT";
static uint32_t s_exp_live_total_bytes = 223642u; // 218.4 KB

static void copy_cstr(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    size_t i = 0u;
    if (src != NULL) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static void sim_exp_tick(void)
{
    if (!s_exp_live) {
        return;
    }
    const uint32_t now = lv_tick_get();
    const uint32_t elapsed = (uint32_t)(now - s_exp_start_ms);
    if (s_exp_dur_ms == 0u || elapsed >= s_exp_dur_ms) {
        s_exp_live = false;
        s_st.state = s_exp_live_outcome;
        if (s_st.state == PWRW_EXPORT_ST_DONE) {
            s_st.files_done = s_st.files_total;
            s_st.files_succeeded_data = s_st.files_expected_data;
            s_st.progress_pct = 100u;
            s_st.manifest_written = true;
            s_st.total_bytes = s_exp_live_total_bytes;
            s_st.failed_file[0] = '\0';
            s_st.fail_reason[0] = '\0';
        } else if (s_st.state == PWRW_EXPORT_ST_PARTIAL) {
            s_st.files_done = s_st.files_total > 0u ? s_st.files_total - 1u : 0u;
            s_st.files_succeeded_data = s_st.files_expected_data > 0u
                                            ? s_st.files_expected_data - 1u : 0u;
            s_st.progress_pct = s_st.files_total > 0u
                                    ? (s_st.files_done * 100u) / s_st.files_total : 0u;
            s_st.manifest_written = true;
            s_st.total_bytes = s_exp_live_total_bytes > 1024u
                                   ? s_exp_live_total_bytes - 1024u : s_exp_live_total_bytes;
            copy_cstr(s_st.failed_file, sizeof(s_st.failed_file), s_exp_out_fail_file);
            copy_cstr(s_st.fail_reason, sizeof(s_st.fail_reason), s_exp_out_fail_reason);
        } else {
            s_st.manifest_written = false;
        }
        s_st.end_uptime_ms = now;
        s_st.duration_ms = (uint32_t)(now - s_st.start_uptime_ms);
        return;
    }
    s_st.state = PWRW_EXPORT_ST_RUNNING;
    const uint32_t pct = (elapsed * 100u) / s_exp_dur_ms;
    s_st.progress_pct = pct > 100u ? 100u : pct;
    s_st.files_done = s_st.files_total > 0u ? (s_st.progress_pct * s_st.files_total) / 100u : 0u;
    s_st.files_succeeded_data = s_st.files_done;
    s_st.manifest_written = false;
    s_st.last_progress_ms = now;
    s_st.duration_ms = elapsed;
}

void pwrw_sim_bridge_sync_derived(void)
{
    pwrw_supply_input_t *si = &s_snap.supply_in;
    si->vbus_present = s_snap.pwr.vbus_present;
    si->charging = s_snap.pwr.charging;
    si->pct_known = s_snap.pwr.pct_known;
    si->pct = s_snap.pwr.pct_known ? s_snap.pwr.ui_pct : PWRW_PCT_UNKNOWN;
    si->vbat_valid = s_snap.pwr.pct_known && s_snap.pwr.vbat_mv > 0u;
    si->vbat_mv = s_snap.pwr.vbat_mv;
    s_snap.supply_mode = pwrw_supply_classify(si);
    pwrw_health_input_t hin = {
        .pct_known = s_snap.pwr.pct_known,
        .consec_sample_errs = s_snap.pwr.consec_sample_errs,
        .rail_fix_fail = s_snap.pwr.rail_fix_fail,
        .i2c_resync_fail = s_snap.pwr.i2c_resync_fail,
        .rail_drift_events = s_snap.pwr.rail_drift_events,
        .adc_repair_count = s_snap.pwr.adc_repair_count,
    };
    s_snap.health = pwrw_health_eval(&hin);
    pwrw_review_classify(&s_snap.review_in, &s_snap.review_res);
    s_snap.review_ready = true;
    s_snap.version++;
}

void pwrw_sim_bridge_set_review_scenario(pwrw_review_class_t cls, bool unread,
                                         uint16_t pre_vbat_mv, uint8_t pre_pct,
                                         const char *time_label)
{
    pwrw_review_input_t *in = &s_snap.review_in;
    const uint32_t seq = in->seq != 0u ? in->seq : 120u;
    memset(in, 0, sizeof(*in));
    in->seq = seq;
    in->rtc_valid = true;
    in->boot_rtc_epoch_s = 1798190400LL;
    in->expected_manual_poweroff = (cls == PWRW_REVIEW_NORMAL);
    in->cur_vbat_valid = true;
    in->cur_vbat_mv = s_snap.pwr.vbat_mv > 0u ? s_snap.pwr.vbat_mv : 4064u;
    in->cur_pct = s_snap.pwr.pct_known ? s_snap.pwr.ui_pct : 93u;
    in->cur_vbus_good = s_snap.pwr.vbus_present;
    in->cur_vbus_mv = 4960u;

    switch (cls) {
    case PWRW_REVIEW_LOSS:
        in->reset_reason = PWRW_RESET_POWERON;
        in->incident_valid = true;
        in->incident_vbat_valid = pre_vbat_mv > 0u;
        in->incident_vbat_mv = pre_vbat_mv != 0u ? pre_vbat_mv : 4140u;
        in->incident_pct = pre_pct;
        in->incident_uptime_s = 7u * 3600u + 42u * 60u;
        in->incident_rtc_valid = true;
        in->incident_rtc_epoch_s = in->boot_rtc_epoch_s - 180;
        break;
    case PWRW_REVIEW_LOWVOLT:
        in->reset_reason = PWRW_RESET_POWERON;
        in->incident_valid = true;
        in->incident_vbat_valid = true;
        in->incident_vbat_mv = pre_vbat_mv != 0u ? pre_vbat_mv : 3440u;
        in->incident_pct = pre_pct;
        in->incident_uptime_s = 5u * 3600u + 10u * 60u;
        in->incident_rtc_valid = true;
        in->incident_rtc_epoch_s = in->boot_rtc_epoch_s - 180;
        break;
    case PWRW_REVIEW_PANIC:
        in->reset_reason = PWRW_RESET_PANIC;
        in->coredump_present = true;
        copy_cstr(in->panic_reason, sizeof(in->panic_reason),
                  "***ERROR*** A stack overflow in task ui_task has been detected.");
        copy_cstr(in->exc_task, sizeof(in->exc_task), "ui_task");
        break;
    case PWRW_REVIEW_USB:
        in->reset_reason = PWRW_RESET_USB;
        in->cur_vbat_mv = 4150u;
        in->cur_pct = 93u;
        in->cur_vbus_good = true;
        in->cur_vbus_mv = 4960u;
        break;
    case PWRW_REVIEW_SW_RESET:
        in->reset_reason = PWRW_RESET_SW;
        break;
    default:
        in->reset_reason = PWRW_RESET_POWERON;
        in->expected_manual_poweroff = true;
        break;
    }
    if (time_label != NULL) {
        copy_cstr(in->time_label, sizeof(in->time_label), time_label);
    }
    s_nvs_ack_seq = unread ? (uint32_t)(seq - 1u) : seq;
    pwrw_sim_bridge_sync_derived();
}

void pwrw_sim_bridge_reset_default(void)
{
    memset(&s_snap, 0, sizeof(s_snap));
    power_axp_status_snapshot_t *p = &s_snap.pwr;
    p->sample_ok = true;
    p->sample_age_ms = 12000u;
    p->vbat_mv = 4064u;
    p->last_raw_vbat_mv = 4064u;
    p->last_reg34 = 0x20u;
    p->raw_pct = 93u;
    p->ui_pct = 93u;
    p->smoothed_pct = 93u;
    p->pct_known = true;
    p->charging = false;
    p->vbus_present = false;
    p->vbus_valid = true;
    p->battery_present = true;
    p->read_ok = 120u;
    p->read_errs = 0u;
    p->consec_sample_errs = 0u;
    p->diag_valid = true;
    p->diag_age_ms = 12000u;
    p->diag_seq = 1u;
    p->diag.sample_err = 0;
    p->diag.vbat_mv = 4064u;
    p->diag.vbus_mv = 0u;
    p->diag.vsys_mv = 4071u;
    p->diag.die_raw = 7004u; // 22 + (7274-7004)/20 = 35.5°C
    p->diag.ts_raw = 16370u;
    p->diag.adc_ctrl = 0x1Fu;
    p->diag.adc_valid_mask = DIAG_ADC_VALID_VBAT | DIAG_ADC_VALID_VSYS | DIAG_ADC_VALID_DIE | DIAG_ADC_VALID_CTRL;
    p->diag.flags = DIAG_POWER_FLAG_BASE_VALID | DIAG_POWER_FLAG_ADC_VALID |
                    DIAG_POWER_FLAG_STATUS_VALID | DIAG_POWER_FLAG_BATTERY_PRESENT;

    s_snap.supply_in.pct = 93u;
    s_snap.interval_duration_s = 2u * 3600u + 15u * 60u;
    s_snap.interval_start_rtc_epoch_s = 1798190400LL - (int64_t)s_snap.interval_duration_s;
    s_snap.interval_restored = false;
    s_snap.health = PWRW_HEALTH_OK;

    s_snap.rec_busy = false;
    s_snap.ota_busy = false;
    s_snap.ble_dl_busy = false;
    s_snap.format_busy = false;
    s_snap.sd_mounted = true;
    s_snap.metronome_running = false;
    s_snap.pslog_running = false;

    s_snap.log_ring.enabled = true;
    s_snap.log_ring.capacity_bytes = 65536u;
    s_snap.log_ring.used_bytes = 60000u;
    s_snap.log_ring.dropped_bytes = 0u;

    pwrw_sim_bridge_set_review_scenario(PWRW_REVIEW_LOSS, false, 4140u, 93u, "今天 08:42");

    memset(&s_st, 0, sizeof(s_st));
    s_st.state = PWRW_EXPORT_ST_IDLE;
    s_st.block_gate = PWRW_EXPORT_GATE_OK;
    s_st.files_total = 8u;
    s_st.files_expected_data = 7u;
    s_st.redact_names = true;
    s_st.worker_stack_hwm_bytes = 5064u;
    copy_cstr(s_st.dir_name, sizeof(s_st.dir_name), "DIAG_20261225_091500");
    copy_cstr(s_st.dir_path, sizeof(s_st.dir_path), "/sdcard/DIAG_20261225_091500");
    s_exp_live = false;
    s_exp_dur_ms = 1500u;
    s_exp_live_outcome = PWRW_EXPORT_ST_DONE;
    s_exp_live_total_bytes = 223642u;
    s_nvs_ack_seq = s_snap.review_in.seq;
}

pwrw_bridge_snapshot_t *pwrw_sim_bridge_edit(void)
{
    return &s_snap;
}

bool pwrw_bridge_get_snapshot(pwrw_bridge_snapshot_t *out)
{
    if (out == NULL) {
        return false;
    }
    sim_exp_tick();
    *out = s_snap;
    out->review_ack_seq = s_nvs_ack_seq;
    out->has_unread_review = s_snap.review_ready &&
                             pwrw_review_is_unread(&s_snap.review_res,
                                                   s_snap.review_in.seq, s_nvs_ack_seq);
    pwrw_export_esp_get_status(&out->export_st);
    return true;
}

void pwrw_bridge_request_refresh(void)
{
    s_refresh_req_count++;
}

void pwrw_bridge_request_ack_review(void)
{
    s_ack_nvs_writes++;
    s_nvs_ack_seq = s_snap.review_in.seq;
    s_snap.review_ack_seq = s_nvs_ack_seq;
    s_snap.has_unread_review = pwrw_review_is_unread(&s_snap.review_res,
                                                     s_snap.review_in.seq, s_nvs_ack_seq);
    s_snap.version++;
}

void pwrw_sim_bridge_simulated_reboot(void)
{
    s_snap.review_ack_seq = s_nvs_ack_seq;
    s_snap.has_unread_review = s_snap.review_ready &&
                               pwrw_review_is_unread(&s_snap.review_res,
                                                     s_snap.review_in.seq, s_nvs_ack_seq);
    s_snap.uptime_ms = 0u;
    s_snap.version++;
}

uint32_t pwrw_sim_bridge_ack_seq_nvs(void)
{
    return s_nvs_ack_seq;
}

uint32_t pwrw_sim_bridge_ack_nvs_write_count(void)
{
    return s_ack_nvs_writes;
}

uint32_t pwrw_sim_bridge_refresh_req_count(void)
{
    return s_refresh_req_count;
}

pwrw_export_gate_t pwrw_export_check_gate_now(void)
{
    pwrw_export_gate_in_t in;
    memset(&in, 0, sizeof(in));
    in.sd_mounted = s_snap.sd_mounted;
    in.format_busy = s_snap.format_busy;
    in.rec_busy = s_snap.rec_busy;
    in.ota_busy = s_snap.ota_busy;
    in.dl_busy = s_snap.ble_dl_busy;
    in.pslog_running = s_snap.pslog_running || pwrw_test_esp_is_active();
    in.export_running = pwrw_export_is_running();
    in.sd_free_bytes = PWRW_EXPORT_MIN_FREE_BYTES;
    return pwrw_export_gate_check(&in);
}

pwrw_export_gate_t pwrw_export_request_start(bool redact_names)
{
    pwrw_export_gate_t gate = pwrw_export_check_gate_now();
    if (gate != PWRW_EXPORT_GATE_OK) {
        s_st.block_gate = gate;
        return gate;
    }
    const uint32_t now = lv_tick_get();
    s_st.block_gate = PWRW_EXPORT_GATE_OK;
    s_st.state = PWRW_EXPORT_ST_RUNNING;
    s_st.manifest_written = false;
    s_st.redact_names = redact_names;
    s_st.files_done = 0u;
    s_st.files_succeeded_data = 0u;
    s_st.progress_pct = 0u;
    s_st.total_bytes = 0u;
    s_st.failed_file[0] = '\0';
    s_st.fail_reason[0] = '\0';
    s_st.start_uptime_ms = now;
    s_st.end_uptime_ms = 0u;
    s_st.duration_ms = 0u;
    s_st.last_progress_ms = now;
    s_st.stalled = false;
    s_exp_start_ms = now;
    if (s_exp_dur_ms == 0u) {
        s_exp_dur_ms = 1500u;
    }
    s_exp_live = true;
    return PWRW_EXPORT_GATE_OK;
}

void pwrw_export_request_cancel(void)
{
    if (s_exp_live || s_st.state == PWRW_EXPORT_ST_RUNNING || s_st.state == PWRW_EXPORT_ST_QUEUED) {
        s_exp_live = false;
        s_st.state = PWRW_EXPORT_ST_CANCELLED;
        s_st.manifest_written = false;
        s_st.end_uptime_ms = lv_tick_get();
    }
}

void pwrw_export_notify_recording_start(void)
{
    if (s_exp_live) {
        s_exp_live = false;
        s_st.state = PWRW_EXPORT_ST_ABORTED_REC;
        s_st.manifest_written = false;
    }
}

bool pwrw_export_is_running(void)
{
    sim_exp_tick();
    return s_st.state == PWRW_EXPORT_ST_RUNNING || s_st.state == PWRW_EXPORT_ST_QUEUED;
}

void pwrw_export_esp_get_status(pwrw_export_status_t *out)
{
    if (out == NULL) {
        return;
    }
    sim_exp_tick();
    *out = s_st;
}

const char *pwrw_export_state_name(int state)
{
    static const char *const names[] = {
        "idle", "queued", "running", "done", "partial", "error", "cancelled", "aborted_rec",
    };
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}

void pwrw_sim_bridge_set_export_preset(int st, uint32_t files_done, uint32_t files_total,
                                       uint32_t progress_pct)
{
    s_exp_live = false;
    s_st.state = st;
    s_st.files_done = files_done;
    s_st.files_total = files_total;
    s_st.progress_pct = progress_pct;
    s_st.files_expected_data = files_total > 0u ? files_total - 1u : 0u;
    s_st.files_succeeded_data = files_done > 0u ? files_done - 1u : 0u;
    s_st.manifest_written = (st == PWRW_EXPORT_ST_DONE || st == PWRW_EXPORT_ST_PARTIAL);
    s_st.total_bytes = 223642u;
    s_st.redact_names = true;
    copy_cstr(s_st.dir_name, sizeof(s_st.dir_name), "DIAG_20261225_091500");
    s_st.worker_stack_hwm_bytes = 5064u;
    if (st == PWRW_EXPORT_ST_PARTIAL) {
        s_st.files_done = files_done;
        s_st.progress_pct = progress_pct;
        copy_cstr(s_st.failed_file, sizeof(s_st.failed_file), "medical_events.json");
        copy_cstr(s_st.fail_reason, sizeof(s_st.fail_reason), "用药事件存储读取超时");
    } else {
        s_st.failed_file[0] = '\0';
        s_st.fail_reason[0] = '\0';
    }
}

void pwrw_sim_bridge_set_export_live_outcome(int final_state, const char *failed_file,
                                             const char *fail_reason)
{
    s_exp_live_outcome = final_state;
    if (failed_file != NULL) {
        copy_cstr(s_exp_out_fail_file, sizeof(s_exp_out_fail_file), failed_file);
    }
    if (fail_reason != NULL) {
        copy_cstr(s_exp_out_fail_reason, sizeof(s_exp_out_fail_reason), fail_reason);
    }
}
