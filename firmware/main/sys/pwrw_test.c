#include "pwrw_test.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void sb_putc(char *out, size_t cap, size_t *used, bool *ovf, char c)
{
    if (*ovf) {
        return;
    }
    if (*used + 1u >= cap) {
        *ovf = true;
        if (cap > 0u) {
            out[0] = '\0';
        }
        return;
    }
    out[(*used)++] = c;
    out[*used] = '\0';
}

static void sb_appendf(char *out, size_t cap, size_t *used, bool *ovf, const char *fmt, ...)
{
    if (*ovf) {
        return;
    }
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        *ovf = true;
        if (cap > 0u) {
            out[0] = '\0';
        }
        return;
    }
    for (int i = 0; i < n; ++i) {
        sb_putc(out, cap, used, ovf, tmp[i]);
    }
}

static bool valid_ascii_token(const char *s, const char *allowed_extra, size_t max_len)
{
    if (s == NULL || s[0] == '\0') {
        return false;
    }
    size_t len = 0u;
    for (const char *p = s; *p != '\0'; ++p) {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        (allowed_extra != NULL && strchr(allowed_extra, c) != NULL);
        if (!ok) {
            return false;
        }
        ++len;
        if (len > max_len) {
            return false;
        }
    }
    return true;
}

static bool parse_u32_dec(const char *s, size_t len, uint32_t *out)
{
    if (s == NULL || len == 0u || out == NULL) {
        return false;
    }
    size_t i = 0u;
    while (i < len && (s[i] == ' ' || s[i] == '\t')) {
        ++i;
    }
    while (len > i && (s[len - 1u] == ' ' || s[len - 1u] == '\t')) {
        --len;
    }
    if (i >= len || len - i > 10u) {
        return false;
    }
    uint64_t val = 0u;
    for (size_t k = i; k < len; ++k) {
        if (s[k] < '0' || s[k] > '9') {
            return false;
        }
        val = val * 10u + (uint64_t)(s[k] - '0');
        if (val > UINT32_MAX) {
            return false;
        }
    }
    *out = (uint32_t)val;
    return true;
}

