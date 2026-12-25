// W2 待机体检后台状态机 pwrw_test_esp.c 宿主集成单测（直接编译目标同一 C 文件）：
// 用宿主临时 FAT 目录、可控假 pslog 任务模型与显式泵动的假 worker 队列验证：
// 门禁两阶段（快速预检 + FAT 空间硬校验）、幂等防重入、运行期不碰用药 suppress、自然到时 OLS 报告与
// sidecar 落盘回读（chunk 流式结果与 analyze_csv_text 一致）、亮屏剔除、提前结束与样本不足、
// 取消删除闭环与 2.5s 卡死超时保留红线、USB 2 次连续确认、med 优先级高于录音、低电/vlow、SD_IO 不写假 sidecar、
// 上次有效报告扫描与孤儿 CSV 未完成判定、不覆盖既有 CSV、启动失败 0 字节残留清理。
#include <dirent.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "test.h"
#include "board.h"
#include "esp_err.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "med/med_service.h"
#include "sys/power_axp.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "sys/pwrw_export_esp.h"
#include "sys/pwrw_test.h"
#include "sys/pwrw_test_esp.h"
#include "fw_version.h"

// ---------- 可控时间与 mock 后端状态 ----------

static int64_t s_now_us = 1766000000000000LL;
static bool s_rec_busy;
static bool s_fw_busy;
static bool s_export_running;
static bool s_format_busy;
static bool s_metro_running;
static bool s_sd_mounted = true;
static bool s_screen_off = true;
static bool s_fail_fat_info;
static uint64_t s_fat_free_bytes = 16u * 1024u * 1024u;
static bool s_fail_pslog_start;
static bool s_ps_inject_io_err;
static int s_ps_close_delay;
static uint32_t s_worker_stack_hwm = 2400u;

static bool s_med_suppress_state;
static uint8_t s_rem_count = 2u;
static uint8_t s_rem_pc[MED_STORE_REM_MAX];
static uint8_t s_rem_ids[MED_STORE_REM_MAX][MED_ID_BYTES];

static power_axp_status_snapshot_t s_pwr;
static bool ps_active;
static bool ps_stop_req;
static char ps_name[24];
static char ps_path[160];
static FILE *ps_fp;
static uint32_t ps_gen;
static uint32_t ps_lines;
static uint32_t ps_elapsed_s;
static uint32_t ps_duration_s;
static int ps_stop_reason = POWER_AXP_PSLOG_STOP_NONE;
static bool s_last_start_suppress_arg;

typedef struct {
    void (*fn)(void *);
    void *arg;
} mock_job_t;

static mock_job_t s_jobs[32];
static int s_jobs_n;
static bool s_worker_post_fail;

int64_t esp_timer_get_time(void) { return s_now_us; }

void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}
void heap_caps_free(void *ptr) { free(ptr); }

uint32_t uxTaskGetStackHighWaterMark(void *task)
{
    (void)task;
    return s_worker_stack_hwm / (uint32_t)sizeof(StackType_t);
}

bool buzz_recorder_rec_busy_or_starting(void) { return s_rec_busy; }
bool buzz_cmds_storage_formatting(void) { return s_format_busy; }
bool metronome_app_is_running_atomic(void) { return s_metro_running; }
bool buzz_fw_busy(void) { return s_fw_busy; }
bool buzz_sdcard_mounted(void) { return s_sd_mounted; }
bool screen_pwr_is_off(void) { return s_screen_off; }

esp_err_t esp_vfs_fat_info(const char *base_path, uint64_t *out_total_bytes, uint64_t *out_free_bytes)
{
    (void)base_path;
    if (s_fail_fat_info || !s_sd_mounted) {
        return ESP_FAIL;
    }
    if (out_total_bytes != NULL) {
        *out_total_bytes = 32u * 1024u * 1024u;
    }
    if (out_free_bytes != NULL) {
        *out_free_bytes = s_fat_free_bytes;
    }
    return ESP_OK;
}

void med_service_diag_copy_rem_prompts(med_diag_rem_prompts_t *out)
{
    memset(out, 0, sizeof(*out));
    out->count = s_rem_count;
    for (uint8_t i = 0; i < s_rem_count && i < MED_STORE_REM_MAX; ++i) {
        memcpy(out->items[i].slot_id, s_rem_ids[i], MED_ID_BYTES);
        out->items[i].prompt_count = s_rem_pc[i];
    }
}

