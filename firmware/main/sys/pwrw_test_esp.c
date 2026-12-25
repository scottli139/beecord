// W2 待机体检 ESP 后台控制状态机（仅 2.16 编译，BEECORD_HAS_PWR_WIDGET）。
// 设计纪律：
//  - 状态机与对外快照唯一写者为 power_poll_task 上下文中的 pwrw_test_esp_tick_1hz；
//  - UI/REPL 请求接口只做 RAM 快速门禁预检 + 原子请求标志置位，立即返回、绝不读写 SD/CSV；
//  - 运行期监测只用 1Hz 电源缓存快照、screen_pwr_is_off 与 med 短锁纯内存提醒次数快照，零新增 I²C、
//    不碰用药 suppress、不申请屏幕保亮、不刷新熄屏计时、不改用户 screen_off 设置；
//  - 所有重活（流式读 CSV 算固定效应 OLS、写临时 sidecar + rename + 回读校验、取消删除 CSV、扫描上次报告）
//    全部投递到常驻 diag_worker 串行执行；worker 只回填单实例 job 结果缓冲并以 release 原子置 done，
//    由下一拍 tick 统一迁移状态机，worker 不直接改状态机/对外快照，杜绝跨任务撕裂与锁车队。
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "sys/pwrw_test_esp.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sdkconfig.h"
#include "board.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio/buzz_recorder.h"
#include "ble/buzz_cmds.h"
#include "metronome/metronome_runtime.h"
#include "ota/buzz_fw.h"
#include "storage/buzz_sdcard.h"
#include "sys/power_axp.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "ui/screen_pwr.h"
#include "fw_version.h"

#ifdef BEECORD_HAS_MED
#include "med/med_service.h"
#endif

#include "sys/pwrw_export_esp.h"
#include "sys/pwrw_model.h"

#define TEST_CSV_PATH_CAP 96u
#define TEST_STOP_TIMEOUT_MS 2500u
#define TEST_JOB_POST_TIMEOUT_MS 15000u
#define TEST_SCAN_DIR_ITEMS_MAX 8192u
#define TEST_SCAN_CAND_MAX 32u
#define TEST_JSON_IO_BUF_CAP 1200u

enum {
    JOB_KIND_FINALIZE = 0,
    JOB_KIND_CANCEL_DELETE = 1,
    JOB_KIND_CLEAN_EMPTY = 2, // 仅删除本次启动失败残留的 0 字节 CSV（不碰有数据的文件）
};

typedef struct {
    uint8_t kind;
    char csv_path[TEST_CSV_PATH_CAP];
    char csv_name[24];
    char json_name[24];
    uint32_t requested_s;
    int32_t pct_start;
    int32_t pct_end;
    uint8_t status;
    uint8_t reason;
    int64_t start_rtc_epoch;
    bool start_rtc_valid;
    uint32_t boot_seq;

    // worker 输出（done 原子 release 发布）
    pwrw_test_report_t report;
    bool sidecar_written;
    bool op_ok;
    uint32_t hwm_bytes;
    volatile uint32_t done;
} pwrw_test_fin_job_t;

typedef struct {
    bool has_last;
    pwrw_test_report_slot_t last;
    bool last_incomplete;
    uint32_t top_csv_seq;
    uint32_t top_json_seq;
    uint32_t max_seen_seq;
    volatile uint32_t done;
} pwrw_test_scan_job_t;

static portMUX_TYPE s_pub_mux = portMUX_INITIALIZER_UNLOCKED;
static EXT_RAM_BSS_ATTR pwrw_test_esp_status_t s_pub;
static pwrw_test_esp_status_t s_w; // 仅 power_poll_task 读写

static volatile bool s_req_start;
static volatile uint8_t s_req_dur_min = 10u;
static volatile bool s_req_finish;
static volatile bool s_req_cancel;

static pwrw_test_fin_job_t s_fin_job;   // 单实例飞行：tick 拥有 -> 投递 worker -> worker 写结果+done -> tick 收回
static pwrw_test_scan_job_t s_scan_job; // 同上（扫描独立于 finalize 单实例并行不冲突：worker 串行执行）

// 仅 worker 上下文访问的静态工作缓冲（避免占 diag_worker 内部 SRAM 栈）
static EXT_RAM_BSS_ATTR pwrw_test_analyzer_t s_an;
static EXT_RAM_BSS_ATTR char s_json_buf[1024];
static EXT_RAM_BSS_ATTR char s_verify_buf[TEST_JSON_IO_BUF_CAP];
static EXT_RAM_BSS_ATTR char s_scan_json_name[24];

// 以下状态机私有运行变量仅 power_poll_task tick 访问
static bool s_boot_init_done;
static uint32_t s_next_seq_hint = 1u;
static char s_cur_csv_path[TEST_CSV_PATH_CAP];
static char s_cur_csv_name[24];
static char s_cur_json_name[24];

static uint32_t s_start_ms;
static uint32_t s_last_run_tick_ms;
static uint32_t s_eff_ms;
static uint32_t s_lit_ms;
static uint8_t s_vbus_streak;
static int32_t s_pct_start = -1;
static int64_t s_start_rtc_epoch = -1;
static bool s_start_rtc_valid;

static uint32_t s_stopping_since_ms;
static uint8_t s_stop_status = PWRW_TEST_STATUS_DONE;
static uint8_t s_stop_reason = PWRW_TEST_REASON_DURATION;
static bool s_cancel_pending;
static bool s_fin_inflight;
static bool s_scan_inflight;
static bool s_scan_pending;

