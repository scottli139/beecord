#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../main/sys/pwrw_test.h"
#include "test.h"

static pwrw_test_gate_in_t ok_gate(void)
{
    pwrw_test_gate_in_t g;
    memset(&g, 0, sizeof(g));
    g.vbus_sample_ok = true;
    g.vbus_present = false;
    g.sd_mounted = true;
    g.sd_free_bytes = 16u * 1024u * 1024u;
    g.pct_known = true;
    g.pct = 93;
    return g;
}

static void test_gate_priority_and_thresholds(void)
{
    pwrw_test_gate_in_t g = ok_gate();
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_OK);

    // G1：插着 USB（即使满充 charging=false 在模型上层已映射，这里 vbus_present=true 即拒）。
    g.vbus_present = true;
    g.rec_busy = true; // G1 优先于 G2。
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_VBUS);
    g.vbus_present = false;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_REC);
    g.rec_busy = false;
    // VBUS 采样不可信也保守拒启。
    g.vbus_sample_ok = false;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_VBUS);
    g.vbus_sample_ok = true;

    g.fw_busy = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_FW);
    g.fw_busy = false;
    g.export_busy = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_EXPORT);
    g.export_busy = false;
    g.slog_running = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_SLOG);
    g.slog_running = false;
    g.format_busy = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_FORMAT);
    g.format_busy = false;
    g.metronome_running = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_METRONOME);
    g.metronome_running = false;

    g.sd_free_bytes = PWRW_TEST_MIN_FREE_BYTES - 1u;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_SD);
    g.sd_free_bytes = PWRW_TEST_MIN_FREE_BYTES;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_OK);
    g.sd_mounted = false;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_SD);
    g.sd_mounted = true;

    g.pct_known = false;
    g.pct = 50;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_PCT_UNKNOWN);
    g.pct_known = true;
    g.pct = 19;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_LOW_PCT);
    g.pct = 20;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_OK);
    g.power_low_confirmed = true;
    CHECK_EQ_INT(pwrw_test_gate_check(&g), PWRW_TEST_BLOCK_LOW_PCT);

    CHECK(!pwrw_test_duration_min_valid(1));
    CHECK(!pwrw_test_duration_min_valid(7));
    CHECK(pwrw_test_duration_min_valid(5));
    CHECK(pwrw_test_duration_min_valid(10));
    CHECK(pwrw_test_duration_min_valid(20));
    CHECK_EQ_INT(pwrw_test_duration_to_sec(5), 300);
    CHECK_EQ_INT(pwrw_test_duration_to_sec(10), 600);
    CHECK_EQ_INT(pwrw_test_duration_to_sec(20), 1200);
    CHECK_EQ_INT(pwrw_test_duration_to_sec(15), 0);
}

static void test_abort_and_med_prompt_edges(void)
{
    pwrw_test_monitor_in_t m;
    memset(&m, 0, sizeof(m));
    m.pct_known = true;
    m.pct = 90;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_RUN);

    // MED 最高优先。
    m.med_prompted = true;
    m.rec_busy = true;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_MED);
    m.med_prompted = false;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_REC);
    m.rec_busy = false;

    // USB 单次毛刺不终止，连续 2 次才终止。
    m.vbus_good_streak = 1;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_RUN);
    m.vbus_good_streak = 2;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_USB);
    m.vbus_good_streak = 0;

    // 低电边界：<15 严格小于触发，15 不触发；充电中不判低电。
    m.pct = 15;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_RUN);
    m.pct = 14;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_LOW);
    m.charging = true;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_RUN);
    m.charging = false;
    m.power_low_confirmed = true;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_LOW);
    m.power_low_confirmed = false;
    m.vlow_confirmed = true;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_LOW);
    m.vlow_confirmed = false;
    m.pct = 90;

    m.fw_busy = true;
    m.metronome_running = true;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_FW);
    m.fw_busy = false;
    CHECK_EQ_INT(pwrw_test_abort_check(&m), PWRW_TEST_ABORT_METRO);

    const uint8_t prev1[] = {0u, 2u};
    const uint8_t same[] = {0u, 2u};
    const uint8_t fired[] = {0u, 3u};
    CHECK(!pwrw_test_med_prompt_detected(prev1, 2, same, 2));
    CHECK(pwrw_test_med_prompt_detected(prev1, 2, fired, 2));
    CHECK(pwrw_test_med_prompt_detected(prev1, 2, prev1, 3));
    CHECK(!pwrw_test_med_prompt_detected(NULL, 0, same, 2));
    CHECK_EQ_INT(strcmp(pwrw_test_reason_key(PWRW_TEST_REASON_SD_IO), "sd_io"), 0);
    CHECK_EQ_INT(strcmp(pwrw_test_status_key(PWRW_TEST_STATUS_ABORTED), "aborted"), 0);
}