static bool parse_u8_hex(const char *s, size_t len, uint8_t *out)
{
    if (s == NULL || len == 0u || out == NULL) {
        return false;
    }
    size_t i = 0u;
    while (i < len && (s[i] == ' ' || s[i] == '\t')) {
        ++i;
    }
    while (len > i && (s[len - 1u] == ' ' || s[len - 1u] == '\t')) {
        --len;
    }
    size_t n = len - i;
    if (n >= 2u && s[i] == '0' && (s[i + 1u] == 'x' || s[i + 1u] == 'X')) {
        i += 2u;
        n -= 2u;
    }
    if (n == 0u || n > 2u) {
        return false;
    }
    uint32_t val = 0u;
    for (size_t k = i; k < i + n; ++k) {
        char c = s[k];
        uint32_t d;
        if (c >= '0' && c <= '9') {
            d = (uint32_t)(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            d = (uint32_t)(c - 'A') + 10u;
        } else if (c >= 'a' && c <= 'f') {
            d = (uint32_t)(c - 'a') + 10u;
        } else {
            return false;
        }
        val = (val << 4) | d;
    }
    *out = (uint8_t)val;
    return true;
}

pwrw_test_block_t pwrw_test_gate_check(const pwrw_test_gate_in_t *in)
{
    if (in == NULL) {
        return PWRW_TEST_BLOCK_VBUS;
    }
    // G1：确实未接外部供电（且 VBUS 状态本身必须可信）。
    if (!in->vbus_sample_ok || in->vbus_present) {
        return PWRW_TEST_BLOCK_VBUS;
    }
    // G2：录音优先。
    if (in->rec_busy) {
        return PWRW_TEST_BLOCK_REC;
    }
    // G3：冲突后台任务。
    if (in->fw_busy) {
        return PWRW_TEST_BLOCK_FW;
    }
    if (in->export_busy) {
        return PWRW_TEST_BLOCK_EXPORT;
    }
    if (in->slog_running) {
        return PWRW_TEST_BLOCK_SLOG;
    }
    if (in->format_busy) {
        return PWRW_TEST_BLOCK_FORMAT;
    }
    // G4：节拍器负载互斥。
    if (in->metronome_running) {
        return PWRW_TEST_BLOCK_METRONOME;
    }
    // G5：TF 卡可用与预留空间。
    if (!in->sd_mounted || in->sd_free_bytes < PWRW_TEST_MIN_FREE_BYTES) {
        return PWRW_TEST_BLOCK_SD;
    }
    // G6：电量已知且 >=20%（拍板第 2 项 A）。
    if (!in->pct_known) {
        return PWRW_TEST_BLOCK_PCT_UNKNOWN;
    }
    if (in->pct < PWRW_TEST_GATE_MIN_PCT || in->power_low_confirmed) {
        return PWRW_TEST_BLOCK_LOW_PCT;
    }
    return PWRW_TEST_BLOCK_OK;
}

bool pwrw_test_duration_min_valid(uint32_t dur_min)
{
    return dur_min == 5u || dur_min == 10u || dur_min == 20u;
}

uint32_t pwrw_test_duration_to_sec(uint32_t dur_min)
{
    return pwrw_test_duration_min_valid(dur_min) ? dur_min * 60u : 0u;
}

bool pwrw_test_med_prompt_detected(const uint8_t *prev_counts, uint8_t prev_count,
                                   const uint8_t *cur_counts, uint8_t cur_count)
{
    if (prev_counts == NULL || cur_counts == NULL) {
        return false;
    }
    if (prev_count != cur_count) {
        return true;
    }
    for (uint8_t i = 0u; i < prev_count; ++i) {
        if (cur_counts[i] != prev_counts[i]) {
            return true;
        }
    }
    return false;
}

pwrw_test_abort_t pwrw_test_abort_check(const pwrw_test_monitor_in_t *in)
{
    if (in == NULL) {
        return PWRW_TEST_RUN;
    }
    if (in->med_prompted) {
        return PWRW_TEST_ABORT_MED;
    }
    if (in->rec_busy) {
        return PWRW_TEST_ABORT_REC;
    }
    if (in->vbus_good_streak >= PWRW_TEST_VBUS_ABORT_STREAK) {
        return PWRW_TEST_ABORT_USB;
    }
    if (!in->charging &&
        ((in->pct_known && in->pct < PWRW_TEST_ABORT_LOW_PCT) || in->power_low_confirmed || in->vlow_confirmed)) {
        return PWRW_TEST_ABORT_LOW;
    }
    if (in->fw_busy) {
        return PWRW_TEST_ABORT_FW;
    }
    if (in->metronome_running) {
        return PWRW_TEST_ABORT_METRO;
    }
    return PWRW_TEST_RUN;
}

const char *pwrw_test_reason_key(pwrw_test_reason_t reason)
{
    switch (reason) {
    case PWRW_TEST_REASON_DURATION: return "duration";
    case PWRW_TEST_REASON_USER_EARLY: return "user_early";
    case PWRW_TEST_REASON_MED: return "med";
    case PWRW_TEST_REASON_USB: return "usb";
    case PWRW_TEST_REASON_REC: return "rec";
    case PWRW_TEST_REASON_LOW: return "low";
    case PWRW_TEST_REASON_FW: return "fw";
    case PWRW_TEST_REASON_METRO: return "metro";
    case PWRW_TEST_REASON_SD_IO: return "sd_io";
    default: return "user_early";
    }
}

const char *pwrw_test_status_key(pwrw_test_status_t status)
{
    switch (status) {
    case PWRW_TEST_STATUS_DONE: return "done";
    case PWRW_TEST_STATUS_EARLY: return "early";
    case PWRW_TEST_STATUS_ABORTED: return "aborted";
    default: return "aborted";
    }
}

int pwrw_test_parse_csv_line(const char *line, pwrw_test_row_t *out)
{
    if (line == NULL || out == NULL) {
        return -1;
    }
    const char *p = line;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        ++p;
    }
    if (*p == '\0' || *p == '#') {
        return 1;
    }
    if (strncmp(p, "t_ms,", 5) == 0) {
        return 1;
    }

    char fields[10][16];
    uint8_t fi = 0u;
    const char *start = p;
    const char *q = p;
    for (;;) {
        if (*q == ',' || *q == '\0' || *q == '\r' || *q == '\n') {
            if (fi >= 10u) {
                return -1;
            }
            size_t len = (size_t)(q - start);
            if (len == 0u || len >= sizeof(fields[0])) {
                return -1;
            }
            memcpy(fields[fi], start, len);
            fields[fi][len] = '\0';
            ++fi;
            if (*q != ',') {
                break;
            }
            start = q + 1;
        }
        ++q;
        // 防异常超长无逗号输入无限扫描已由 NUL 终止保证；限制最大行长 512 字节。
        if ((size_t)(q - p) > 512u) {
            return -1;
        }
    }
    if (fi != 10u) {
        return -1;
    }

    uint32_t t_ms, up_ms, vbat_mv, vbus_mv, vsys_mv, scr_off, err;
    uint8_t st1, st2, reg34;
    if (!parse_u32_dec(fields[0], strlen(fields[0]), &t_ms) ||
        !parse_u32_dec(fields[1], strlen(fields[1]), &up_ms) ||
        !parse_u8_hex(fields[2], strlen(fields[2]), &st1) ||
        !parse_u8_hex(fields[3], strlen(fields[3]), &st2) ||
        !parse_u32_dec(fields[4], strlen(fields[4]), &vbat_mv) ||
        !parse_u32_dec(fields[5], strlen(fields[5]), &vbus_mv) ||
        !parse_u32_dec(fields[6], strlen(fields[6]), &vsys_mv) ||
        !parse_u8_hex(fields[7], strlen(fields[7]), &reg34) ||
        !parse_u32_dec(fields[8], strlen(fields[8]), &scr_off) ||
        !parse_u32_dec(fields[9], strlen(fields[9]), &err)) {
        return -1;
    }

    memset(out, 0, sizeof(*out));
    out->t_ms = t_ms;
    out->up_ms = up_ms;
    out->st1 = st1;
    out->st2 = st2;
    out->vbat_mv = vbat_mv;
    out->vbus_mv = vbus_mv;
    out->vsys_mv = vsys_mv;
    out->reg34 = reg34;
    out->scr_off = scr_off != 0u ? 1u : 0u;
    out->err = err;
    return 0;
}