#ifdef BEECORD_HAS_MED
static med_diag_rem_prompts_t s_med_prev; // 上次 tick 的提醒计数基线（滚动更新）
#endif

static uint32_t now_ms_u32(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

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

static void set_block_error(uint8_t block_code)
{
    s_w.error_is_block = true;
    s_w.block_code = block_code;
    s_w.error_text[0] = '\0';
    ++s_w.error_event_seq;
}

static void set_text_error(const char *msg)
{
    s_w.error_is_block = false;
    s_w.block_code = 0u;
    copy_cap(s_w.error_text, sizeof(s_w.error_text), msg);
    ++s_w.error_event_seq;
}

static uint32_t s_ver_counter;

static void commit_pub(void)
{
    s_w.version = ++s_ver_counter;
    portENTER_CRITICAL(&s_pub_mux);
    s_pub = s_w;
    portEXIT_CRITICAL(&s_pub_mux);
}

void pwrw_test_esp_get_status(pwrw_test_esp_status_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_pub_mux);
    *out = s_pub;
    portEXIT_CRITICAL(&s_pub_mux);
}

bool pwrw_test_esp_is_active(void)
{
    portENTER_CRITICAL(&s_pub_mux);
    const uint8_t st = s_pub.stage;
    portEXIT_CRITICAL(&s_pub_mux);
    return st == PWRW_TEST_STAGE_RUNNING || st == PWRW_TEST_STAGE_STOPPING ||
           st == PWRW_TEST_STAGE_FINALIZING;
}

static bool metro_running_now(void)
{
#ifdef BEECORD_HAS_METRONOME
    return metronome_app_is_running_atomic();
#else
    return false;
#endif
}

static void collect_gate_in(pwrw_test_gate_in_t *in, bool check_fat_space)
{
    memset(in, 0, sizeof(*in));
    power_axp_status_snapshot_t pwr;
    power_axp_get_status_snapshot(&pwr);
    in->vbus_sample_ok = pwr.sample_ok && pwr.vbus_valid;
    in->vbus_present = pwr.vbus_present;
    in->rec_busy = buzz_recorder_rec_busy_or_starting();
    in->fw_busy = buzz_fw_busy();
    in->export_busy = pwrw_export_is_running();
    in->slog_running = power_axp_pslog_running();
    in->format_busy = buzz_cmds_storage_formatting();
    in->metronome_running = metro_running_now();
    in->sd_mounted = buzz_sdcard_mounted();
    in->sd_free_bytes = PWRW_TEST_MIN_FREE_BYTES;
    if (check_fat_space && in->sd_mounted && !in->format_busy) {
        uint64_t total_b = 0u, free_b = 0u;
        if (esp_vfs_fat_info(BOARD_SD_MOUNT_POINT, &total_b, &free_b) == ESP_OK) {
            in->sd_free_bytes = free_b;
        } else {
            in->sd_free_bytes = 0u;
        }
    }
    in->pct_known = pwr.pct_known;
    in->pct = pwr.pct_known ? pwr.ui_pct : 0xFFu;
    in->power_low_confirmed = pwr.low_pct_confirmed || pwr.vlow_confirmed || pwr.low_track;
}

pwrw_test_block_t pwrw_test_esp_request_start(uint8_t dur_min)
{
    if (!pwrw_test_duration_min_valid(dur_min)) {
        return PWRW_TEST_BLOCK_LOW_PCT;
    }
    if (pwrw_test_esp_is_active()) {
        return PWRW_TEST_BLOCK_SLOG; // 已有体检/收尾进行中，幂等不重复启动
    }
    pwrw_test_gate_in_t gin;
    collect_gate_in(&gin, false);
    const pwrw_test_block_t blk = pwrw_test_gate_check(&gin);
    if (blk != PWRW_TEST_BLOCK_OK) {
        return blk;
    }
    __atomic_store_n(&s_req_dur_min, dur_min, __ATOMIC_RELAXED);
    __atomic_store_n(&s_req_start, true, __ATOMIC_RELEASE);
    return PWRW_TEST_BLOCK_OK;
}

void pwrw_test_esp_finish_early(void)
{
    __atomic_store_n(&s_req_finish, true, __ATOMIC_RELEASE);
}

void pwrw_test_esp_request_cancel(void)
{
    __atomic_store_n(&s_req_cancel, true, __ATOMIC_RELEASE);
}

// ---------------- diag_worker 内执行的文件任务（单 worker 串行，静态缓冲零并发） ----------------

static bool read_small_file(const char *path, char *buf, size_t cap, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    size_t n = fread(buf, 1u, cap, f);
    const bool io_ok = (ferror(f) == 0);
    const bool eof_ok = (n < cap) ? (feof(f) != 0) : false;
    fclose(f);
    if (!io_ok || !eof_ok || n == 0u || n + 1u > cap) {
        return false;
    }
    buf[n] = '\0';
    if (len_out != NULL) {
        *len_out = n;
    }
    return true;
}