static void test_csv_parser_hex_and_bad_lines(void)
{
    pwrw_test_row_t r;
    // st1=0x38（VBUS_GOOD 位 0x20 置位，未充电），st2=0x14，reg34=0x0F。
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1000,1010,38,14,4146,4970,4380,0F,1,0\r\n", &r), 0);
    CHECK_EQ_INT(r.t_ms, 1000);
    CHECK_EQ_INT(r.st1, 0x38);
    CHECK_EQ_INT(r.st2, 0x14);
    CHECK_EQ_INT(r.vbat_mv, 4146);
    CHECK_EQ_INT(r.vbus_mv, 4970);
    CHECK_EQ_INT(r.reg34, 0x0F);
    CHECK_EQ_INT(r.scr_off, 1);
    CHECK_EQ_INT(r.err, 0);
    CHECK_EQ_INT(r.st1 & PWRW_TEST_VBUS_FLAG, 0x20);

    // 表头、空行、注释返回 1。
    CHECK_EQ_INT(pwrw_test_parse_csv_line("t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n", &r), 1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("\r\n", &r), 1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("# comment", &r), 1);

    // 少列、多列、hex 超字节、十进制超 UINT32、非数字、截断行返回 -1。
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1000,1010,38,14,4146,4970,4380,0F,1", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1,2,03,04,4000,5000,4000,0F,1,0,99\n", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1,2,1FF,04,4000,5000,4000,0F,1,0\n", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1,2,03,04,400000000000,5000,4000,0F,1,0\n", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("abc,2,03,04,4000,5000,4000,0F,1,0\n", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line("1000,1010,38,14,41", &r), -1);
    CHECK_EQ_INT(pwrw_test_parse_csv_line(NULL, &r), -1);
}

static void append_csv_row(char *buf, size_t cap, size_t *used, uint32_t t_ms, uint32_t st1,
                           uint32_t vbat_mv, uint32_t scr_off, uint32_t err)
{
    int n = snprintf(buf + *used, cap - *used, "%u,1010,%02X,14,%u,0,4000,0F,%u,%u\n",
                     (unsigned)t_ms, (unsigned)st1, (unsigned)vbat_mv, (unsigned)scr_off, (unsigned)err);
    if (n > 0 && (size_t)n < cap - *used) {
        *used += (size_t)n;
    }
}