int pwrw_test_make_name(uint32_t seq, char *name_out, size_t name_cap)
{
    if (name_out == NULL || seq > 9999u || name_cap < 9u) {
        return -1;
    }
    (void)snprintf(name_out, name_cap, "W2T_%04u", (unsigned)seq);
    return 0;
}

int pwrw_test_make_csv_filename(uint32_t seq, char *file_out, size_t file_cap)
{
    if (file_out == NULL || seq > 9999u || file_cap < 18u) {
        return -1;
    }
    (void)snprintf(file_out, file_cap, "PL_W2T_%04u.CSV", (unsigned)seq);
    return 0;
}

int pwrw_test_make_json_filename(uint32_t seq, char *file_out, size_t file_cap)
{
    if (file_out == NULL || seq > 9999u || file_cap < 18u) {
        return -1;
    }
    (void)snprintf(file_out, file_cap, "PL_W2T_%04u.json", (unsigned)seq);
    return 0;
}

void pwrw_test_analyzer_init(pwrw_test_analyzer_t *acc)
{
    if (acc != NULL) {
        memset(acc, 0, sizeof(*acc));
    }
}

static void interval_flush_prev(pwrw_test_analyzer_t *acc, uint32_t dt_ms)
{
    if (!acc->prev_valid) {
        return;
    }
    if (dt_ms > PWRW_TEST_FIT_MAX_GAP_MS) {
        acc->sum_other_ms += dt_ms; // 长断档单独计入 other，不归入熄屏或亮屏
        return;
    }
    if (acc->prev_is_eff) {
        acc->sum_eff_off_ms += dt_ms;
    } else if (acc->prev_scr_on) {
        acc->sum_screen_on_ms += dt_ms;
    } else {
        acc->sum_other_ms += dt_ms;
    }
}

static uint16_t head15_mean(const pwrw_test_analyzer_t *acc)
{
    uint32_t sum = 0u;
    const uint32_t n = acc->head15_n;
    for (uint32_t i = 0u; i < n; ++i) {
        sum += acc->head15_mv[i];
    }
    return n > 0u ? (uint16_t)((sum + n / 2u) / n) : 0u;
}

static uint16_t tail15_mean(const pwrw_test_analyzer_t *acc)
{
    const uint32_t n = acc->tail15_count;
    return n > 0u ? (uint16_t)((acc->tail15_sum + n / 2u) / n) : 0u;
}

static void seg_close(pwrw_test_analyzer_t *acc)
{
    if (!acc->seg_active) {
        return;
    }
    const uint32_t span_ms = acc->seg_last_ms >= acc->seg_first_ms
                                 ? (acc->seg_last_ms - acc->seg_first_ms) : 0u;
    if (acc->seg_n >= PWRW_TEST_MIN_SEG_POINTS && span_ms >= PWRW_TEST_MIN_SEG_SPAN_MS) {
        const double n = (double)acc->seg_n;
        const double s_tt_seg = acc->seg_sum_dt2 - (acc->seg_sum_dt * acc->seg_sum_dt) / n;
        const double s_tv_seg = acc->seg_sum_dtdv - (acc->seg_sum_dt * acc->seg_sum_dv) / n;
        if (s_tt_seg > 0.0) {
            acc->s_tt += s_tt_seg;
            acc->s_tv += s_tv_seg;
            ++acc->fit_seg_count;
            if (!acc->ref_done) {
                acc->ref_start_mv = head15_mean(acc);
                acc->ref_done = true;
            }
            acc->ref_end_mv = tail15_mean(acc);
        } else {
            ++acc->segments_dropped;
        }
    } else {
        ++acc->segments_dropped;
    }
    acc->seg_active = false;
}

static void seg_add_point(pwrw_test_analyzer_t *acc, uint32_t t_ms, uint16_t vbat_mv)
{
    if (!acc->seg_active) {
        acc->seg_active = true;
        acc->seg_first_ms = t_ms;
        acc->seg_last_ms = t_ms;
        acc->seg_n = 0u;
        acc->seg_v0 = vbat_mv;
        acc->seg_sum_dt = 0.0;
        acc->seg_sum_dt2 = 0.0;
        acc->seg_sum_dv = 0.0;
        acc->seg_sum_dtdv = 0.0;
        acc->head15_n = 0u;
        acc->tail15_pos = 0u;
        acc->tail15_count = 0u;
        acc->tail15_sum = 0u;
    }
    const double dt = (double)((int64_t)t_ms - (int64_t)acc->seg_first_ms) / 1000.0;
    const double dv = (double)((int32_t)vbat_mv - (int32_t)acc->seg_v0);
    acc->seg_sum_dt += dt;
    acc->seg_sum_dt2 += dt * dt;
    acc->seg_sum_dv += dv;
    acc->seg_sum_dtdv += dt * dv;
    ++acc->seg_n;
    acc->seg_last_ms = t_ms;

    if (acc->head15_n < 15u) {
        acc->head15_mv[acc->head15_n++] = vbat_mv;
    }
    if (acc->tail15_count < 15u) {
        acc->tail15_mv[acc->tail15_pos] = vbat_mv;
        acc->tail15_sum += vbat_mv;
        ++acc->tail15_count;
        acc->tail15_pos = (acc->tail15_pos + 1u) % 15u;
    } else {
        acc->tail15_sum += (uint32_t)vbat_mv - acc->tail15_mv[acc->tail15_pos];
        acc->tail15_mv[acc->tail15_pos] = vbat_mv;
        acc->tail15_pos = (acc->tail15_pos + 1u) % 15u;
    }
}