void rtc_pcf_clock_snapshot(rtc_datetime_t *out, bool *valid)
{
    out->year = 2026u;
    out->month = 12u;
    out->day = 25u;
    out->hour = 10u;
    out->minute = 30u;
    out->second = 0u;
    *valid = true;
}

void power_axp_get_status_snapshot(power_axp_status_snapshot_t *out)
{
    *out = s_pwr;
}

bool pwrw_export_is_running(void) { return s_export_running; }

bool pwrw_diag_worker_post(void (*fn)(void *), void *arg)
{
    if (s_worker_post_fail || fn == NULL || s_jobs_n >= 32) {
        return false;
    }
    s_jobs[s_jobs_n].fn = fn;
    s_jobs[s_jobs_n].arg = arg;
    ++s_jobs_n;
    return true;
}

static void fake_write_csv_row(void)
{
    const uint32_t t_ms = ps_elapsed_s * 1000u;
    const uint16_t vbat = (uint16_t)(4080u - ps_elapsed_s / 60u);
    const uint32_t vbus = s_pwr.vbus_present ? 5000u : 0u;
    const uint8_t st1 = s_pwr.vbus_present ? 0x20u : 0x00u;
    const int n = fprintf(ps_fp, "%u,%u,%02X,00,%u,%u,%u,20,%u,0\n",
                          (unsigned)t_ms, (unsigned)t_ms, (unsigned)st1,
                          (unsigned)vbat, (unsigned)vbus, (unsigned)(vbat + 7u),
                          s_screen_off ? 1u : 0u);
    if (n < 0 || fflush(ps_fp) != 0) {
        fclose(ps_fp);
        ps_fp = NULL;
        ps_active = false;
        ps_stop_reason = POWER_AXP_PSLOG_STOP_IO_ERROR;
        return;
    }
    ps_lines++;
    ps_elapsed_s++;
    s_pwr.vbat_mv = vbat;
}

int power_axp_pslog_start_ex(const char *name, uint32_t duration_s, bool suppress_med)
{
    s_last_start_suppress_arg = suppress_med;
    if (ps_active) {
        return 1;
    }
    snprintf(ps_path, sizeof(ps_path), "%s/PL_%s.CSV", BOARD_SD_MOUNT_POINT, name);
    if (s_fail_pslog_start) {
        // 模拟 fopen 建了 0 字节文件后任务创建失败
        FILE *f0 = fopen(ps_path, "wb");
        if (f0 != NULL) {
            fclose(f0);
        }
        return 1;
    }
    ps_fp = fopen(ps_path, "w");
    if (ps_fp == NULL) {
        return 1;
    }
    if (fprintf(ps_fp, "t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n") < 0 ||
        fflush(ps_fp) != 0) {
        fclose(ps_fp);
        ps_fp = NULL;
        return 1;
    }
    if (suppress_med) {
        s_med_suppress_state = true; // 真实 pslog 仅 suppress_med=true 才开抑制
    }
    ps_active = true;
    ps_stop_req = false;
    ps_duration_s = duration_s;
    ps_elapsed_s = 0u;
    ps_lines = 0u;
    ps_stop_reason = POWER_AXP_PSLOG_STOP_NONE;
    snprintf(ps_name, sizeof(ps_name), "%s", name);
    ++ps_gen;
    fake_write_csv_row(); // 真实 pwr_slog 启动循环先立即写第 0 行（t_ms=0）
    return 0;
}

void power_axp_pslog_request_stop_quiet(void)
{
    ps_stop_req = true;
}

bool power_axp_pslog_running(void) { return ps_active; }
power_axp_pslog_stop_reason_t power_axp_pslog_stop_reason(void)
{
    return (power_axp_pslog_stop_reason_t)ps_stop_reason;
}