static void write_csv_file(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

static void test_fixed_effect_ols_truth_and_crosscheck(void)
{
    // 1) 无舍入整数斜率真值恢复：点间隔 2 秒整（<=FIT_MAX_GAP_MS），斜率 -30 mV/min = 每点精确 -1mV。
    static char csv_exact[128 * 1024];
    size_t used = 0u;
    used += (size_t)snprintf(csv_exact, sizeof(csv_exact),
                             "t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n");
    for (uint32_t i = 0u; i < 300u; ++i) {
        // 全程同一条直线 v = 4330 - i（每 2 秒 -1mV，即 -30 mV/min 整），首 60s（i<30）按弛豫剔除。
        const uint32_t mv = (uint32_t)(4330u - i);
        append_csv_row(csv_exact, sizeof(csv_exact), &used, i * 2000u, 0x18u, mv, 1u, 0u);
    }
    pwrw_test_report_t rep_exact;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv_exact, 600u, PWRW_TEST_STATUS_DONE, 93, 90, &rep_exact), 0);
    CHECK_EQ_INT(rep_exact.elapsed_s, 600);
    CHECK_EQ_INT(rep_exact.effective_screen_off_s, 600);
    CHECK_EQ_INT(rep_exact.screen_on_s, 0);
    CHECK_EQ_INT(rep_exact.ratio_pct, 100);
    CHECK(rep_exact.has_slope);
    CHECK(fabs(rep_exact.slope_mv_per_min - (-30.0)) < 1e-9);
    CHECK_EQ_INT(rep_exact.badge, PWRW_TEST_BADGE_COMPLETE);

    // 2) 含 1mV 量化舍入的真实斜率序列 + 120s 亮屏段与 -35mV 阶跃：与 Python 独立分组 OLS 同输入对拍。
    static char csv2[128 * 1024];
    size_t u2 = 0u;
    u2 += (size_t)snprintf(csv2, sizeof(csv2),
                           "t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n");
    const double target_slope = -1.25;
    for (uint32_t i = 0u; i < 600u; ++i) {
        uint32_t scr = (i >= 200u && i < 320u) ? 0u : 1u;
        double base = 4090.0 + (i >= 320u ? -35.0 : 0.0);
        uint32_t mv = (uint32_t)lround(base + target_slope * ((double)i / 60.0));
        append_csv_row(csv2, sizeof(csv2), &u2, i * 1000u, 0x18u, mv, scr, 0u);
    }
    pwrw_test_report_t rep2;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv2, 600u, PWRW_TEST_STATUS_DONE, 93, 93, &rep2), 0);
    CHECK_EQ_INT(rep2.elapsed_s, 600);
    CHECK_EQ_INT(rep2.effective_screen_off_s, 480);
    CHECK_EQ_INT(rep2.screen_on_s, 120);
    CHECK_EQ_INT(rep2.ratio_pct, 80);
    CHECK(rep2.has_slope);
    CHECK(rep2.badge == PWRW_TEST_BADGE_REF_VALID);
    write_csv_file("build/pwrw_ols_case_1.csv", csv2, u2);

    // 混入 VBUS_GOOD 行（st1=0x38）与 err!=0 行，另外插入两个仅 8 点的超短有效熄屏段验证被丢弃计数。
    static char csv3[64 * 1024];
    size_t u3 = 0u;
    for (uint32_t i = 0u; i < 320u; ++i) {
        uint32_t st1 = 0x18u;
        uint32_t scr = 1u;
        uint32_t err = 0u;
        if (i == 150u) st1 = 0x38u;              // VBUS 行打断前段
        if (i == 151u) err = 1u;
        // 前后各用亮屏行（i=188 与 i=199）夹出一个独立的 10 点短子段（i=189..197，跨度 8s <25s），必被丢弃。
        if (i >= 189u && i <= 197u) {
            append_csv_row(csv3, sizeof(csv3), &u3, i * 1000u, st1, 4000u, 1u, 0u);
            continue;
        }
        if (i == 188u || i == 199u) scr = 0u;    // 亮屏隔离短子段
        double v = 4050.0 - 1.5 * ((double)i / 60.0);
        append_csv_row(csv3, sizeof(csv3), &u3, i * 1000u, st1, (uint32_t)lround(v), scr, err);
    }
    pwrw_test_report_t rep3;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv3, 320u, PWRW_TEST_STATUS_ABORTED, -1, -1, &rep3), 0);
    CHECK(rep3.has_slope);
    CHECK_EQ_INT(rep3.badge, PWRW_TEST_BADGE_REF_EARLY);
    CHECK(rep3.removed_segments_count >= 1u);
    CHECK_EQ_INT(rep3.pct_start, -1);
    write_csv_file("build/pwrw_ols_case_2.csv", csv3, u3);

    // 导出 C 结果摘要供 verify_pwrw_samples.py 独立对拍。
    FILE *fout = fopen("build/pwrw_ols_c_results.txt", "wb");
    CHECK(fout != NULL);
    if (fout != NULL) {
        fprintf(fout, "1,%.17g,%u,%u\n", rep2.slope_mv_per_min,
                (unsigned)rep2.effective_screen_off_s, (unsigned)rep2.ratio_pct);
        fprintf(fout, "2,%.17g,%u,%u\n", rep3.slope_mv_per_min,
                (unsigned)rep3.effective_screen_off_s, (unsigned)rep3.ratio_pct);
        fclose(fout);
    }
}