static bool row_is_eff_off_point(const pwrw_test_row_t *row)
{
    return row->err == 0u &&
           (row->st1 & PWRW_TEST_VBUS_FLAG) == 0u &&
           row->scr_off != 0u &&
           row->vbat_mv >= PWRW_TEST_VBAT_MIN_VALID_MV &&
           row->vbat_mv <= PWRW_TEST_VBAT_MAX_VALID_MV;
}

void pwrw_test_analyzer_feed_row(pwrw_test_analyzer_t *acc, const pwrw_test_row_t *row)
{
    if (acc == NULL || row == NULL) {
        return;
    }
    if (!acc->any_row) {
        acc->any_row = true;
        acc->first_t_ms = row->t_ms;
        acc->last_t_ms = row->t_ms;
    } else if (row->t_ms > acc->last_t_ms) {
        acc->last_t_ms = row->t_ms;
    }
    ++acc->rows_total;

    // 先结算上一行到当前行的区间时长，再更新当前行归属。
    if (acc->prev_valid) {
        uint32_t dt_ms = row->t_ms > acc->prev_t_ms ? (row->t_ms - acc->prev_t_ms) : 0u;
        interval_flush_prev(acc, dt_ms);
        acc->last_dt_ms = (dt_ms > 0u && dt_ms <= PWRW_TEST_FIT_MAX_GAP_MS) ? dt_ms : acc->last_dt_ms;
    }
    acc->prev_valid = true;
    acc->prev_t_ms = row->t_ms;
    acc->prev_is_eff = row_is_eff_off_point(row);
    acc->prev_scr_on = (row->scr_off == 0u);

    if (!row_is_eff_off_point(row)) {
        seg_close(acc);
        ++acc->rows_skipped;
        return;
    }

    if ((int64_t)row->t_ms - (int64_t)acc->first_t_ms < (int64_t)PWRW_TEST_SETTLE_MS) {
        seg_close(acc);
        return;
    }

    if (acc->seg_active) {
        const int64_t gap = (int64_t)row->t_ms - (int64_t)acc->seg_last_ms;
        if (gap < 1 || gap > (int64_t)PWRW_TEST_FIT_MAX_GAP_MS) {
            seg_close(acc);
        }
    }
    seg_add_point(acc, row->t_ms, (uint16_t)row->vbat_mv);
}

pwrw_test_badge_t pwrw_test_badge_for(pwrw_test_status_t status, bool has_slope, uint32_t lit_s)
{
    if (!has_slope) {
        return PWRW_TEST_BADGE_INSUFFICIENT;
    }
    if (status == PWRW_TEST_STATUS_DONE) {
        return lit_s == 0u ? PWRW_TEST_BADGE_COMPLETE : PWRW_TEST_BADGE_REF_VALID;
    }
    return PWRW_TEST_BADGE_REF_EARLY;
}

int pwrw_test_analyzer_finish(pwrw_test_analyzer_t *acc, uint32_t requested_duration_s,
                              pwrw_test_status_t status, int32_t pct_start, int32_t pct_end,
                              pwrw_test_report_t *out)
{
    if (acc == NULL || out == NULL) {
        return -1;
    }
    // 末行覆盖区间取最后一次有效间隔（无则默认 1000ms）。
    interval_flush_prev(acc, acc->last_dt_ms > 0u ? acc->last_dt_ms : 1000u);
    seg_close(acc);
    memset(out, 0, sizeof(*out));

    out->requested_duration_s = requested_duration_s;
    const uint64_t total_ms = acc->sum_eff_off_ms + acc->sum_screen_on_ms + acc->sum_other_ms;
    const uint32_t total_s = (uint32_t)((total_ms + 500u) / 1000u);
    const uint32_t eff_s = (uint32_t)((acc->sum_eff_off_ms + 500u) / 1000u);
    out->elapsed_s = total_s;
    out->effective_screen_off_s = eff_s;
    out->screen_on_s = (uint32_t)((acc->sum_screen_on_ms + 500u) / 1000u);
    out->ratio_pct = total_ms > 0u
                         ? (uint32_t)((acc->sum_eff_off_ms * 100u + total_ms / 2u) / total_ms)
                         : 0u;
    if (out->ratio_pct > 100u) {
        out->ratio_pct = 100u;
    }
    out->removed_segments_count = acc->segments_dropped;
    out->has_slope = (out->effective_screen_off_s >= PWRW_TEST_MIN_SLOPE_EFF_S) &&
                     (acc->fit_seg_count > 0u) && (acc->s_tt > 0.0);
    out->slope_mv_per_min = out->has_slope ? (60.0 * acc->s_tv / acc->s_tt) : 0.0;
    out->vbat_refs_valid = acc->ref_done;
    out->vbat_ref_start_mv = acc->ref_done ? acc->ref_start_mv : 0u;
    out->vbat_ref_end_mv = acc->ref_done ? acc->ref_end_mv : 0u;
    out->delta_mv = out->vbat_refs_valid
                        ? ((int32_t)out->vbat_ref_end_mv - (int32_t)out->vbat_ref_start_mv) : 0;
    out->pct_start = (pct_start >= 0 && pct_start <= 100) ? pct_start : -1;
    out->pct_end = (pct_end >= 0 && pct_end <= 100) ? pct_end : -1;
    out->badge = pwrw_test_badge_for(status, out->has_slope, out->screen_on_s);
    return 0;
}