static void fake_pslog_step_1hz(void)
{
    if (!ps_active || ps_fp == NULL) {
        return;
    }
    if (s_ps_inject_io_err) {
        fclose(ps_fp);
        ps_fp = NULL;
        ps_active = false;
        ps_stop_reason = POWER_AXP_PSLOG_STOP_IO_ERROR;
        return;
    }
    if (ps_stop_req) {
        if (s_ps_close_delay > 1) {
            --s_ps_close_delay;
            return; // 仍持有文件未关闭
        }
        fclose(ps_fp);
        ps_fp = NULL;
        ps_active = false;
        ps_stop_reason = POWER_AXP_PSLOG_STOP_REQUESTED;
        return;
    }
    if (ps_elapsed_s >= ps_duration_s) {
        fclose(ps_fp);
        ps_fp = NULL;
        ps_active = false;
        ps_stop_reason = POWER_AXP_PSLOG_STOP_DURATION;
        return;
    }
    fake_write_csv_row();
}

// ---------- 测试辅助 ----------

static void close_ps_if_open(void)
{
    if (ps_fp != NULL) {
        fclose(ps_fp);
        ps_fp = NULL;
    }
    ps_active = false;
}

static void reset_sd_dir(void)
{
    struct stat st;
    if (stat(BOARD_SD_MOUNT_POINT, &st) != 0) {
        (void)mkdir(BOARD_SD_MOUNT_POINT, 0755);
    }
    DIR *d = opendir(BOARD_SD_MOUNT_POINT);
    CHECK(d != NULL);
    if (d == NULL) {
        return;
    }
    struct dirent *ent;
    char p[1200];
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        (void)snprintf(p, sizeof(p), "%s/%s", BOARD_SD_MOUNT_POINT, ent->d_name);
        (void)unlink(p);
    }
    closedir(d);
}

static void reset_harness(void)
{
    close_ps_if_open();
    reset_sd_dir();
    s_now_us = 1766000000000000LL;
    s_rec_busy = false;
    s_fw_busy = false;
    s_export_running = false;
    s_format_busy = false;
    s_metro_running = false;
    s_sd_mounted = true;
    s_screen_off = true;
    s_fail_fat_info = false;
    s_fat_free_bytes = 16u * 1024u * 1024u;
    s_fail_pslog_start = false;
    s_ps_inject_io_err = false;
    s_ps_close_delay = 1;
    s_worker_post_fail = false;
    s_med_suppress_state = false;
    s_rem_count = 2u;
    memset(s_rem_pc, 0, sizeof(s_rem_pc));
    memset(s_rem_ids, 0, sizeof(s_rem_ids));
    for (uint8_t i = 0u; i < MED_STORE_REM_MAX; ++i) {
        s_rem_ids[i][0] = (uint8_t)(0xA0u + i);
    }
    memset(&s_pwr, 0, sizeof(s_pwr));
    s_pwr.sample_ok = true;
    s_pwr.vbus_valid = true;
    s_pwr.vbus_present = false;
    s_pwr.vbat_mv = 4080u;
    s_pwr.ui_pct = 93u;
    s_pwr.raw_pct = 93u;
    s_pwr.smoothed_pct = 93u;
    s_pwr.pct_known = true;
    s_pwr.charging = false;
    ps_stop_req = false;
    ps_stop_reason = POWER_AXP_PSLOG_STOP_NONE;
    ps_elapsed_s = 0u;
    ps_duration_s = 0u;
    ps_lines = 0u;
    s_jobs_n = 0;
    pwrw_test_esp_reset_for_test();
}

static void pump_worker_jobs(void)
{
    while (s_jobs_n > 0) {
        mock_job_t j = s_jobs[0];
        memmove(s_jobs, s_jobs + 1, sizeof(mock_job_t) * (size_t)(s_jobs_n - 1));
        --s_jobs_n;
        j.fn(j.arg);
    }
}

static void step_1s(bool run_worker)
{
    s_now_us += 1000000LL;
    fake_pslog_step_1hz();
    pwrw_test_esp_tick_1hz(7u);
    if (run_worker) {
        pump_worker_jobs();
    }
}

static void step_n(int n, bool run_worker)
{
    for (int i = 0; i < n; ++i) {
        step_1s(run_worker);
    }
}

static void run_until_inactive(int max_ticks)
{
    for (int i = 0; i < max_ticks && pwrw_test_esp_is_active(); ++i) {
        step_1s(true);
    }
}

static void make_abs_path(char *out, size_t cap, const char *name)
{
    (void)snprintf(out, cap, "%s/%s", BOARD_SD_MOUNT_POINT, name);
}

static bool file_exists(const char *name)
{
    char p[256];
    struct stat st;
    make_abs_path(p, sizeof(p), name);
    return stat(p, &st) == 0;
}