static void test_sample_insufficient_and_bad_csv_rows(void)
{
    // 2 分钟（120s）全程熄屏：有效熄屏 <180s 无斜率。
    static char csv[32 * 1024];
    size_t used = 0u;
    for (uint32_t i = 0u; i < 120u; ++i) {
        append_csv_row(csv, sizeof(csv), &used, i * 1000u, 0x18u, 4060u - i / 60u, 1u, 0u);
    }
    pwrw_test_report_t rep;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv, 120u, PWRW_TEST_STATUS_DONE, 90, 90, &rep), 0);
    CHECK(!rep.has_slope);
    CHECK_EQ_INT(rep.badge, PWRW_TEST_BADGE_INSUFFICIENT);

    // 长断链导致子段过短（每段 40 点但间隔跨度 <25s 不行；构造每段 20 点即断）→ 无子段达标，样本不足。
    size_t u4 = 0u;
    for (uint32_t seg = 0u; seg < 6u; ++seg) {
        for (uint32_t k = 0u; k < 20u; ++k) {
            uint32_t t = seg * 60000u + k * 1000u; // 每段 20 点跨度 19s，段间跳 41s
            append_csv_row(csv, sizeof(csv), &u4, t, 0x18u, 4080u - k, 1u, 0u);
        }
    }
    pwrw_test_report_t rep4;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv, 600u, PWRW_TEST_STATUS_ABORTED, -1, -1, &rep4), 0);
    CHECK(!rep4.has_slope);
    CHECK_EQ_INT(rep4.badge, PWRW_TEST_BADGE_INSUFFICIENT);
    CHECK(rep4.removed_segments_count >= 5u);

    // 大量超长垃圾行混在有效数据之间不应溢出或崩溃（ASan/UBSan 覆盖）。
    char junk[1024];
    memset(junk, 'A', sizeof(junk) - 2);
    junk[sizeof(junk) - 2] = '\n';
    junk[sizeof(junk) - 1] = '\0';
    static char csv5[16 * 1024];
    size_t u5 = 0u;
    for (int r = 0; r < 10; ++r) {
        memcpy(csv5 + u5, junk, sizeof(junk) - 1u);
        u5 += sizeof(junk) - 1u;
    }
    csv5[u5] = '\0';
    pwrw_test_report_t rep5;
    CHECK_EQ_INT(pwrw_test_analyze_csv_text(csv5, 100u, PWRW_TEST_STATUS_DONE, -1, -1, &rep5), 0);
    CHECK(!rep5.has_slope);

    // 徽章映射函数四分支。
    CHECK_EQ_INT(pwrw_test_badge_for(PWRW_TEST_STATUS_DONE, true, 0), PWRW_TEST_BADGE_COMPLETE);
    CHECK_EQ_INT(pwrw_test_badge_for(PWRW_TEST_STATUS_DONE, true, 10), PWRW_TEST_BADGE_REF_VALID);
    CHECK_EQ_INT(pwrw_test_badge_for(PWRW_TEST_STATUS_ABORTED, true, 0), PWRW_TEST_BADGE_REF_EARLY);
    CHECK_EQ_INT(pwrw_test_badge_for(PWRW_TEST_STATUS_DONE, false, 0), PWRW_TEST_BADGE_INSUFFICIENT);
}

