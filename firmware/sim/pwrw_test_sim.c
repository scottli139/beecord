#include "pwrw_test_sim.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "pwrw_bridge_sim.h"
#include "sys/pwrw_model.h"

static pwrw_test_esp_status_t s_t;
static bool s_frozen;
static bool s_live;
static uint32_t s_live_start_ms;
static uint32_t s_sim_seq = 12u;

static void copy_cap(char *dst, size_t cap, const char *src)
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

void pwrw_test_sim_make_slot(pwrw_test_report_slot_t *slot, const char *csv_name,
                             uint32_t requested_s, uint32_t elapsed_s, uint32_t eff_s, uint32_t lit_s,
                             uint16_t vbat_start, uint16_t vbat_end, int32_t pct_s, int32_t pct_e,
                             double slope, bool has_slope, uint8_t status, uint8_t reason)
{
    if (slot == NULL) {
        return;
    }
    memset(slot, 0, sizeof(*slot));
    pwrw_test_report_t *r = &slot->report;
    r->requested_duration_s = requested_s;
    r->elapsed_s = elapsed_s;
    r->effective_screen_off_s = eff_s;
    r->screen_on_s = lit_s;
    r->pct_start = pct_s;
    r->pct_end = pct_e;
    r->has_slope = has_slope;
    r->slope_mv_per_min = slope;
    r->vbat_refs_valid = (vbat_start > 0u && vbat_end > 0u);
    r->vbat_ref_start_mv = vbat_start;
    r->vbat_ref_end_mv = vbat_end;
    pwrw_test_report_canonicalize(r);
    r->badge = pwrw_test_badge_for((pwrw_test_status_t)status, r->has_slope, lit_s);
    slot->test_status = status;
    slot->reason = reason;
    copy_cap(slot->csv_name, sizeof(slot->csv_name), csv_name);
    slot->json_name[0] = '\0';
    if (csv_name != NULL) {
        const size_t l = strlen(csv_name);
        if (l > 4u && strcmp(csv_name + l - 4u, ".CSV") == 0) {
            copy_cap(slot->json_name, sizeof(slot->json_name), csv_name);
            memcpy(slot->json_name + l - 4u, ".json", 6u);
        }
    }
}

static void update_last_from_cur(void)
{
    s_t.last = s_t.cur;
    s_t.has_last_report = true;
    (void)pwrw_test_format_slope_text(&s_t.last.report, s_t.last_slope_text,
                                      sizeof(s_t.last_slope_text));
}

void pwrw_test_sim_reset(void)
{
    memset(&s_t, 0, sizeof(s_t));
    s_t.dur_min = 10u;
    s_t.stage = PWRW_TEST_STAGE_IDLE;
    s_t.pct_now = 93u;
    s_t.vbat_now_mv = 4064u;
    s_t.version = 1u;
    s_frozen = false;
    s_live = false;
    s_live_start_ms = 0u;
}

pwrw_test_esp_status_t *pwrw_test_sim_edit(void)
{
    return &s_t;
}

void pwrw_test_sim_commit(void)
{
    s_t.version++;
}

void pwrw_test_sim_set_frozen(bool frozen)
{
    s_frozen = frozen;
    if (frozen) {
        s_live = false;
    }
}

static void sim_advance(void)
{
    if (!s_live || s_frozen || s_t.stage != PWRW_TEST_STAGE_RUNNING) {
        return;
    }
    const uint32_t now = lv_tick_get();
    const uint32_t el_ms = (uint32_t)(now - s_live_start_ms);
    const uint32_t total_ms = s_t.total_s * 1000u;
    s_t.elapsed_s = el_ms / 1000u;
    s_t.remain_s = total_ms > el_ms ? (total_ms - el_ms + 999u) / 1000u : 0u;
    s_t.eff_off_s = s_t.elapsed_s;
    s_t.lit_s = 0u;
    if (el_ms >= total_ms) {
        s_live = false;
        const uint16_t end_mv = s_t.vbat_now_mv > 11u ? (uint16_t)(s_t.vbat_now_mv - 11u) : s_t.vbat_now_mv;
        pwrw_test_sim_make_slot(&s_t.cur, s_t.cur.csv_name, s_t.total_s, s_t.total_s, s_t.total_s, 0u,
                                s_t.vbat_now_mv, end_mv, 93, 93, -1.10, true,
                                PWRW_TEST_STATUS_DONE, PWRW_TEST_REASON_DURATION);
        s_t.vbat_now_mv = end_mv;
        s_t.eff_off_s = s_t.cur.report.effective_screen_off_s;
        s_t.lit_s = s_t.cur.report.screen_on_s;
        s_t.elapsed_s = s_t.cur.report.elapsed_s;
        s_t.remain_s = 0u;
        s_t.stage = PWRW_TEST_STAGE_REPORT;
        s_t.running = false;
        s_t.finishing = false;
        ++s_t.report_event_seq;
        update_last_from_cur();
    }
}