static long file_size_of(const char *name)
{
    char p[256];
    struct stat st;
    make_abs_path(p, sizeof(p), name);
    return stat(p, &st) == 0 ? (long)st.st_size : -1L;
}

static bool read_whole_file(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    const size_t n = fread(buf, 1u, cap - 1u, f);
    const bool ok = ferror(f) == 0 && feof(f) != 0;
    fclose(f);
    if (!ok) {
        return false;
    }
    buf[n] = '\0';
    return true;
}


static void write_fake_csv_file(const char *name, uint32_t rows)
{
    char p[256];
    make_abs_path(p, sizeof(p), name);
    FILE *f = fopen(p, "w");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    fprintf(f, "t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n");
    for (uint32_t i = 0u; i < rows; ++i) {
        fprintf(f, "%u,%u,00,00,%u,0,%u,20,1,0\n",
                (unsigned)(i * 1000u), (unsigned)(i * 1000u),
                (unsigned)(4080u - i / 60u), (unsigned)(4087u - i / 60u));
    }
    fclose(f);
}

// ---------- 用例 ----------

static void test_start_gates_two_stage_and_idempotent(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;

    // G1 VBUS 在位快速预检拒绝
    s_pwr.vbus_present = true;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_VBUS);
    s_pwr.vbus_present = false;
    CHECK_EQ_INT(pwrw_test_esp_request_start(20) == PWRW_TEST_BLOCK_OK, true); // 校验通过

    // 上一个已投递 start 请求尚未 tick 消费 -> reset 掉重来保证独立
    reset_harness();

    s_rec_busy = true;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_REC);
    s_rec_busy = false;
    s_export_running = true;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_EXPORT);
    s_export_running = false;
    s_metro_running = true;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_METRONOME);
    s_metro_running = false;
    s_sd_mounted = false;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_SD);
    s_sd_mounted = true;

    // 空间不足：快速预检（不查 FAT）放行投递，后台 tick 硬校验 FAT free <4MB 拒绝并发 error 事件
    s_fat_free_bytes = 1024u * 1024u;
    pwrw_test_esp_get_status(&st);
    const uint32_t err_ev0 = st.error_event_seq;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_OK);
    step_1s(true); // tick 消费 start 请求 -> FAT 硬校验拒绝，stage 仍 IDLE
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_IDLE);
    CHECK(!pwrw_test_esp_is_active());
    CHECK(!ps_active);
    CHECK(st.error_event_seq == err_ev0 + 1u);
    CHECK(st.error_is_block);
    CHECK_EQ_INT(st.block_code, PWRW_TEST_BLOCK_SD);
    CHECK(!file_exists("PL_W2T_0001.CSV"));

    // 恢复正常空间：连点两次 request_start 合并幂等只启动一次
    s_fat_free_bytes = 16u * 1024u * 1024u;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_OK);
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_OK); // 未 tick 前再点合并
    step_1s(false);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_RUNNING);
    CHECK(st.running);
    CHECK(pwrw_test_esp_is_active());
    CHECK(ps_active);
    CHECK_EQ_INT(ps_gen, 1); // 只启动了一次
    CHECK(!s_last_start_suppress_arg); // suppress_med=false
    CHECK(!s_med_suppress_state);      // 假 med suppress 保持 false
    CHECK(file_exists("PL_W2T_0001.CSV"));
    // active 期间再调 request_start 被拒且不重启
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_SLOG);
    CHECK_EQ_INT(ps_gen, 1);

    // 清理运行
    pwrw_test_esp_request_cancel();
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_IDLE);
    CHECK(!ps_active);
    CHECK(!file_exists("PL_W2T_0001.CSV")); // 取消删除已确认移除 CSV
}