static void test_names_and_sidecar_json_safety(void)
{
    char name[24];
    char csvf[32];
    char jsonf[32];
    CHECK_EQ_INT(pwrw_test_make_name(12, name, sizeof(name)), 0);
    CHECK(strcmp(name, "W2T_0012") == 0);
    CHECK_EQ_INT(pwrw_test_make_csv_filename(12, csvf, sizeof(csvf)), 0);
    CHECK(strcmp(csvf, "PL_W2T_0012.CSV") == 0);
    CHECK_EQ_INT(pwrw_test_make_json_filename(12, jsonf, sizeof(jsonf)), 0);
    CHECK(strcmp(jsonf, "PL_W2T_0012.json") == 0);
    CHECK_EQ_INT(pwrw_test_make_name(10000, name, sizeof(name)), -1);
    CHECK_EQ_INT(pwrw_test_make_csv_filename(1, name, 10), -1);

    pwrw_test_sidecar_in_t in;
    memset(&in, 0, sizeof(in));
    in.csv_file = csvf;
    in.fw_version = "0.6.1";
    in.fw_build = 644;
    in.boot_seq = 391;
    in.status = PWRW_TEST_STATUS_ABORTED;
    in.reason = PWRW_TEST_REASON_MED;
    in.requested_duration_s = 600u;
    in.elapsed_s = 380u;
    in.effective_screen_off_s = 372u;
    in.screen_on_s = 8u;
    in.removed_segments_count = 1u;
    in.pct_start = 93;
    in.pct_end = 93;
    in.vbat_ref_start_mv = 4070;
    in.vbat_ref_end_mv = 4065;
    in.has_slope = true;
    in.slope_mv_per_min = -0.81;
    in.start_rtc_epoch_s = 1798180000;
    in.start_rtc_valid = true;

    char json[1024];
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"status\":\"aborted\",\"reason\":\"med\"") != NULL);
    CHECK(strstr(json, "\"slopeMvPerMinMilli\":-810,") != NULL);
    CHECK(strstr(json, "\"startRtcValid\":true}") != NULL);

    // 无斜率输出 null。
    in.has_slope = false;
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), 0);
    CHECK(strstr(json, "\"slopeMvPerMinMilli\":null,") != NULL);

    // 路径注入文件名拒绝（-2）且不写内容。
    in.csv_file = "../evil.csv";
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), -2);
    // 小缓冲安全失败 -1。
    in.csv_file = csvf;
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, 32), -1);
    CHECK(json[0] == '\0');

    // 生成可落盘供 Python json.loads + 独立斜率复核的样本文件（写 build 目录）。
    FILE *f = fopen("build/pwrw_test_sample_sidecar.json", "wb");
    if (f != NULL) {
        in.has_slope = true;
        in.slope_mv_per_min = -1.25;
        in.reason = PWRW_TEST_REASON_DURATION;
        in.status = PWRW_TEST_STATUS_DONE;
        CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), 0);
        fwrite(json, 1, strlen(json), f);
        fclose(f);
    } else {
        CHECK(false && "fopen sample sidecar failed");
    }
}


static void check_report_fields_equal(const pwrw_test_report_t *a, const pwrw_test_report_t *b)
{
    CHECK_EQ_INT((int)a->requested_duration_s, (int)b->requested_duration_s);
    CHECK_EQ_INT((int)a->elapsed_s, (int)b->elapsed_s);
    CHECK_EQ_INT((int)a->effective_screen_off_s, (int)b->effective_screen_off_s);
    CHECK_EQ_INT((int)a->screen_on_s, (int)b->screen_on_s);
    CHECK_EQ_INT((int)a->ratio_pct, (int)b->ratio_pct);
    CHECK_EQ_INT((int)a->removed_segments_count, (int)b->removed_segments_count);
    CHECK(a->has_slope == b->has_slope);
    CHECK(a->slope_mv_per_min == b->slope_mv_per_min);
    CHECK(a->vbat_refs_valid == b->vbat_refs_valid);
    CHECK_EQ_INT((int)a->vbat_ref_start_mv, (int)b->vbat_ref_start_mv);
    CHECK_EQ_INT((int)a->vbat_ref_end_mv, (int)b->vbat_ref_end_mv);
    CHECK_EQ_INT(a->delta_mv, b->delta_mv);
    CHECK_EQ_INT(a->pct_start, b->pct_start);
    CHECK_EQ_INT(a->pct_end, b->pct_end);
    CHECK_EQ_INT((int)a->badge, (int)b->badge);
}

