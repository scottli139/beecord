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

int main(void)
{
    RUN_TEST(test_gate_priority_and_thresholds);
    RUN_TEST(test_abort_and_med_prompt_edges);
    RUN_TEST(test_csv_parser_hex_and_bad_lines);
    RUN_TEST(test_fixed_effect_ols_truth_and_crosscheck);
    RUN_TEST(test_sample_insufficient_and_bad_csv_rows);
    RUN_TEST(test_names_and_sidecar_json_safety);
    return test_report();
}