static void test_full_run_duration_ols_and_sidecar_verify(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;

    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK); // 5 分钟
    // 运行前半段保持熄屏，约 100s 后短暂亮屏 20s 再熄屏，验证 screen_on 段被剔除
    step_n(1, false); // tick 启动 pslog
    step_n(100, false);
    s_screen_off = false;
    step_n(20, false);
    s_screen_off = true;
    // 自然跑到 300s 结束 + 收尾（pslog DURATION 停 -> STOPPING -> FINALIZING worker -> REPORT）
    for (int i = 0; i < 260 && pwrw_test_esp_is_active(); ++i) {
        step_1s(true);
    }
    run_until_inactive(30);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_REPORT);
    CHECK(!st.running);
    CHECK(!st.finishing);
    CHECK(!pwrw_test_esp_is_active());
    CHECK(!ps_active);
    CHECK(!s_med_suppress_state); // 全程从未静默用药提醒

    CHECK_EQ_INT(st.cur.test_status, PWRW_TEST_STATUS_DONE);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_DURATION);
    const pwrw_test_report_t *r = &st.cur.report;
    CHECK(r->elapsed_s >= 295u && r->elapsed_s <= 305u);
    CHECK(r->effective_screen_off_s >= 275u && r->effective_screen_off_s <= 285u);
    CHECK(r->screen_on_s >= 15u && r->screen_on_s <= 25u);
    CHECK(r->has_slope);
    CHECK_EQ_INT((int)r->badge, PWRW_TEST_BADGE_REF_VALID); // DONE 且含亮屏剔除 -> 参考有效
    CHECK(r->vbat_refs_valid);
    CHECK(r->slope_mv_per_min < -0.5 && r->slope_mv_per_min > -2.0);
    CHECK(r->pct_start == 93);

    // 1) worker 流式 chunk 解析结果与整块内存 analyze_csv_text 结果等价（容差仅来自 canonical 量化，应一致）
    char csv_path[256];
    make_abs_path(csv_path, sizeof(csv_path), st.cur.csv_name);
    char *csv_txt = (char *)malloc(65536u);
    CHECK(csv_txt != NULL);
    CHECK(read_whole_file(csv_path, csv_txt, 65536u));
    pwrw_test_report_t mem_r;
    pwrw_test_analyze_csv_text(csv_txt, st.cur.report.requested_duration_s,
                               PWRW_TEST_STATUS_DONE, r->pct_start, r->pct_end, &mem_r);
    free(csv_txt);
    CHECK_EQ_INT(mem_r.effective_screen_off_s, r->effective_screen_off_s);
    CHECK_EQ_INT(mem_r.screen_on_s, r->screen_on_s);
    CHECK(mem_r.has_slope == r->has_slope);
    // mem_r 经同一 canonical 后斜率应与流式落盘报告逐位一致（流式 analyzer 与整块解析逐点相同）
    pwrw_test_report_canonicalize(&mem_r);
    CHECK(mem_r.slope_mv_per_min == r->slope_mv_per_min);

    // 2) sidecar 文件存在、Python json.loads 严格可解析、C 解析往返报告字段完全一致
    CHECK(file_exists(st.cur.json_name));
    char json_path[256];
    make_abs_path(json_path, sizeof(json_path), st.cur.json_name);
    char cmd[600];
    (void)snprintf(cmd, sizeof(cmd),
                   "python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); "
                   "assert d[\"schemaVersion\"]==1 and d[\"status\"]==\"done\" "
                   "and d[\"slopeMvPerMinMilli\"] is not None and d[\"bootSeq\"]==7' '%s'",
                   json_path);
    CHECK_EQ_INT(system(cmd), 0);

    char json_buf[1200];
    CHECK(read_whole_file(json_path, json_buf, sizeof(json_buf)));
    pwrw_test_sidecar_data_t sd;
    CHECK_EQ_INT(pwrw_test_parse_sidecar_json(json_buf, &sd), 0);
    CHECK_EQ_INT((int)sd.status, PWRW_TEST_STATUS_DONE);
    CHECK_EQ_INT((int)sd.reason, PWRW_TEST_REASON_DURATION);
    CHECK_EQ_INT((int)sd.boot_seq, 7);
    pwrw_test_report_t back_r;
    pwrw_test_sidecar_to_report(&sd, &back_r);
    CHECK(back_r.slope_mv_per_min == r->slope_mv_per_min);
    CHECK_EQ_INT((int)back_r.badge, (int)r->badge);
    CHECK_EQ_INT(back_r.effective_screen_off_s, r->effective_screen_off_s);
    CHECK_EQ_INT(back_r.screen_on_s, r->screen_on_s);

    // last 缓存同步为刚写的有效报告
    CHECK(st.has_last_report);
    CHECK(!st.last_incomplete);
    char exp_slope[24];
    (void)pwrw_test_format_slope_text(r, exp_slope, sizeof(exp_slope));
    CHECK(strcmp(st.last_slope_text, exp_slope) == 0);
}