static void test_sidecar_roundtrip_and_canonical(void)
{
    // 1) 遍历全部 status 与 reason 组合（done/early/aborted × 9 reason 全枚举），含/不含斜率往返。
    for (int st = 0; st <= (int)PWRW_TEST_STATUS_ABORTED; ++st) {
        for (int rs = 0; rs <= (int)PWRW_TEST_REASON_SD_IO; ++rs) {
            for (int has_slope = 0; has_slope <= 1; ++has_slope) {
                pwrw_test_sidecar_in_t in;
                memset(&in, 0, sizeof(in));
                in.csv_file = "PL_W2T_0042.CSV";
                in.fw_version = "0.7.0-rc.1+2";
                in.fw_build = 645u;
                in.boot_seq = 321u;
                in.status = (pwrw_test_status_t)st;
                in.reason = (pwrw_test_reason_t)rs;
                in.requested_duration_s = 1200u;
                in.elapsed_s = 980u;
                in.effective_screen_off_s = 720u;
                in.screen_on_s = 210u;
                in.removed_segments_count = 3u;
                in.pct_start = 88;
                in.pct_end = 79;
                in.vbat_ref_start_mv = has_slope ? 4080 : -1;
                in.vbat_ref_end_mv = has_slope ? 4012 : -1;
                in.has_slope = has_slope != 0;
                in.slope_mv_per_min = has_slope ? (-1.23456 + 0.001 * (double)(rs * 3)) : 0.0;
                in.start_rtc_epoch_s = -1798190400LL;
                in.start_rtc_valid = false;

                char json[1024];
                CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), 0);
                pwrw_test_sidecar_data_t sd;
                CHECK_EQ_INT(pwrw_test_parse_sidecar_json(json, &sd), 0);
                CHECK(strcmp(sd.csv_file, in.csv_file) == 0);
                CHECK(strcmp(sd.fw_version, in.fw_version) == 0);
                CHECK_EQ_INT((int)sd.status, st);
                CHECK_EQ_INT((int)sd.reason, rs);
                CHECK_EQ_INT((int)sd.elapsed_s, 980);
                CHECK_EQ_INT((int)sd.effective_screen_off_s, 720);
                CHECK(sd.start_rtc_epoch_s == -1798190400LL);
                CHECK(!sd.start_rtc_valid);

                // 生成端先 canonicalize（与 worker 落盘前一致）再生成，验证逐字段往返恒等。
                pwrw_test_report_t ref_r;
                memset(&ref_r, 0, sizeof(ref_r));
                ref_r.requested_duration_s = in.requested_duration_s;
                ref_r.elapsed_s = in.elapsed_s;
                ref_r.effective_screen_off_s = in.effective_screen_off_s;
                ref_r.screen_on_s = in.screen_on_s;
                ref_r.removed_segments_count = in.removed_segments_count;
                ref_r.pct_start = in.pct_start;
                ref_r.pct_end = in.pct_end;
                ref_r.has_slope = in.has_slope;
                ref_r.slope_mv_per_min = in.slope_mv_per_min;
                ref_r.vbat_refs_valid = has_slope != 0;
                ref_r.vbat_ref_start_mv = has_slope ? (uint16_t)in.vbat_ref_start_mv : 0u;
                ref_r.vbat_ref_end_mv = has_slope ? (uint16_t)in.vbat_ref_end_mv : 0u;
                pwrw_test_report_canonicalize(&ref_r);
                ref_r.badge = pwrw_test_badge_for(in.status, ref_r.has_slope, ref_r.screen_on_s);

                // 用 canonical 后的 slope 重新生成一次 sidecar 应得到逐字节相同 JSON（幂等）。
                pwrw_test_sidecar_in_t in2 = in;
                in2.slope_mv_per_min = ref_r.slope_mv_per_min;
                char json2[1024];
                CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in2, json2, sizeof(json2)), 0);
                CHECK(strcmp(json, json2) == 0);

                pwrw_test_report_t back_r;
                pwrw_test_sidecar_to_report(&sd, &back_r);
                check_report_fields_equal(&ref_r, &back_r);
            }
        }
    }

    // 2) null 斜率与无效参考电压、-1 电量往返。
    pwrw_test_sidecar_in_t in;
    memset(&in, 0, sizeof(in));
    in.csv_file = "PL_W2T_0000.CSV";
    in.fw_version = "0.6.1";
    in.status = PWRW_TEST_STATUS_ABORTED;
    in.reason = PWRW_TEST_REASON_SD_IO;
    in.requested_duration_s = 300u;
    in.elapsed_s = 12u;
    in.effective_screen_off_s = 5u;
    in.screen_on_s = 6u;
    in.pct_start = -1;
    in.pct_end = -1;
    in.vbat_ref_start_mv = -1;
    in.vbat_ref_end_mv = -1;
    in.has_slope = false;
    char json[1024];
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, json, sizeof(json)), 0);
    pwrw_test_sidecar_data_t sd;
    CHECK_EQ_INT(pwrw_test_parse_sidecar_json(json, &sd), 0);
    CHECK(!sd.has_slope && sd.slope_mv_per_min == 0.0);
    CHECK_EQ_INT(sd.pct_start, -1);
    CHECK_EQ_INT(sd.vbat_ref_start_mv, -1);
}