int pwrw_test_analyze_csv_text(const char *csv, uint32_t requested_duration_s,
                               pwrw_test_status_t status, int32_t pct_start, int32_t pct_end,
                               pwrw_test_report_t *out)
{
    if (csv == NULL) {
        return -1;
    }
    pwrw_test_analyzer_t acc;
    pwrw_test_analyzer_init(&acc);
    char line[256];
    size_t used = 0u;
    bool drop = false;
    for (const char *p = csv;; ++p) {
        const char c = *p;
        if (c == '\n' || c == '\0') {
            if (!drop) {
                line[used] = '\0';
                pwrw_test_row_t row;
                if (pwrw_test_parse_csv_line(line, &row) == 0) {
                    pwrw_test_analyzer_feed_row(&acc, &row);
                }
            }
            used = 0u;
            drop = false;
            if (c == '\0') {
                break;
            }
        } else if (!drop) {
            if (used < sizeof(line) - 1u) {
                line[used++] = c;
            } else {
                drop = true;
            }
        }
    }
    return pwrw_test_analyzer_finish(&acc, requested_duration_s, status, pct_start, pct_end, out);
}

int pwrw_test_build_sidecar_json(const pwrw_test_sidecar_in_t *in, char *out, size_t cap)
{
    if (in == NULL || out == NULL || cap == 0u) {
        return -1;
    }
    out[0] = '\0';
    if (!valid_ascii_token(in->csv_file, "_.", 64u) ||
        (in->fw_version != NULL && !valid_ascii_token(in->fw_version, "._+-", 32u))) {
        return -2;
    }
    char mv_start[16];
    char mv_end[16];
    if (in->vbat_ref_start_mv >= 0) {
        (void)snprintf(mv_start, sizeof(mv_start), "%d", (int)in->vbat_ref_start_mv);
    } else {
        (void)snprintf(mv_start, sizeof(mv_start), "-1");
    }
    if (in->vbat_ref_end_mv >= 0) {
        (void)snprintf(mv_end, sizeof(mv_end), "%d", (int)in->vbat_ref_end_mv);
    } else {
        (void)snprintf(mv_end, sizeof(mv_end), "-1");
    }

    size_t used = 0u;
    bool ovf = false;
    sb_appendf(out, cap, &used, &ovf,
               "{\"schemaVersion\":1,\"csvFile\":\"%s\",\"fwVersion\":\"%s\",\"fwBuild\":%u,"
               "\"bootSeq\":%u,\"status\":\"%s\",\"reason\":\"%s\","
               "\"requestedDurationS\":%u,\"elapsedS\":%u,\"effectiveScreenOffS\":%u,"
               "\"screenOnS\":%u,\"removedSegmentsCount\":%u,"
               "\"pctStart\":%d,\"pctEnd\":%d,\"vbatRefStartMv\":%s,\"vbatRefEndMv\":%s,",
               in->csv_file, in->fw_version != NULL ? in->fw_version : "",
               (unsigned)in->fw_build, (unsigned)in->boot_seq,
               pwrw_test_status_key(in->status), pwrw_test_reason_key(in->reason),
               (unsigned)in->requested_duration_s, (unsigned)in->elapsed_s,
               (unsigned)in->effective_screen_off_s, (unsigned)in->screen_on_s,
               (unsigned)in->removed_segments_count, (int)in->pct_start, (int)in->pct_end,
               mv_start, mv_end);
    if (in->has_slope) {
        const double scaled = in->slope_mv_per_min * 1000.0;
        const int64_t milli = scaled >= 0.0 ? (int64_t)(scaled + 0.5) : (int64_t)(scaled - 0.5);
        sb_appendf(out, cap, &used, &ovf, "\"slopeMvPerMinMilli\":%lld,", (long long)milli);
    } else {
        sb_appendf(out, cap, &used, &ovf, "\"slopeMvPerMinMilli\":null,");
    }
    sb_appendf(out, cap, &used, &ovf, "\"startRtcEpochS\":%lld,\"startRtcValid\":%s}",
               (long long)in->start_rtc_epoch_s, in->start_rtc_valid ? "true" : "false");
    if (ovf) {
        out[0] = '\0';
        return -1;
    }
    return 0;
}