static void test_screen_on_low_and_insufficient_and_early(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;
    // 电量 93 -> 提前结束有效熄屏 <180s -> 样本不足且无斜率 sidecar null
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    step_n(60, false);
    pwrw_test_esp_finish_early();
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_REPORT);
    CHECK_EQ_INT(st.cur.test_status, PWRW_TEST_STATUS_EARLY);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_USER_EARLY);
    CHECK(!st.cur.report.has_slope);
    CHECK_EQ_INT((int)st.cur.report.badge, PWRW_TEST_BADGE_INSUFFICIENT);
    char b[24];
    (void)pwrw_test_format_slope_text(&st.cur.report, b, sizeof(b));
    CHECK(strcmp(b, "--") == 0);
    char json_path[256], json_buf[1200];
    make_abs_path(json_path, sizeof(json_path), st.cur.json_name);
    CHECK(read_whole_file(json_path, json_buf, sizeof(json_buf)));
    CHECK(strstr(json_buf, "\"slopeMvPerMinMilli\":null") != NULL);
    CHECK(strstr(json_buf, "\"status\":\"early\",\"reason\":\"user_early\"") != NULL);
}

static void test_cancel_timeout_preserves_csv(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;
    CHECK_EQ_INT(pwrw_test_esp_request_start(10), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    step_n(5, false);
    pwrw_test_esp_get_status(&st);
    const char *csv_name = "PL_W2T_0001.CSV";
    CHECK(file_exists(csv_name));
    const uint32_t can_ev0 = st.cancel_event_seq;
    const uint32_t err_ev0 = st.error_event_seq;

    s_ps_close_delay = 20; // 模拟 pslog 卡死 20 拍不关闭文件
    pwrw_test_esp_request_cancel();
    step_n(4, true); // 4s > 2.5s 超时上限
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_IDLE);
    CHECK(!st.finishing);
    CHECK(st.cancel_event_seq == can_ev0); // 未发「已删除」事件（绝不谎报已删除）
    CHECK(st.error_event_seq == err_ev0 + 1u);
    CHECK(!st.error_is_block);
    CHECK(st.error_text[0] != '\0');
    CHECK(file_exists(csv_name));          // 正在写/未确认关闭的 CSV 未被强删
    CHECK(ps_active);                      // 假 pslog 确实还没退出
    CHECK(s_jobs_n == 0);                  // 未向 worker 投递并发读/删任务

    // 恢复 pslog 正常退出后清理现场，避免影响下例
    s_ps_close_delay = 1;
    s_ps_inject_io_err = false;
    close_ps_if_open();
}

static void test_abort_usb_streak_med_priority_rec_low(void)
{
    pwrw_test_esp_status_t st;

    // 1) USB 单次毛刺不停，连续 2 次才停
    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    s_pwr.vbus_present = true;
    step_1s(false); // streak=1
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_RUNNING);
    s_pwr.vbus_present = false;
    step_1s(false); // streak 清零
    s_pwr.vbus_present = true;
    step_1s(false); // streak=1
    step_1s(false); // streak=2 -> ABORT_USB
    run_until_inactive(15);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_REPORT);
    CHECK_EQ_INT(st.cur.test_status, PWRW_TEST_STATUS_ABORTED);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_USB);
    char jb[1200], jp[256];
    make_abs_path(jp, sizeof(jp), st.cur.json_name);
    CHECK(read_whole_file(jp, jb, sizeof(jb)));
    CHECK(strstr(jb, "\"status\":\"aborted\",\"reason\":\"usb\"") != NULL);

    // 2) med 与 rec 同拍：med 优先级最高且全程未 suppress
    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    step_n(5, false);
    s_rem_pc[1] = 1u;      // 槽位 1 提醒次数 +1
    s_rec_busy = true;     // 同拍也开始录音
    step_1s(false);        // 触发停止（先 break 本拍，下一拍 pslog 关闭）
    s_rec_busy = false;    // 模拟录音只瞬时忙即停，避免后续干扰
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_REPORT);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_MED); // med 压过 rec
    CHECK(!s_med_suppress_state);
    make_abs_path(jp, sizeof(jp), st.cur.json_name);
    CHECK(read_whole_file(jp, jb, sizeof(jb)));
    CHECK(strstr(jb, "\"reason\":\"med\"") != NULL);

    // 3) 纯录音抢占 -> reason=rec
    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    s_rec_busy = true;
    step_1s(false);
    s_rec_busy = false;
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_REC);

    // 4) 低电：pct<15（未充电）与 vlow_confirmed 电压兜底各触发一次
    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    s_pwr.ui_pct = 14u;
    step_1s(false);
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_LOW);

    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    s_pwr.vlow_confirmed = true; // pct 仍 93 但电压兜底确认低电
    step_1s(false);
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_LOW);
}