static bool stream_analyze_csv(const char *csv_path, uint32_t requested_s, uint8_t status,
                               int32_t pct_start, int32_t pct_end, pwrw_test_report_t *out)
{
    FILE *f = fopen(csv_path, "rb");
    pwrw_test_analyzer_init(&s_an);
    uint32_t data_rows = 0u;

    if (f != NULL) {
        uint8_t *chunk = (uint8_t *)heap_caps_malloc(4096u, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        char line[192];
        size_t used = 0u;
        bool drop = false;
        if (chunk != NULL) {
            for (;;) {
                const size_t nr = fread(chunk, 1u, 4096u, f);
                if (nr == 0u) {
                    break;
                }
                for (size_t i = 0u; i < nr; ++i) {
                    const char c = (char)chunk[i];
                    if (c == '\n') {
                        if (!drop) {
                            line[used] = '\0';
                            pwrw_test_row_t row;
                            if (pwrw_test_parse_csv_line(line, &row) == 0) {
                                pwrw_test_analyzer_feed_row(&s_an, &row);
                                ++data_rows;
                            }
                        }
                        used = 0u;
                        drop = false;
                    } else if (!drop) {
                        if (used + 1u < sizeof(line)) {
                            line[used++] = c;
                        } else {
                            drop = true; // 超长畸形行整行丢弃至换行，不半截解析
                            used = 0u;
                        }
                    }
                }
                if (feof(f)) {
                    break;
                }
            }
            if (!drop && used > 0u) {
                line[used] = '\0';
                pwrw_test_row_t row;
                if (pwrw_test_parse_csv_line(line, &row) == 0) {
                    pwrw_test_analyzer_feed_row(&s_an, &row);
                    ++data_rows;
                }
            }
        }
        heap_caps_free(chunk);
        fclose(f);
    }

    pwrw_test_analyzer_finish(&s_an, requested_s, (pwrw_test_status_t)status,
                              pct_start, pct_end, out);
    pwrw_test_report_canonicalize(out);
    if (data_rows == 0u) {
        out->has_slope = false;
        out->slope_mv_per_min = 0.0;
        out->vbat_refs_valid = false;
        out->vbat_ref_start_mv = 0u;
        out->vbat_ref_end_mv = 0u;
        out->delta_mv = 0;
        out->badge = PWRW_TEST_BADGE_INSUFFICIENT;
    }
    return data_rows > 0u;
}

static bool write_sidecar_verified(const char *json_name, const pwrw_test_fin_job_t *job,
                                   const pwrw_test_report_t *r)
{
    pwrw_test_sidecar_in_t in;
    memset(&in, 0, sizeof(in));
    in.csv_file = job->csv_name;
    in.fw_version = FW_VERSION;
    in.fw_build = (uint32_t)FW_BUILD;
    in.boot_seq = job->boot_seq;
    in.status = (pwrw_test_status_t)job->status;
    in.reason = (pwrw_test_reason_t)job->reason;
    in.requested_duration_s = job->requested_s;
    in.elapsed_s = r->elapsed_s;
    in.effective_screen_off_s = r->effective_screen_off_s;
    in.screen_on_s = r->screen_on_s;
    in.removed_segments_count = r->removed_segments_count;
    in.pct_start = r->pct_start;
    in.pct_end = r->pct_end;
    in.vbat_ref_start_mv = r->vbat_refs_valid ? (int32_t)r->vbat_ref_start_mv : -1;
    in.vbat_ref_end_mv = r->vbat_refs_valid ? (int32_t)r->vbat_ref_end_mv : -1;
    in.has_slope = r->has_slope;
    in.slope_mv_per_min = r->slope_mv_per_min;
    in.start_rtc_epoch_s = job->start_rtc_epoch;
    in.start_rtc_valid = job->start_rtc_valid;

    if (pwrw_test_build_sidecar_json(&in, s_json_buf, sizeof(s_json_buf)) != 0) {
        return false;
    }
    const size_t jlen = strlen(s_json_buf);
    if (jlen == 0u || jlen >= TEST_JSON_IO_BUF_CAP) {
        return false;
    }

    char tmp_path[TEST_CSV_PATH_CAP];
    char json_path[TEST_CSV_PATH_CAP];
    (void)snprintf(tmp_path, sizeof(tmp_path), "%s/.%.24s.tmp", BOARD_SD_MOUNT_POINT, json_name);
    (void)snprintf(json_path, sizeof(json_path), "%s/%.24s", BOARD_SD_MOUNT_POINT, json_name);

    FILE *f = fopen(tmp_path, "wb");
    if (f == NULL) {
        return false;
    }
    bool ok = (fwrite(s_json_buf, 1u, jlen, f) == jlen);
    if (fflush(f) != 0 || ferror(f) || fsync(fileno(f)) != 0) {
        ok = false;
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    if (!ok) {
        (void)remove(tmp_path);
        return false;
    }
    if (rename(tmp_path, json_path) != 0) {
        (void)remove(tmp_path);
        return false;
    }

    // 回读逐字节校验（不存在即完整、存在即逐字节一致）；失败删除正式 sidecar 绝不冒充有效报告。
    size_t back_len = 0u;
    bool read_ok = read_small_file(json_path, s_verify_buf, sizeof(s_verify_buf), &back_len);
    if (!read_ok || back_len != jlen || memcmp(s_verify_buf, s_json_buf, jlen) != 0) {
        (void)remove(json_path);
        return false;
    }
    return true;
}

static void fin_job_entry(void *arg)
{
    (void)arg;
    pwrw_test_fin_job_t *j = &s_fin_job;
    j->sidecar_written = false;
    j->op_ok = false;

    if (j->kind == JOB_KIND_CANCEL_DELETE || j->kind == JOB_KIND_CLEAN_EMPTY) {
        struct stat st;
        const bool exists = (stat(j->csv_path, &st) == 0);
        if (!exists) {
            j->op_ok = true;
        } else if (j->kind == JOB_KIND_CLEAN_EMPTY && st.st_size > 0) {
            j->op_ok = true; // 已有数据行则不删，交扫描如实显示保留
        } else {
            const int rc = remove(j->csv_path);
            struct stat st2;
            j->op_ok = (rc == 0 && stat(j->csv_path, &st2) != 0);
        }
        j->hwm_bytes = (uint32_t)uxTaskGetStackHighWaterMark(NULL) * (uint32_t)sizeof(StackType_t);
        __atomic_store_n(&j->done, 1u, __ATOMIC_RELEASE);
        return;
    }

    const bool read_ok = stream_analyze_csv(j->csv_path, j->requested_s, j->status,
                                            j->pct_start, j->pct_end, &j->report);
    // SD 写失败（sd_io）时不强求再写 sidecar；其余路径尽力写并回读校验，失败则不留下坏 .json。
    if (read_ok && j->reason != PWRW_TEST_REASON_SD_IO) {
        j->sidecar_written = write_sidecar_verified(j->json_name, j, &j->report);
    }
    j->op_ok = j->sidecar_written;
    j->hwm_bytes = (uint32_t)uxTaskGetStackHighWaterMark(NULL) * (uint32_t)sizeof(StackType_t);
    __atomic_store_n(&j->done, 1u, __ATOMIC_RELEASE);
}

static void cand_insert_top32(uint32_t seq, uint32_t cand[TEST_SCAN_CAND_MAX], size_t *n_cand)
{
    if (*n_cand < TEST_SCAN_CAND_MAX) {
        size_t pos = (*n_cand)++;
        while (pos > 0u && cand[pos - 1u] < seq) {
            cand[pos] = cand[pos - 1u];
            --pos;
        }
        cand[pos] = seq;
        return;
    }
    if (seq <= cand[TEST_SCAN_CAND_MAX - 1u]) {
        return;
    }
    size_t pos = TEST_SCAN_CAND_MAX - 1u;
    while (pos > 0u && cand[pos - 1u] < seq) {
        cand[pos] = cand[pos - 1u];
        --pos;
    }
    cand[pos] = seq;
}

static bool load_valid_report_for_seq(uint32_t seq, pwrw_test_report_slot_t *slot_out)
{
    char csv_name[24];
    char csv_path[TEST_CSV_PATH_CAP];
    if (pwrw_test_make_csv_filename(seq, csv_name, sizeof(csv_name)) != 0) {
        return false;
    }
    (void)snprintf(csv_path, sizeof(csv_path), "%s/%.24s", BOARD_SD_MOUNT_POINT, csv_name);
    struct stat st;
    if (stat(csv_path, &st) != 0 || st.st_size <= 0) {
        return false; // 同名 CSV 不存在或为空，不算完整可回看报告
    }
    if (pwrw_test_make_json_filename(seq, s_scan_json_name, sizeof(s_scan_json_name)) != 0) {
        return false;
    }
    char json_path[TEST_CSV_PATH_CAP];
    (void)snprintf(json_path, sizeof(json_path), "%s/%s", BOARD_SD_MOUNT_POINT, s_scan_json_name);

    size_t jlen = 0u;
    if (!read_small_file(json_path, s_verify_buf, sizeof(s_verify_buf), &jlen)) {
        return false;
    }
    (void)jlen;
    pwrw_test_sidecar_data_t sd;
    if (pwrw_test_parse_sidecar_json(s_verify_buf, &sd) != 0) {
        return false;
    }
    uint32_t inside_seq = 0u;
    if (pwrw_test_parse_pl_w2t_filename(sd.csv_file, &inside_seq, NULL) != 0 || inside_seq != seq) {
        return false; // sidecar 内 csvFile 序号必须与所在文件序号一致
    }

    memset(slot_out, 0, sizeof(*slot_out));
    pwrw_test_sidecar_to_report(&sd, &slot_out->report);
    slot_out->test_status = (uint8_t)sd.status;
    slot_out->reason = (uint8_t)sd.reason;
    copy_cap(slot_out->csv_name, sizeof(slot_out->csv_name), sd.csv_file);
    copy_cap(slot_out->json_name, sizeof(slot_out->json_name), s_scan_json_name);
    return true;
}

static void scan_job_entry(void *arg)
{
    (void)arg;
    pwrw_test_scan_job_t *j = &s_scan_job;
    uint32_t cand[TEST_SCAN_CAND_MAX];
    size_t n_cand = 0u;
    uint32_t top_csv = 0u;
    uint32_t top_json = 0u;
    uint32_t max_seen = 0u;
    uint32_t items = 0u;

    DIR *d = opendir(BOARD_SD_MOUNT_POINT);
    if (d != NULL) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL && items < TEST_SCAN_DIR_ITEMS_MAX) {
            ++items;
            uint32_t seq = 0u;
            bool is_json = false;
            if (pwrw_test_parse_pl_w2t_filename(ent->d_name, &seq, &is_json) != 0) {
                continue;
            }
            if (seq > max_seen) {
                max_seen = seq;
            }
            if (is_json) {
                if (seq > top_json) {
                    top_json = seq;
                }
                cand_insert_top32(seq, cand, &n_cand);
            } else {
                if (seq > top_csv) {
                    top_csv = seq;
                }
            }
        }
        closedir(d);
    }

    j->top_csv_seq = top_csv;
    j->top_json_seq = top_json;
    j->max_seen_seq = max_seen;
    j->has_last = false;
    memset(&j->last, 0, sizeof(j->last));
    for (size_t i = 0u; i < n_cand; ++i) {
        if (load_valid_report_for_seq(cand[i], &j->last)) {
            j->has_last = true;
            break; // 候选已按序号降序，第一个完整有效者即最近有效报告
        }
    }

    uint32_t best_seq = 0u;
    if (j->has_last) {
        pwrw_test_parse_pl_w2t_filename(j->last.csv_name, &best_seq, NULL);
    }
    j->last_incomplete = (top_csv > 0u && (!j->has_last || best_seq < top_csv));

    __atomic_store_n(&j->done, 1u, __ATOMIC_RELEASE);
}