static void test_sidecar_reject_malformed(void)
{
    pwrw_test_sidecar_in_t in;
    memset(&in, 0, sizeof(in));
    in.csv_file = "PL_W2T_0012.CSV";
    in.fw_version = "0.6.1";
    in.fw_build = 645u;
    in.boot_seq = 7u;
    in.status = PWRW_TEST_STATUS_DONE;
    in.reason = PWRW_TEST_REASON_DURATION;
    in.requested_duration_s = 600u;
    in.elapsed_s = 600u;
    in.effective_screen_off_s = 590u;
    in.screen_on_s = 10u;
    in.pct_start = 90;
    in.pct_end = 88;
    in.vbat_ref_start_mv = 4075;
    in.vbat_ref_end_mv = 4064;
    in.has_slope = true;
    in.slope_mv_per_min = -1.1;
    in.start_rtc_epoch_s = 1000;
    in.start_rtc_valid = true;
    char good[1024];
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, good, sizeof(good)), 0);

    pwrw_test_sidecar_data_t out;
    CHECK(pwrw_test_parse_sidecar_json(NULL, &out) != 0);
    CHECK(pwrw_test_parse_sidecar_json("", &out) != 0);
    CHECK(pwrw_test_parse_sidecar_json("{}", &out) != 0);
    CHECK_EQ_INT(out.csv_file[0], 0);

    char bad[1200];
    const char *repls[][2] = {
        { "\"schemaVersion\":1", "\"schemaVersion\":2" },
        { "\"schemaVersion\":1", "\"schemaVersion\":01" },
        { "\"schemaVersion\":1", "\"schemaVersion\":+1" },
        { "\"PL_W2T_0012.CSV\"", "\"../PL_W2T_0012.CSV\"" },
        { "\"PL_W2T_0012.CSV\"", "\"other_0012.CSV\"" },
        { "\"PL_W2T_0012.CSV\"", "\"PL_W2T_0012.json\"" },
        { "\"status\":\"done\"", "\"status\":\"ok\"" },
        { "\"reason\":\"duration\"", "\"reason\":\"aborted_med\"" },
        { "\"pctStart\":90", "\"pctStart\":101" },
        { "\"pctEnd\":88", "\"pctEnd\":-2" },
        { "\"vbatRefStartMv\":4075", "\"vbatRefStartMv\":-1" },
        { "\"slopeMvPerMinMilli\":-1100", "\"slopeMvPerMinMilli\":nullx" },
        { "\"slopeMvPerMinMilli\":-1100", "\"slopeMvPerMinMilli\":true" },
        { "\"startRtcValid\":true", "\"startRtcValid\":1" },
        { "\"elapsedS\":600", "\"elapsedS\":20" }, // eff(590)+lit(10) 远超 20 -> 矛盾拒绝
        { "\"effectiveScreenOffS\":590", "\"effectiveScreenOffS\":700" },
    };
    for (size_t i = 0; i < sizeof(repls) / sizeof(repls[0]); ++i) {
        const char *p = strstr(good, repls[i][0]);
        CHECK(p != NULL);
        if (p == NULL) {
            continue;
        }
        size_t pre = (size_t)(p - good);
        size_t rlen = strlen(repls[i][1]);
        size_t olen = strlen(repls[i][0]);
        memset(bad, 0, sizeof(bad));
        memcpy(bad, good, pre);
        memcpy(bad + pre, repls[i][1], rlen);
        strcpy(bad + pre + rlen, p + olen);
        CHECK(pwrw_test_parse_sidecar_json(bad, &out) != 0);
        CHECK_EQ_INT(out.csv_file[0], 0); // 失败清零
    }

    // 尾随垃圾 / 拼接两个 JSON / 重复键 / 截断
    (void)snprintf(bad, sizeof(bad), "%s{}", good);
    CHECK(pwrw_test_parse_sidecar_json(bad, &out) != 0);
    (void)snprintf(bad, sizeof(bad), "%s,\"extra\":1}", good); // 未闭合或多余结构 -> 原串尾 } 后还有
    CHECK(pwrw_test_parse_sidecar_json(bad, &out) != 0);
    char dup[1200];
    const char *pos = strstr(good, "\"fwBuild\":");
    CHECK(pos != NULL);
    size_t pre = (size_t)(pos - good);
    memcpy(dup, good, pre);
    strcpy(dup + pre, "\"fwBuild\":1,");
    strcpy(dup + pre + 12, pos);
    CHECK(pwrw_test_parse_sidecar_json(dup, &out) != 0);

    // 截断 JSON（末段未闭合）拒绝
    size_t glen = strlen(good);
    CHECK(glen > 12u);
    memcpy(bad, good, glen - 12u);
    bad[glen - 12u] = '\0';
    CHECK(pwrw_test_parse_sidecar_json(bad, &out) != 0);
    CHECK_EQ_INT(out.csv_file[0], 0);
    // builder fw_version 传 NULL 输出空串，解析同样兼容
    in.fw_version = NULL;
    char null_fw_json[1024];
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, null_fw_json, sizeof(null_fw_json)), 0);
    CHECK(pwrw_test_parse_sidecar_json(null_fw_json, &out) == 0);
    CHECK(out.fw_version[0] == '\0');

    // 文件名解析正反例
    uint32_t seq = 999u;
    bool isj = true;
    CHECK_EQ_INT(pwrw_test_parse_pl_w2t_filename("PL_W2T_0000.CSV", &seq, &isj), 0);
    CHECK_EQ_INT((int)seq, 0);
    CHECK(!isj);
    CHECK_EQ_INT(pwrw_test_parse_pl_w2t_filename("PL_W2T_9999.json", &seq, &isj), 0);
    CHECK_EQ_INT((int)seq, 9999);
    CHECK(isj);
    const char *bad_names[] = {
        "PL_W2T_001.CSV", "PL_W2T_10000.CSV", "pl_w2t_0001.CSV", "PL_W2T_0001.csv",
        "PL_W2T_0001.JSON", "PL_W2T_0001.json.bak", "../PL_W2T_0001.CSV",
        "/sdcard/PL_W2T_0001.CSV", "PL_W2T_000a.CSV", "PL_W2T_0001.csvx", "",
    };
    for (size_t i = 0; i < sizeof(bad_names) / sizeof(bad_names[0]); ++i) {
        CHECK_EQ_INT(pwrw_test_parse_pl_w2t_filename(bad_names[i], &seq, &isj), -1);
    }
}