static void test_sd_io_error_no_fake_sidecar(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    step_n(5, false);
    s_ps_inject_io_err = true;
    step_1s(false); // pslog 以 IO_ERROR 退出并关闭
    run_until_inactive(20);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_REPORT);
    CHECK_EQ_INT(st.cur.test_status, PWRW_TEST_STATUS_ABORTED);
    CHECK_EQ_INT(st.cur.reason, PWRW_TEST_REASON_SD_IO);
    CHECK(!file_exists(st.cur.json_name)); // PLAN：SD IO 失败不强写 sidecar 冒充完整
    CHECK(file_exists(st.cur.csv_name));   // CSV 保留供事后核对
    CHECK(st.last_incomplete);             // 无有效 sidecar -> 未完成提示
}

static void test_last_report_scan_orphan_and_no_overwrite(void)
{
    reset_harness();
    // 预置有效报告 0003（有 CSV + 合法 JSON），残缺 0002（只有 JSON 无 CSV），孤儿 0005（只有 CSV 无 JSON）
    write_fake_csv_file("PL_W2T_0003.CSV", 200u);
    char side_json[1024];
    pwrw_test_sidecar_in_t in;
    memset(&in, 0, sizeof(in));
    in.csv_file = "PL_W2T_0003.CSV";
    in.fw_version = FW_VERSION;
    in.fw_build = FW_BUILD;
    in.boot_seq = 3u;
    in.status = PWRW_TEST_STATUS_DONE;
    in.reason = PWRW_TEST_REASON_DURATION;
    in.requested_duration_s = 200u;
    in.elapsed_s = 200u;
    in.effective_screen_off_s = 200u;
    in.pct_start = 90;
    in.pct_end = 89;
    in.vbat_ref_start_mv = 4080;
    in.vbat_ref_end_mv = 4076;
    in.has_slope = true;
    in.slope_mv_per_min = -0.85;
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, side_json, sizeof(side_json)), 0);
    char p3j[256];
    make_abs_path(p3j, sizeof(p3j), "PL_W2T_0003.json");
    FILE *f = fopen(p3j, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(side_json, 1u, strlen(side_json), f);
        fclose(f);
    }

    // 0002 只有 JSON（拷同内容但改 csvFile 为 0002 即可构造独立合法 JSON 配缺 CSV 测试）
    write_fake_csv_file("PL_W2T_0002.CSV", 10u);
    // 先把 0002 CSV 删掉，只留 0002.json -> load_valid_report_for_seq(2) 应拒绝
    make_abs_path(p3j, sizeof(p3j), "PL_W2T_0002.CSV");
    CHECK_EQ_INT(unlink(p3j), 0);
    in.csv_file = "PL_W2T_0002.CSV";
    CHECK_EQ_INT(pwrw_test_build_sidecar_json(&in, side_json, sizeof(side_json)), 0);
    make_abs_path(p3j, sizeof(p3j), "PL_W2T_0002.json");
    f = fopen(p3j, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(side_json, 1u, strlen(side_json), f);
        fclose(f);
    }

    write_fake_csv_file("PL_W2T_0005.CSV", 120u); // 孤儿 0005：最新 CSV 无 sidecar
    long orig_0003_sz = file_size_of("PL_W2T_0003.CSV");
    CHECK(orig_0003_sz > 0);

    // 不擦目录，仅复位模块静态状态（模拟设备重启后重新扫描 SD）
    close_ps_if_open();
    s_jobs_n = 0;
    pwrw_test_esp_reset_for_test();
    pwrw_test_esp_status_t st;
    step_1s(false); // boot 投递 scan（未 pump worker 前不应立刻有 last）
    pwrw_test_esp_get_status(&st);
    CHECK(!st.has_last_report);
    pump_worker_jobs(); // worker 执行目录扫描（纯只读）
    step_1s(false);     // tick 合并扫描结果
    pwrw_test_esp_get_status(&st);
    CHECK(st.has_last_report);
    CHECK(strcmp(st.last.csv_name, "PL_W2T_0003.CSV") == 0); // 跳过无 CSV 的 0002 与无 JSON 的 0005
    CHECK(st.last_incomplete); // 最新 CSV 0005 > 最近有效 0003 -> 未完成提示
    CHECK(strstr(st.last_slope_text, "mV/min") != NULL);

    // 新启动一次测试再取消：新选序号不得覆盖 0003 既有 CSV，且取消完成自动重扫后 0005 仍是孤儿
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    pwrw_test_esp_get_status(&st);
    // RUNNING 阶段 cur.csv_name 由状态机写入（start 分支写 s_w.csv? 检查 s_w.cur.csv_name 同步字段）
    CHECK(st.last_incomplete || st.stage == PWRW_TEST_STAGE_RUNNING);
    pwrw_test_esp_request_cancel();
    run_until_inactive(20);
    step_1s(true); // 完成取消后的 scan
    pwrw_test_esp_get_status(&st);
    CHECK(st.last_incomplete); // 孤儿 0005 仍未完成
    CHECK_EQ_INT(file_size_of("PL_W2T_0003.CSV"), orig_0003_sz); // 0003 原文件未被覆盖一字节

    // 删除孤儿 0005 后再触发一次取消流程触发的扫描 -> incomplete 清 false，last 仍是 0003
    make_abs_path(p3j, sizeof(p3j), "PL_W2T_0005.CSV");
    CHECK_EQ_INT(unlink(p3j), 0);
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    pwrw_test_esp_request_cancel();
    run_until_inactive(20);
    step_1s(true);
    step_1s(false);
    pwrw_test_esp_get_status(&st);
    CHECK(!st.last_incomplete);
    CHECK(st.has_last_report);
    CHECK(strcmp(st.last.csv_name, "PL_W2T_0003.CSV") == 0);
}