void pwrw_test_report_canonicalize(pwrw_test_report_t *r)
{
    if (r == NULL) {
        return;
    }
    if (!r->has_slope) {
        r->slope_mv_per_min = 0.0;
    } else {
        const double scaled = r->slope_mv_per_min * 1000.0;
        const int64_t milli = scaled >= 0.0 ? (int64_t)(scaled + 0.5) : (int64_t)(scaled - 0.5);
        r->slope_mv_per_min = (double)milli / 1000.0;
    }
    r->ratio_pct = r->elapsed_s > 0u
                       ? (uint32_t)(((uint64_t)r->effective_screen_off_s * 100u + r->elapsed_s / 2u) /
                                    r->elapsed_s)
                       : 0u;
    if (r->ratio_pct > 100u) {
        r->ratio_pct = 100u;
    }
    r->pct_start = (r->pct_start >= 0 && r->pct_start <= 100) ? r->pct_start : -1;
    r->pct_end = (r->pct_end >= 0 && r->pct_end <= 100) ? r->pct_end : -1;
    r->delta_mv = r->vbat_refs_valid
                      ? ((int32_t)r->vbat_ref_end_mv - (int32_t)r->vbat_ref_start_mv)
                      : 0;
}

void pwrw_test_sidecar_to_report(const pwrw_test_sidecar_data_t *in, pwrw_test_report_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (in == NULL) {
        return;
    }
    out->requested_duration_s = in->requested_duration_s;
    out->elapsed_s = in->elapsed_s;
    out->effective_screen_off_s = in->effective_screen_off_s;
    out->screen_on_s = in->screen_on_s;
    out->removed_segments_count = in->removed_segments_count;
    out->pct_start = in->pct_start;
    out->pct_end = in->pct_end;
    out->has_slope = in->has_slope;
    out->slope_mv_per_min = in->slope_mv_per_min;
    out->vbat_refs_valid = (in->vbat_ref_start_mv >= 2000 && in->vbat_ref_end_mv >= 2000);
    out->vbat_ref_start_mv = out->vbat_refs_valid ? (uint16_t)in->vbat_ref_start_mv : 0u;
    out->vbat_ref_end_mv = out->vbat_refs_valid ? (uint16_t)in->vbat_ref_end_mv : 0u;
    pwrw_test_report_canonicalize(out);
    out->badge = pwrw_test_badge_for(in->status, out->has_slope, out->screen_on_s);
}

int pwrw_test_parse_pl_w2t_filename(const char *filename, uint32_t *seq_out, bool *is_json_out)
{
    if (filename == NULL) {
        return -1;
    }
    const size_t len = strlen(filename);
    bool is_json;
    if (len == 15u) {
        if (memcmp(filename + 11, ".CSV", 4) != 0) {
            return -1;
        }
        is_json = false;
    } else if (len == 16u) {
        if (memcmp(filename + 11, ".json", 5) != 0) {
            return -1;
        }
        is_json = true;
    } else {
        return -1;
    }
    if (memcmp(filename, "PL_W2T_", 7) != 0) {
        return -1;
    }
    uint32_t seq = 0u;
    for (size_t i = 7u; i < 11u; ++i) {
        const char c = filename[i];
        if (c < '0' || c > '9') {
            return -1;
        }
        seq = seq * 10u + (uint32_t)(c - '0');
    }
    if (seq_out != NULL) {
        *seq_out = seq;
    }
    if (is_json_out != NULL) {
        *is_json_out = is_json;
    }
    return 0;
}

static const char *sidecar_skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        ++p;
    }
    return p;
}

static bool sidecar_valid_delim(const char *p)
{
    p = sidecar_skip_ws(p);
    return *p == ',' || *p == '}';
}

static bool sidecar_find_key(const char *json, const char *key, const char **val_out)
{
    char pat[48];
    (void)snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *pos = strstr(json, pat);
    if (pos == NULL) {
        return false;
    }
    if (strstr(pos + strlen(pat), pat) != NULL) {
        return false; // 重复键拒绝
    }
    *val_out = sidecar_skip_ws(pos + strlen(pat));
    return true;
}

static bool sidecar_parse_int(const char *v, int64_t min_v, int64_t max_v, int64_t *out)
{
    if (v == NULL) {
        return false;
    }
    const char *p = v;
    bool neg = false;
    if (*p == '-') {
        neg = true;
        ++p;
    }
    if (*p < '0' || *p > '9') {
        return false;
    }
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') {
        return false; // 前导零非规范 JSON 整数
    }
    uint64_t uacc = 0u;
    while (*p >= '0' && *p <= '9') {
        if (uacc > 100000000000ULL) {
            return false;
        }
        uacc = uacc * 10u + (uint64_t)(*p - '0');
        ++p;
    }
    if (!sidecar_valid_delim(p)) {
        return false;
    }
    const int64_t val = neg ? -(int64_t)uacc : (int64_t)uacc;
    if (val < min_v || val > max_v) {
        return false;
    }
    *out = val;
    return true;
}

static bool sidecar_parse_str(const char *v, char *buf, size_t cap)
{
    if (v == NULL || buf == NULL || cap == 0u || *v != 0x22) {
        return false;
    }
    const char *p = v + 1;
    size_t n = 0u;
    while (*p != '\0' && *p != 0x22) {
        const unsigned char c = (unsigned char)*p;
        if (c < 0x20u || c == '\\' || c >= 0x7Fu) {
            return false; // 拒绝转义/控制字符/非 ASCII（生成端本就只输出白名单 ASCII）
        }
        if (n + 1u >= cap) {
            return false;
        }
        buf[n++] = (char)c;
        ++p;
    }
    if (*p != 0x22 || !sidecar_valid_delim(p + 1)) {
        return false;
    }
    buf[n] = '\0';
    return true;
}