void pwrw_test_esp_get_status(pwrw_test_esp_status_t *out)
{
    if (out == NULL) {
        return;
    }
    sim_advance();
    *out = s_t;
}

pwrw_test_block_t pwrw_test_esp_request_start(uint8_t dur_min)
{
    if (!pwrw_test_duration_min_valid(dur_min)) {
        return PWRW_TEST_BLOCK_LOW_PCT;
    }
    if (pwrw_test_esp_is_active()) {
        return PWRW_TEST_BLOCK_SLOG;
    }
    pwrw_bridge_snapshot_t *e = pwrw_sim_bridge_edit();
    pwrw_test_gate_in_t gin;
    memset(&gin, 0, sizeof(gin));
    gin.vbus_sample_ok = e->pwr.sample_ok;
    gin.vbus_present = e->supply_in.vbus_present || e->pwr.vbus_present;
    gin.rec_busy = e->rec_busy;
    gin.fw_busy = e->ota_busy;
    gin.export_busy = pwrw_export_is_running();
    gin.slog_running = e->pslog_running;
    gin.format_busy = e->format_busy;
    gin.metronome_running = e->metronome_running;
    gin.sd_mounted = e->sd_mounted;
    gin.sd_free_bytes = PWRW_TEST_MIN_FREE_BYTES;
    gin.pct_known = e->supply_in.pct_known;
    gin.pct = e->supply_in.pct;
    gin.power_low_confirmed = e->pwr.low_pct_confirmed || e->pwr.vlow_confirmed;
    const pwrw_test_block_t blk = pwrw_test_gate_check(&gin);
    if (blk != PWRW_TEST_BLOCK_OK) {
        return blk;
    }

    char csv_n[24];
    if (pwrw_test_make_csv_filename(s_sim_seq, csv_n, sizeof(csv_n)) != 0) {
        return PWRW_TEST_BLOCK_SD;
    }
    s_sim_seq = s_sim_seq < 9999u ? (s_sim_seq + 1u) : 1u;
    s_t.dur_min = dur_min;
    s_t.total_s = pwrw_test_duration_to_sec(dur_min);
    s_t.elapsed_s = 0u;
    s_t.remain_s = s_t.total_s;
    s_t.eff_off_s = 0u;
    s_t.lit_s = 0u;
    s_t.vbat_now_mv = e->pwr.vbat_mv > 0u ? e->pwr.vbat_mv : 4064u;
    s_t.pct_now = e->supply_in.pct;
    s_t.stage = PWRW_TEST_STAGE_RUNNING;
    s_t.running = true;
    s_t.finishing = false;
    memset(&s_t.cur, 0, sizeof(s_t.cur));
    copy_cap(s_t.cur.csv_name, sizeof(s_t.cur.csv_name), csv_n);
    s_frozen = false;
    s_live = true;
    s_live_start_ms = lv_tick_get();
    s_t.version++;
    return PWRW_TEST_BLOCK_OK;
}

void pwrw_test_esp_finish_early(void)
{
    if (s_t.stage != PWRW_TEST_STAGE_RUNNING) {
        return;
    }
    sim_advance();
    if (s_t.stage != PWRW_TEST_STAGE_RUNNING) {
        return; // 推进中已自然完成
    }
    s_live = false;
    s_frozen = true;
    const bool has_slope = s_t.eff_off_s >= PWRW_TEST_MIN_SLOPE_EFF_S;
    const uint16_t st_mv = s_t.vbat_now_mv + (uint16_t)(s_t.eff_off_s / 60u);
    pwrw_test_sim_make_slot(&s_t.cur, s_t.cur.csv_name, s_t.total_s, s_t.elapsed_s, s_t.eff_off_s,
                            s_t.lit_s, st_mv, s_t.vbat_now_mv, 93, 93, -1.10, has_slope,
                            PWRW_TEST_STATUS_EARLY, PWRW_TEST_REASON_USER_EARLY);
    s_t.stage = PWRW_TEST_STAGE_REPORT;
    s_t.running = false;
    s_t.finishing = false;
    s_t.remain_s = 0u;
    ++s_t.report_event_seq;
    update_last_from_cur();
    s_t.version++;
}

void pwrw_test_esp_request_cancel(void)
{
    if (!pwrw_test_esp_is_active()) {
        return;
    }
    s_live = false;
    s_frozen = false;
    s_t.stage = PWRW_TEST_STAGE_IDLE;
    s_t.running = false;
    s_t.finishing = false;
    s_t.remain_s = 0u;
    memset(&s_t.cur, 0, sizeof(s_t.cur));
    ++s_t.cancel_event_seq;
    s_t.version++;
}

bool pwrw_test_esp_is_active(void)
{
    return s_t.stage == PWRW_TEST_STAGE_RUNNING || s_t.stage == PWRW_TEST_STAGE_STOPPING ||
           s_t.stage == PWRW_TEST_STAGE_FINALIZING;
}