static void test_format_slope_text_helper(void)
{
    pwrw_test_report_t r;
    memset(&r, 0, sizeof(r));
    char b[24];
    CHECK_EQ_INT((int)pwrw_test_format_slope_text(&r, b, sizeof(b)), 2);
    CHECK(strcmp(b, "--") == 0);
    r.has_slope = true;
    r.slope_mv_per_min = -1.1046;
    pwrw_test_report_canonicalize(&r);
    CHECK(pwrw_test_format_slope_text(&r, b, sizeof(b)) > 0);
    CHECK(strcmp(b, "-1.10 mV/min") == 0);
    r.slope_mv_per_min = 0.5040;
    pwrw_test_report_canonicalize(&r);
    pwrw_test_format_slope_text(&r, b, sizeof(b));
    CHECK(strcmp(b, "+0.50 mV/min") == 0);
    r.slope_mv_per_min = -0.004;
    pwrw_test_report_canonicalize(&r);
    pwrw_test_format_slope_text(&r, b, sizeof(b));
    CHECK(strcmp(b, "0.00 mV/min") == 0);
    r.slope_mv_per_min = -0.0049; // canonical 到 -0.005 -> -0.01（四舍五入远离零）
    pwrw_test_report_canonicalize(&r);
    pwrw_test_format_slope_text(&r, b, sizeof(b));
    CHECK(strstr(b, "-0.00") == NULL);
}

int main(void)
{
    RUN_TEST(test_gate_priority_and_thresholds);
    RUN_TEST(test_abort_and_med_prompt_edges);
    RUN_TEST(test_csv_parser_hex_and_bad_lines);
    RUN_TEST(test_fixed_effect_ols_truth_and_crosscheck);
    RUN_TEST(test_sample_insufficient_and_bad_csv_rows);
    RUN_TEST(test_names_and_sidecar_json_safety);
    RUN_TEST(test_sidecar_roundtrip_and_canonical);
    RUN_TEST(test_sidecar_reject_malformed);
    RUN_TEST(test_format_slope_text_helper);
    return test_report();
}