static bool sidecar_parse_bool(const char *v, bool *out)
{
    if (v == NULL) {
        return false;
    }
    if (strncmp(v, "true", 4) == 0 && sidecar_valid_delim(v + 4)) {
        *out = true;
        return true;
    }
    if (strncmp(v, "false", 5) == 0 && sidecar_valid_delim(v + 5)) {
        *out = false;
        return true;
    }
    return false;
}

static bool sidecar_parse_mv(int64_t mv, bool *ok)
{
    *ok = (mv == -1 || (mv >= 2000 && mv <= 5000));
    return *ok;
}

static bool sidecar_structure_strict(const char *json)
{
    if (json == NULL) {
        return false;
    }
    const char *begin = sidecar_skip_ws(json);
    if (*begin != '{') {
        return false;
    }
    const char *end = json + strlen(json);
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        --end;
    }
    if (end <= begin + 1 || end[-1] != '}') {
        return false;
    }

    // 扁平单对象严格扫描：仅 begin 处一个 {、end-1 处一个 }，字符串外无其他花/方括号；
    // 全串禁反斜杠（本格式无转义字符串）、无控制字符；顶层冒号总数恰为 19、逗号总数恰为 18。
    bool in_str = false;
    size_t colons = 0u, commas = 0u;
    for (const char *p = begin; p < end; ++p) {
        const unsigned char ch = (unsigned char)*p;
        if (ch < 0x20u || ch == '\\') {
            return false;
        }
        if (in_str) {
            if (ch == 0x22u) {
                in_str = false;
            }
        } else {
            if (ch == 0x22u) {
                in_str = true;
            } else if (ch == '{') {
                if (p != begin) {
                    return false;
                }
            } else if (ch == '}') {
                if (p != end - 1) {
                    return false;
                }
            } else if (ch == '[' || ch == ']') {
                return false;
            } else if (ch == ':') {
                ++colons;
            } else if (ch == ',') {
                ++commas;
            }
        }
    }
    return !in_str && colons == 19u && commas == 18u;
}