static void test_start_failure_zero_byte_cleanup_and_worker_post_retry(void)
{
    reset_harness();
    pwrw_test_esp_status_t st;
    s_fail_pslog_start = true;
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_n(6, true);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_IDLE);
    CHECK(!st.running);
    CHECK(!pwrw_test_esp_is_active());
    CHECK(st.error_event_seq >= 1u);
    CHECK(!file_exists("PL_W2T_0001.CSV")); // 0 字节残留已被清理

    // worker 投递暂时失败时状态机不丢收尾、下拍自动重投直至成功
    reset_harness();
    CHECK_EQ_INT(pwrw_test_esp_request_start(5), PWRW_TEST_BLOCK_OK);
    step_1s(true);
    step_n(3, false);
    s_worker_post_fail = true;
    pwrw_test_esp_request_cancel(); // 请求取消删除，但 worker 队列暂满投递失败
    step_n(3, false);               // 3s 内投递失败 -> 状态保持 STOPPING 等重投（不是 pslog 超时，pslog 早已停）
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_STOPPING);
    CHECK(!ps_active);
    CHECK(file_exists("PL_W2T_0001.CSV")); // 未投递成功前 CSV 尚在
    s_worker_post_fail = false;           // 恢复投递能力
    run_until_inactive(20);
    step_1s(true);
    pwrw_test_esp_get_status(&st);
    CHECK_EQ_INT(st.stage, PWRW_TEST_STAGE_IDLE);
    CHECK(!file_exists("PL_W2T_0001.CSV")); // 重投成功后取消删除完成
}

int main(void)
{
    RUN_TEST(test_start_gates_two_stage_and_idempotent);
    RUN_TEST(test_full_run_duration_ols_and_sidecar_verify);
    RUN_TEST(test_screen_on_low_and_insufficient_and_early);
    RUN_TEST(test_cancel_timeout_preserves_csv);
    RUN_TEST(test_abort_usb_streak_med_priority_rec_low);
    RUN_TEST(test_sd_io_error_no_fake_sidecar);
    RUN_TEST(test_last_report_scan_orphan_and_no_overwrite);
    RUN_TEST(test_start_failure_zero_byte_cleanup_and_worker_post_retry);
    reset_harness();
    rmdir(BOARD_SD_MOUNT_POINT);
    return test_report();
}