// ---------------- 状态机辅助（仅 power_poll_task tick 调用） ----------------

static void fill_fields_from_report(pwrw_test_report_slot_t *dst, const pwrw_test_report_t *r,
                                    uint8_t status, uint8_t reason)
{
    memset(dst, 0, sizeof(*dst));
    dst->report = *r;
    dst->test_status = status;
    dst->reason = reason;
    copy_cap(dst->csv_name, sizeof(dst->csv_name), s_cur_csv_name);
    copy_cap(dst->json_name, sizeof(dst->json_name), s_cur_json_name);
}

static bool pick_free_seq(uint32_t *seq_out)
{
    uint32_t cand = s_next_seq_hint;
    if (cand < 1u || cand > 9999u) {
        cand = 1u;
    }
    for (uint32_t tries = 0u; tries < 9999u; ++tries) {
        char csv_n[24], json_n[24], p1[TEST_CSV_PATH_CAP], p2[TEST_CSV_PATH_CAP];
        if (pwrw_test_make_csv_filename(cand, csv_n, sizeof(csv_n)) == 0 &&
            pwrw_test_make_json_filename(cand, json_n, sizeof(json_n)) == 0) {
            (void)snprintf(p1, sizeof(p1), "%s/%.24s", BOARD_SD_MOUNT_POINT, csv_n);
            (void)snprintf(p2, sizeof(p2), "%s/%.24s", BOARD_SD_MOUNT_POINT, json_n);
            struct stat st1, st2;
            if (stat(p1, &st1) != 0 && stat(p2, &st2) != 0) {
                *seq_out = cand;
                s_next_seq_hint = cand < 9999u ? (cand + 1u) : 1u;
                return true;
            }
        }
        cand = cand < 9999u ? (cand + 1u) : 1u;
    }
    return false;
}