int pwrw_test_parse_sidecar_json(const char *json, pwrw_test_sidecar_data_t *out)
{
    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
#define PWRW_SC_FAIL(code) do { memset(out, 0, sizeof(*out)); return (code); } while (0)

    if (!sidecar_structure_strict(json)) {
        PWRW_SC_FAIL(-1);
    }

    const char *v = NULL;
    int64_t iv = 0;

    if (!sidecar_find_key(json, "schemaVersion", &v) ||
        !sidecar_parse_int(v, 1, 1, &iv)) {
        PWRW_SC_FAIL(-2);
    }

    if (!sidecar_find_key(json, "csvFile", &v) ||
        !sidecar_parse_str(v, out->csv_file, sizeof(out->csv_file))) {
        PWRW_SC_FAIL(-3);
    }
    uint32_t csv_seq = 0u;
    bool is_json = true;
    if (pwrw_test_parse_pl_w2t_filename(out->csv_file, &csv_seq, &is_json) != 0 || is_json) {
        PWRW_SC_FAIL(-3);
    }

    if (!sidecar_find_key(json, "fwVersion", &v) ||
        !sidecar_parse_str(v, out->fw_version, sizeof(out->fw_version))) {
        PWRW_SC_FAIL(-4);
    }
    for (const char *p = out->fw_version; *p != '\0'; ++p) {
        const char ch = *p;
        const bool okc = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                         (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '+' || ch == '-';
        if (!okc) {
            PWRW_SC_FAIL(-4);
        }
    }

    if (!sidecar_find_key(json, "fwBuild", &v) ||
        !sidecar_parse_int(v, 0, 100000000, &iv)) {
        PWRW_SC_FAIL(-5);
    }
    out->fw_build = (uint32_t)iv;
    if (!sidecar_find_key(json, "bootSeq", &v) ||
        !sidecar_parse_int(v, 0, 1000000000, &iv)) {
        PWRW_SC_FAIL(-5);
    }
    out->boot_seq = (uint32_t)iv;

    char st[12];
    if (!sidecar_find_key(json, "status", &v) || !sidecar_parse_str(v, st, sizeof(st))) {
        PWRW_SC_FAIL(-6);
    }
    if (strcmp(st, "done") == 0) {
        out->status = PWRW_TEST_STATUS_DONE;
    } else if (strcmp(st, "early") == 0) {
        out->status = PWRW_TEST_STATUS_EARLY;
    } else if (strcmp(st, "aborted") == 0) {
        out->status = PWRW_TEST_STATUS_ABORTED;
    } else {
        PWRW_SC_FAIL(-6);
    }

    char rk[20];
    if (!sidecar_find_key(json, "reason", &v) || !sidecar_parse_str(v, rk, sizeof(rk))) {
        PWRW_SC_FAIL(-7);
    }
    bool r_found = false;
    for (int r = 0; r <= (int)PWRW_TEST_REASON_SD_IO; ++r) {
        if (strcmp(rk, pwrw_test_reason_key((pwrw_test_reason_t)r)) == 0) {
            out->reason = (pwrw_test_reason_t)r;
            r_found = true;
            break;
        }
    }
    if (!r_found) {
        PWRW_SC_FAIL(-7);
    }

    int64_t vals[5] = { 0 };
    static const char *const ukeys[5] = {
        "requestedDurationS", "elapsedS", "effectiveScreenOffS", "screenOnS", "removedSegmentsCount",
    };
    static const int64_t umin[5] = { 10, 0, 0, 0, 0 };
    static const int64_t umax[5] = { 3600, 86400, 86400, 86400, 1000000 };
    for (size_t i = 0; i < 5u; ++i) {
        if (!sidecar_find_key(json, ukeys[i], &v) ||
            !sidecar_parse_int(v, umin[i], umax[i], &vals[i])) {
            PWRW_SC_FAIL(-8);
        }
    }
    out->requested_duration_s = (uint32_t)vals[0];
    out->elapsed_s = (uint32_t)vals[1];
    out->effective_screen_off_s = (uint32_t)vals[2];
    out->screen_on_s = (uint32_t)vals[3];
    out->removed_segments_count = (uint32_t)vals[4];
    if ((uint64_t)out->effective_screen_off_s > (uint64_t)out->elapsed_s + 4u ||
        (uint64_t)out->screen_on_s > (uint64_t)out->elapsed_s + 4u ||
        (uint64_t)out->effective_screen_off_s + (uint64_t)out->screen_on_s >
            (uint64_t)out->elapsed_s + 8u) {
        PWRW_SC_FAIL(-8);
    }

    if (!sidecar_find_key(json, "pctStart", &v) || !sidecar_parse_int(v, -1, 100, &iv)) {
        PWRW_SC_FAIL(-9);
    }
    out->pct_start = (int32_t)iv;
    if (!sidecar_find_key(json, "pctEnd", &v) || !sidecar_parse_int(v, -1, 100, &iv)) {
        PWRW_SC_FAIL(-9);
    }
    out->pct_end = (int32_t)iv;

    int64_t mv_a = -1, mv_b = -1;
    bool ok_a = false, ok_b = false;
    if (!sidecar_find_key(json, "vbatRefStartMv", &v) ||
        !sidecar_parse_int(v, -1, 5000, &mv_a) || !sidecar_parse_mv(mv_a, &ok_a)) {
        PWRW_SC_FAIL(-10);
    }
    if (!sidecar_find_key(json, "vbatRefEndMv", &v) ||
        !sidecar_parse_int(v, -1, 5000, &mv_b) || !sidecar_parse_mv(mv_b, &ok_b)) {
        PWRW_SC_FAIL(-10);
    }
    if ((mv_a >= 2000) != (mv_b >= 2000)) {
        PWRW_SC_FAIL(-10);
    }
    out->vbat_ref_start_mv = (int32_t)mv_a;
    out->vbat_ref_end_mv = (int32_t)mv_b;

    if (!sidecar_find_key(json, "slopeMvPerMinMilli", &v)) {
        PWRW_SC_FAIL(-11);
    }
    if (strncmp(v, "null", 4) == 0 && sidecar_valid_delim(v + 4)) {
        out->has_slope = false;
        out->slope_mv_per_min = 0.0;
    } else {
        if (!sidecar_parse_int(v, -1000000, 1000000, &iv)) {
            PWRW_SC_FAIL(-11);
        }
        out->has_slope = true;
        out->slope_mv_per_min = (double)iv / 1000.0;
    }
    if (out->has_slope && !(mv_a >= 2000)) {
        PWRW_SC_FAIL(-11);
    }

    if (!sidecar_find_key(json, "startRtcEpochS", &v) ||
        !sidecar_parse_int(v, -100000000000LL, 100000000000LL, &iv)) {
        PWRW_SC_FAIL(-12);
    }
    out->start_rtc_epoch_s = iv;
    if (!sidecar_find_key(json, "startRtcValid", &v) ||
        !sidecar_parse_bool(v, &out->start_rtc_valid)) {
        PWRW_SC_FAIL(-12);
    }
#undef PWRW_SC_FAIL
    return 0;
}

size_t pwrw_test_format_slope_text(const pwrw_test_report_t *r, char *buf, size_t cap)
{
    if (r == NULL || buf == NULL || cap == 0u) {
        return 0u;
    }
    char tmp[32];
    if (!r->has_slope) {
        (void)snprintf(tmp, sizeof(tmp), "--");
    } else {
        double s = r->slope_mv_per_min;
        if (s > 999.0) {
            s = 999.0;
        } else if (s < -999.0) {
            s = -999.0;
        } else if (s > -0.005 && s < 0.0) {
            s = 0.0; // 消除 "-0.00" 显示
        }
        (void)snprintf(tmp, sizeof(tmp), "%s%.2f mV/min", s > 0.0 ? "+" : "", s);
    }
    size_t n = strlen(tmp);
    if (n >= cap) {
        n = cap - 1u;
    }
    if (n > 0u) {
        memcpy(buf, tmp, n);
    }
    buf[n] = '\0';
    return n;
}