static void enter_stopping(uint8_t status, uint8_t reason, bool cancel_del, uint32_t now_ms)
{
    s_stop_status = status;
    s_stop_reason = reason;
    if (cancel_del) {
        s_cancel_pending = true;
    }
    s_stopping_since_ms = now_ms;
    s_w.running = false;
    s_w.finishing = true;
    s_w.remain_s = 0u;
    s_w.stage = PWRW_TEST_STAGE_STOPPING;
    // 无打印、纯原子停止标志请求；串口 pwr slog 若也在跑不会被 UI 启动（G3 互斥）。
    power_axp_pslog_request_stop_quiet();
}

static uint32_t s_cur_boot_seq;

void pwrw_test_esp_tick_1hz(uint32_t boot_seq)
{
    s_cur_boot_seq = boot_seq;
    const uint32_t now_ms = now_ms_u32();
    power_axp_status_snapshot_t pwr;
    power_axp_get_status_snapshot(&pwr);
    s_w.vbat_now_mv = pwr.vbat_mv;
    s_w.pct_now = pwr.pct_known && pwr.ui_pct <= 100u ? pwr.ui_pct : 0xFFu;

    if (!s_boot_init_done) {
        s_boot_init_done = true;
        s_w.dur_min = 10u;
        s_w.stage = PWRW_TEST_STAGE_IDLE;
        s_scan_pending = true;
    }

    // 1) 收回 worker 完成的 job 结果（acquire 配对 worker release）
    if (s_fin_inflight && __atomic_load_n(&s_fin_job.done, __ATOMIC_ACQUIRE) == 1u) {
        s_fin_inflight = false;
        if (s_fin_job.kind == JOB_KIND_CANCEL_DELETE) {
            s_w.stage = PWRW_TEST_STAGE_IDLE;
            s_w.running = false;
            s_w.finishing = false;
            if (s_fin_job.op_ok) {
                ++s_w.cancel_event_seq;
            } else {
                set_text_error("取消删除未完成：原始 CSV 已保留在 TF 卡");
            }
            s_scan_pending = true;
        } else if (s_fin_job.kind == JOB_KIND_CLEAN_EMPTY) {
            s_w.stage = PWRW_TEST_STAGE_IDLE;
            s_w.running = false;
            s_w.finishing = false;
            s_scan_pending = true;
        } else {
            fill_fields_from_report(&s_w.cur, &s_fin_job.report, s_stop_status, s_stop_reason);
            s_w.elapsed_s = s_fin_job.report.elapsed_s;
            s_w.eff_off_s = s_fin_job.report.effective_screen_off_s;
            s_w.lit_s = s_fin_job.report.screen_on_s;
            s_w.remain_s = 0u;
            s_w.stage = PWRW_TEST_STAGE_REPORT;
            s_w.running = false;
            s_w.finishing = false;
            ++s_w.report_event_seq;
            if (s_fin_job.sidecar_written) {
                s_w.last = s_w.cur;
                s_w.has_last_report = true;
                s_w.last_incomplete = false;
                (void)pwrw_test_format_slope_text(&s_w.last.report, s_w.last_slope_text,
                                                  sizeof(s_w.last_slope_text));
            } else {
                s_w.last_incomplete = true;
            }
            s_scan_pending = true;
        }
    }

    if (s_scan_inflight && __atomic_load_n(&s_scan_job.done, __ATOMIC_ACQUIRE) == 1u) {
        s_scan_inflight = false;
        s_w.last = s_scan_job.last;
        s_w.has_last_report = s_scan_job.has_last;
        s_w.last_incomplete = s_scan_job.last_incomplete;
        if (s_w.has_last_report) {
            (void)pwrw_test_format_slope_text(&s_w.last.report, s_w.last_slope_text,
                                              sizeof(s_w.last_slope_text));
        } else {
            copy_cap(s_w.last_slope_text, sizeof(s_w.last_slope_text), "--");
        }
        if (s_scan_job.max_seen_seq >= 9999u) {
            if (s_next_seq_hint > 9999u) {
                s_next_seq_hint = 1u;
            }
        } else if (s_next_seq_hint <= s_scan_job.max_seen_seq + 1u) {
            s_next_seq_hint = s_scan_job.max_seen_seq + 1u;
        }
    }

    // 2) 投递挂起的扫描任务（失败下秒重试，绝不丢扫描）
    if (s_scan_pending && !s_scan_inflight) {
        memset(&s_scan_job, 0, sizeof(s_scan_job));
        __atomic_store_n(&s_scan_job.done, 0u, __ATOMIC_RELEASE);
        if (pwrw_diag_worker_post(scan_job_entry, NULL)) {
            s_scan_inflight = true;
            s_scan_pending = false;
        }
    }

    // 3) 原子消费一次性请求
    const bool req_start = __atomic_exchange_n(&s_req_start, false, __ATOMIC_ACQ_REL);
    const bool req_finish = __atomic_exchange_n(&s_req_finish, false, __ATOMIC_ACQ_REL);
    const bool req_cancel = __atomic_exchange_n(&s_req_cancel, false, __ATOMIC_ACQ_REL);
    const uint8_t req_dur = __atomic_load_n(&s_req_dur_min, __ATOMIC_RELAXED);

    // 4) 状态机推进
    switch (s_w.stage) {
    case PWRW_TEST_STAGE_IDLE:
    case PWRW_TEST_STAGE_REPORT:
        if (!req_start || s_fin_inflight) {
            break;
        }
        {
            pwrw_test_gate_in_t gin;
            collect_gate_in(&gin, true);
            const pwrw_test_block_t blk = pwrw_test_gate_check(&gin);
            if (blk != PWRW_TEST_BLOCK_OK) {
                s_w.stage = PWRW_TEST_STAGE_IDLE;
                s_w.running = false;
                s_w.finishing = false;
                set_block_error((uint8_t)blk);
                break;
            }
            uint32_t seq = 0u;
            if (!pick_free_seq(&seq)) {
                s_w.stage = PWRW_TEST_STAGE_IDLE;
                set_text_error("存储卡可用体检序号不足，请清理旧测试文件");
                break;
            }
            char pslog_name[24];
            (void)pwrw_test_make_name(seq, pslog_name, sizeof(pslog_name));
            (void)pwrw_test_make_csv_filename(seq, s_cur_csv_name, sizeof(s_cur_csv_name));
            (void)pwrw_test_make_json_filename(seq, s_cur_json_name, sizeof(s_cur_json_name));
            (void)snprintf(s_cur_csv_path, sizeof(s_cur_csv_path), "%s/%.24s",
                           BOARD_SD_MOUNT_POINT, s_cur_csv_name);

            const uint8_t dur = pwrw_test_duration_min_valid(req_dur) ? req_dur : 10u;
            s_w.dur_min = dur;
            s_w.total_s = pwrw_test_duration_to_sec(dur);
            s_w.elapsed_s = 0u;
            s_w.remain_s = s_w.total_s;
            s_w.eff_off_s = 0u;
            s_w.lit_s = 0u;
            s_w.finishing = false;

            // 先发布 active 占用锁死导出互斥窗口，再启动 pslog（含 fopen 与任务创建）。
            s_w.stage = PWRW_TEST_STAGE_RUNNING;
            s_w.running = true;
            commit_pub();

            s_start_ms = now_ms;
            s_last_run_tick_ms = now_ms;
            s_eff_ms = 0u;
            s_lit_ms = 0u;
            s_vbus_streak = 0u;
            s_cancel_pending = false;
            s_pct_start = pwr.pct_known ? (int32_t)pwr.ui_pct : -1;
            s_stop_status = PWRW_TEST_STATUS_DONE;
            s_stop_reason = PWRW_TEST_REASON_DURATION;

            rtc_datetime_t dt;
            bool rtc_ok = false;
            rtc_pcf_clock_snapshot(&dt, &rtc_ok);
            s_start_rtc_valid = rtc_ok && rtc_datetime_valid(&dt);
            s_start_rtc_epoch = s_start_rtc_valid ? rtc_datetime_to_epoch(&dt) : -1;

#ifdef BEECORD_HAS_MED
            med_service_diag_copy_rem_prompts(&s_med_prev);
#endif
            // UI 体检绝不抑制用药提醒（suppress_med=false）。
            if (power_axp_pslog_start_ex(pslog_name, s_w.total_s, false) != 0) {
                s_w.stage = PWRW_TEST_STAGE_IDLE;
                s_w.running = false;
                s_w.finishing = false;
                // pslog 可能在任务创建失败前留下 0 字节新 CSV：仅 0 字节残留投递清理，有数据绝不删。
                memset(&s_fin_job, 0, sizeof(s_fin_job));
                s_fin_job.kind = JOB_KIND_CLEAN_EMPTY;
                copy_cap(s_fin_job.csv_path, sizeof(s_fin_job.csv_path), s_cur_csv_path);
                s_stop_status = PWRW_TEST_STATUS_ABORTED;
                s_stop_reason = PWRW_TEST_REASON_SD_IO;
                if (pwrw_diag_worker_post(fin_job_entry, NULL)) {
                    s_fin_inflight = true;
                }
                set_text_error("体检记录启动失败：无法创建记录文件或任务");
            }
        }
        break;

    case PWRW_TEST_STAGE_RUNNING:
        {
            const uint32_t total_ms = s_w.total_s * 1000u;
            const uint32_t elapsed_ms = now_ms - s_start_ms;
            s_w.elapsed_s = elapsed_ms / 1000u;
            s_w.remain_s = total_ms > elapsed_ms ? (total_ms - elapsed_ms + 999u) / 1000u : 0u;

            uint32_t dt_ms = now_ms - s_last_run_tick_ms;
            if (dt_ms == 0u || dt_ms > 2000u) {
                dt_ms = 1000u;
            }
            s_last_run_tick_ms = now_ms;
            if (screen_pwr_is_off()) {
                s_eff_ms += dt_ms;
            } else {
                s_lit_ms += dt_ms;
            }
            s_w.eff_off_s = s_eff_ms / 1000u;
            s_w.lit_s = s_lit_ms / 1000u;

            if (req_cancel) {
                enter_stopping(PWRW_TEST_STATUS_EARLY, PWRW_TEST_REASON_USER_EARLY, true, now_ms);
                break;
            }

            pwrw_test_monitor_in_t mi;
            memset(&mi, 0, sizeof(mi));
            mi.rec_busy = buzz_recorder_rec_busy_or_starting();
            if (pwr.sample_ok) {
                if (pwr.vbus_present) {
                    if (s_vbus_streak < 250u) {
                        ++s_vbus_streak;
                    }
                } else {
                    s_vbus_streak = 0u;
                }
            }
            mi.vbus_good_streak = s_vbus_streak;
            mi.pct_known = pwr.pct_known;
            mi.pct = pwr.pct_known ? pwr.ui_pct : 0xFFu;
            mi.charging = pwr.charging;
            mi.power_low_confirmed = pwr.low_pct_confirmed;
            mi.vlow_confirmed = pwr.vlow_confirmed;
            mi.fw_busy = buzz_fw_busy();
            mi.metronome_running = metro_running_now();

#ifdef BEECORD_HAS_MED
            med_diag_rem_prompts_t mp;
            med_service_diag_copy_rem_prompts(&mp);
            bool slot_order_same = (mp.count == s_med_prev.count);
            if (slot_order_same) {
                for (uint8_t i = 0u; i < mp.count && i < (uint8_t)MED_STORE_REM_MAX; ++i) {
                    if (memcmp(mp.items[i].slot_id, s_med_prev.items[i].slot_id, MED_ID_BYTES) != 0) {
                        slot_order_same = false;
                        break;
                    }
                }
            }
            uint8_t prev_cnts[MED_STORE_REM_MAX], cur_cnts[MED_STORE_REM_MAX];
            for (uint8_t i = 0u; i < MED_STORE_REM_MAX; ++i) {
                prev_cnts[i] = i < s_med_prev.count ? s_med_prev.items[i].prompt_count : 0u;
                cur_cnts[i] = i < mp.count ? mp.items[i].prompt_count : 0u;
            }
            mi.med_prompted = !slot_order_same ||
                              pwrw_test_med_prompt_detected(prev_cnts, s_med_prev.count,
                                                            cur_cnts, mp.count);
            s_med_prev = mp;
#endif

            const pwrw_test_abort_t ab = pwrw_test_abort_check(&mi);
            if (ab != PWRW_TEST_RUN) {
                switch (ab) {
                case PWRW_TEST_ABORT_MED:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_MED, false, now_ms);
                    break;
                case PWRW_TEST_ABORT_REC:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_REC, false, now_ms);
                    break;
                case PWRW_TEST_ABORT_USB:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_USB, false, now_ms);
                    break;
                case PWRW_TEST_ABORT_LOW:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_LOW, false, now_ms);
                    break;
                case PWRW_TEST_ABORT_FW:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_FW, false, now_ms);
                    break;
                case PWRW_TEST_ABORT_METRO:
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_METRO, false, now_ms);
                    break;
                default:
                    break;
                }
                break;
            }
            if (req_finish) {
                enter_stopping(PWRW_TEST_STATUS_EARLY, PWRW_TEST_REASON_USER_EARLY, false, now_ms);
                break;
            }
            if (!power_axp_pslog_running()) {
                // pslog 已自行结束（自然到时 / IO 错误 / 外部串口停止）：直接进 STOPPING 收尾。
                const power_axp_pslog_stop_reason_t sr = power_axp_pslog_stop_reason();
                if (sr == POWER_AXP_PSLOG_STOP_IO_ERROR) {
                    enter_stopping(PWRW_TEST_STATUS_ABORTED, PWRW_TEST_REASON_SD_IO, false, now_ms);
                } else if (sr == POWER_AXP_PSLOG_STOP_DURATION) {
                    enter_stopping(PWRW_TEST_STATUS_DONE, PWRW_TEST_REASON_DURATION, false, now_ms);
                } else {
                    enter_stopping(PWRW_TEST_STATUS_EARLY, PWRW_TEST_REASON_USER_EARLY, false, now_ms);
                }
                break;
            }
        }
        break;

    case PWRW_TEST_STAGE_STOPPING:
        if (req_cancel && !s_fin_inflight) {
            s_cancel_pending = true;
        }
        if (!power_axp_pslog_running() && !s_fin_inflight) {
            const power_axp_pslog_stop_reason_t sr = power_axp_pslog_stop_reason();
            if (sr == POWER_AXP_PSLOG_STOP_IO_ERROR && !s_cancel_pending) {
                s_stop_status = PWRW_TEST_STATUS_ABORTED;
                s_stop_reason = PWRW_TEST_REASON_SD_IO;
            }
            const uint8_t kind = s_cancel_pending ? JOB_KIND_CANCEL_DELETE : JOB_KIND_FINALIZE;
            memset(&s_fin_job, 0, sizeof(s_fin_job));
            s_fin_job.kind = kind;
            copy_cap(s_fin_job.csv_path, sizeof(s_fin_job.csv_path), s_cur_csv_path);
            copy_cap(s_fin_job.csv_name, sizeof(s_fin_job.csv_name), s_cur_csv_name);
            copy_cap(s_fin_job.json_name, sizeof(s_fin_job.json_name), s_cur_json_name);
            s_fin_job.requested_s = s_w.total_s;
            s_fin_job.pct_start = s_pct_start;
            s_fin_job.pct_end = (pwr.pct_known && pwr.ui_pct <= 100u) ? (int32_t)pwr.ui_pct : -1;
            s_fin_job.status = s_stop_status;
            s_fin_job.reason = s_stop_reason;
            s_fin_job.start_rtc_epoch = s_start_rtc_epoch;
            s_fin_job.start_rtc_valid = s_start_rtc_valid;
            s_fin_job.boot_seq = s_cur_boot_seq;
            __atomic_store_n(&s_fin_job.done, 0u, __ATOMIC_RELEASE);
            if (pwrw_diag_worker_post(fin_job_entry, NULL)) {
                s_fin_inflight = true;
                s_w.finishing = true;
                if (!s_cancel_pending) {
                    s_w.stage = PWRW_TEST_STAGE_FINALIZING;
                }
            } else if ((uint32_t)(now_ms - s_stopping_since_ms) >= TEST_JOB_POST_TIMEOUT_MS) {
                s_w.stage = PWRW_TEST_STAGE_IDLE;
                s_w.running = false;
                s_w.finishing = false;
                set_text_error("体检收尾投递超时，原始 CSV 已保留在 TF 卡");
                s_scan_pending = true;
            }
        } else if (power_axp_pslog_running() &&
                   (uint32_t)(now_ms - s_stopping_since_ms) >= TEST_STOP_TIMEOUT_MS) {
            // 2.5s 未确认退出：不强删正在写的文件、不强杀任务、不并发读 CSV。
            s_w.stage = PWRW_TEST_STAGE_IDLE;
            s_w.running = false;
            s_w.finishing = false;
            set_text_error("测试停止确认超时，原始 CSV 已保留在 TF 卡");
            s_scan_pending = true;
        }
        break;

    case PWRW_TEST_STAGE_FINALIZING:
        // worker 单实例 finalize 完成后由上方 done 分支统一推进；绝不超时强清 inflight 防缓冲重用并发。
        break;

    default:
        s_w.stage = PWRW_TEST_STAGE_IDLE;
        s_w.running = false;
        s_w.finishing = false;
        break;
    }

    commit_pub();
}

#ifndef ESP_PLATFORM
void pwrw_test_esp_reset_for_test(void)
{
    s_w.stage = PWRW_TEST_STAGE_IDLE;
    memset(&s_w, 0, sizeof(s_w));
    s_w.dur_min = 10u;
    portENTER_CRITICAL(&s_pub_mux);
    memset(&s_pub, 0, sizeof(s_pub));
    s_pub.dur_min = 10u;
    portEXIT_CRITICAL(&s_pub_mux);

    __atomic_store_n(&s_req_start, false, __ATOMIC_RELAXED);
    __atomic_store_n(&s_req_dur_min, 10u, __ATOMIC_RELAXED);
    __atomic_store_n(&s_req_finish, false, __ATOMIC_RELAXED);
    __atomic_store_n(&s_req_cancel, false, __ATOMIC_RELAXED);

    memset(&s_fin_job, 0, sizeof(s_fin_job));
    memset(&s_scan_job, 0, sizeof(s_scan_job));
    s_boot_init_done = false;
    s_next_seq_hint = 1u;
    s_cur_csv_path[0] = '\0';
    s_cur_csv_name[0] = '\0';
    s_cur_json_name[0] = '\0';
    s_start_ms = 0u;
    s_last_run_tick_ms = 0u;
    s_eff_ms = 0u;
    s_lit_ms = 0u;
    s_vbus_streak = 0u;
    s_pct_start = -1;
    s_start_rtc_epoch = -1;
    s_start_rtc_valid = false;
    s_stopping_since_ms = 0u;
    s_stop_status = PWRW_TEST_STATUS_DONE;
    s_stop_reason = PWRW_TEST_REASON_DURATION;
    s_cancel_pending = false;
    s_fin_inflight = false;
    s_scan_inflight = false;
    s_scan_pending = false;
}
#endif
