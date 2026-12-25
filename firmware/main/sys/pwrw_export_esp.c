#include "pwrw_export_esp.h"

#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sdkconfig.h"
#include "board.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_core_dump.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

#include "audio/buzz_audio.h"
#include "audio/buzz_recorder.h"
#include "ble/buzz_ble.h"
#include "ble/buzz_cmds.h"
#include "ble/buzz_dl.h"
#include "ota/buzz_fw.h"
#include "ota/fw_update.h"
#include "storage/buzz_sdcard.h"
#include "sys/beep.h"
#include "sys/beep_play.h"
#include "sys/diag_esp.h"
#include "sys/diag_history.h"
#include "sys/diag_power.h"
#include "sys/lpm_service.h"
#include "sys/power_axp.h"
#include "sys/power_guard.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "sys/settings.h"
#include "sys/pwrw_log_ring.h"
#include "sys/pwrw_log_ring_esp.h"
#include "ui/device_model.h"
#include "ui/screen_pwr.h"
#include "ui/touch_indev.h"

#include "fw_version.h"
#ifdef BEECORD_HAS_MED
#include "med/med_service.h"
#endif
#include "sys/pwrw_bridge_esp.h"
#include "sys/pwrw_test_esp.h"

static const char *TAG = "pwrw_exp";

#define EXPORT_IO_CHUNK 4096u
#define EXPORT_FMT_BUF_SIZE 1024u
#define EXPORT_ESC_BUF_SIZE 2048u
#define EXPORT_MANIFEST_BUF_SIZE 16384u
#define EXPORT_TASKS_MAX 48u
#define EXPORT_ROOT_FILES_MAX 512u
#define EXPORT_FIELD_ERR_MAX 24u
#define EXPORT_JOB_SCRATCH_BYTES (96u * 1024u)
#define EXPORT_WORKER_STACK_BYTES 8192u
#define EXPORT_STALL_THRESHOLD_MS 60000u

#ifndef APP_ELF_SHA256_SZ
#define APP_ELF_SHA256_SZ 10u
#endif

typedef struct {
    uint8_t kind; // 0=全量导出任务（受 s_state/s_cancel_req 控制），1=通用回调任务（fn/arg）
    bool redact_names;
    void (*fn)(void *);
    void *arg;
} pwrw_export_job_t;

static volatile int s_state = PWRW_EXPORT_ST_IDLE;
static volatile bool s_cancel_req;
static volatile bool s_rec_preempt;
static volatile uint32_t s_last_progress_ms;

static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;
static pwrw_export_status_t s_st;

static QueueHandle_t s_worker_q;
static volatile int s_worker_init_state; // 0=未建 1=创建中 2=就绪

static void diag_worker_main(void *arg);
static bool ensure_worker_started(void);

static uint32_t now_ms_u32(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void touch_progress(void)
{
    __atomic_store_n(&s_last_progress_ms, now_ms_u32(), __ATOMIC_RELAXED);
}

static void set_state_both(int st)
{
    __atomic_store_n(&s_state, st, __ATOMIC_RELEASE);
    portENTER_CRITICAL(&s_status_mux);
    s_st.state = st;
    portEXIT_CRITICAL(&s_status_mux);
}

static void update_st_fields_locked(const pwrw_export_status_t *in)
{
    portENTER_CRITICAL(&s_status_mux);
    s_st = *in;
    portEXIT_CRITICAL(&s_status_mux);
}

static int export_abort_kind_now(void)
{
    if (__atomic_load_n(&s_rec_preempt, __ATOMIC_RELAXED) ||
        buzz_recorder_rec_busy_or_starting()) {
        return 2;
    }
    if (__atomic_load_n(&s_cancel_req, __ATOMIC_RELAXED)) {
        return 1;
    }
    return 0;
}

bool pwrw_export_is_running(void)
{
    const int st = __atomic_load_n(&s_state, __ATOMIC_ACQUIRE);
    return st == PWRW_EXPORT_ST_QUEUED || st == PWRW_EXPORT_ST_RUNNING;
}

const char *pwrw_export_state_name(int state)
{
    static const char *const names[] = {
        "idle", "queued", "running", "done", "partial", "error", "cancelled", "aborted_rec",
    };
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}

void pwrw_export_esp_get_status(pwrw_export_status_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_status_mux);
    *out = s_st;
    portEXIT_CRITICAL(&s_status_mux);
    out->state = __atomic_load_n(&s_state, __ATOMIC_RELAXED);
    out->last_progress_ms = __atomic_load_n(&s_last_progress_ms, __ATOMIC_RELAXED);
    const uint32_t now_ms = now_ms_u32();
    if (out->state == PWRW_EXPORT_ST_QUEUED || out->state == PWRW_EXPORT_ST_RUNNING) {
        out->duration_ms = (uint32_t)(now_ms - out->start_uptime_ms);
        out->stall_ms = out->last_progress_ms != 0u ? (uint32_t)(now_ms - out->last_progress_ms)
                                                    : (uint32_t)(now_ms - out->start_uptime_ms);
        out->stalled = out->stall_ms > EXPORT_STALL_THRESHOLD_MS;
    } else {
        out->stalled = false;
        out->stall_ms = 0u;
    }
}

void pwrw_export_esp_tick_1hz(void)
{
    // 首次电源 tick 预热常驻 worker，后续 LVGL 点击请求无需创建任务；stalled 在 get_status 动态计算。
    if (__atomic_load_n(&s_worker_init_state, __ATOMIC_RELAXED) == 0) {
        (void)ensure_worker_started();
    }
}

static void collect_gate_in(pwrw_export_gate_in_t *in, bool check_fat_space)
{
    memset(in, 0, sizeof(*in));
    in->sd_mounted = buzz_sdcard_mounted();
    in->format_busy = buzz_cmds_storage_formatting();
    in->rec_busy = buzz_recorder_rec_busy_or_starting();
    in->ota_busy = buzz_fw_busy();
    in->dl_busy = buzz_dl_busy();
    in->pslog_running = power_axp_pslog_running() || pwrw_test_esp_is_active();
    in->export_running = pwrw_export_is_running();
    in->sd_free_bytes = PWRW_EXPORT_MIN_FREE_BYTES; // 快速门禁默认空间不拦；由 worker FAT 实测复核
    if (check_fat_space && in->sd_mounted && !in->format_busy) {
        uint64_t total_b = 0u, free_b = 0u;
        if (esp_vfs_fat_info(BOARD_SD_MOUNT_POINT, &total_b, &free_b) == ESP_OK) {
            in->sd_free_bytes = free_b;
        } else {
            in->sd_free_bytes = 0u;
        }
    }
}

pwrw_export_gate_t pwrw_export_check_gate_now(void)
{
    pwrw_export_gate_in_t in;
    collect_gate_in(&in, false);
    return pwrw_export_gate_check(&in);
}

static bool ensure_worker_started(void)
{
    if (__atomic_load_n(&s_worker_init_state, __ATOMIC_ACQUIRE) == 2) {
        return true;
    }
    int expected = 0;
    if (__atomic_compare_exchange_n(&s_worker_init_state, &expected, 1, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
        QueueHandle_t q = xQueueCreate(4u, sizeof(pwrw_export_job_t));
        if (q == NULL) {
            __atomic_store_n(&s_worker_init_state, 0, __ATOMIC_RELEASE);
            return false;
        }
        s_worker_q = q;
        const BaseType_t ok = xTaskCreateWithCaps(diag_worker_main, "diag_worker",
                                                  EXPORT_WORKER_STACK_BYTES, NULL,
                                                  tskIDLE_PRIORITY + 1u, NULL,
                                                  MALLOC_CAP_INTERNAL);
        if (ok != pdPASS) {
            vQueueDelete(q);
            s_worker_q = NULL;
            __atomic_store_n(&s_worker_init_state, 0, __ATOMIC_RELEASE);
            return false;
        }
        __atomic_store_n(&s_worker_init_state, 2, __ATOMIC_RELEASE);
        return true;
    }
    for (int i = 0; i < 200; ++i) {
        const int st = __atomic_load_n(&s_worker_init_state, __ATOMIC_ACQUIRE);
        if (st != 1) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return __atomic_load_n(&s_worker_init_state, __ATOMIC_ACQUIRE) == 2;
}

pwrw_export_gate_t pwrw_export_request_start(bool redact_names)
{
    pwrw_export_gate_t gate = pwrw_export_check_gate_now();
    if (gate != PWRW_EXPORT_GATE_OK) {
        portENTER_CRITICAL(&s_status_mux);
        s_st.block_gate = gate;
        portEXIT_CRITICAL(&s_status_mux);
        return gate;
    }
    if (!ensure_worker_started() || s_worker_q == NULL) {
        portENTER_CRITICAL(&s_status_mux);
        s_st.last_error = ESP_ERR_NO_MEM;
        s_st.block_gate = PWRW_EXPORT_GATE_EXPORT_RUNNING;
        portEXIT_CRITICAL(&s_status_mux);
        return PWRW_EXPORT_GATE_EXPORT_RUNNING;
    }

    int cur = __atomic_load_n(&s_state, __ATOMIC_ACQUIRE);
    for (;;) {
        if (cur == PWRW_EXPORT_ST_QUEUED || cur == PWRW_EXPORT_ST_RUNNING) {
            portENTER_CRITICAL(&s_status_mux);
            s_st.block_gate = PWRW_EXPORT_GATE_EXPORT_RUNNING;
            portEXIT_CRITICAL(&s_status_mux);
            return PWRW_EXPORT_GATE_EXPORT_RUNNING;
        }
        if (__atomic_compare_exchange_n(&s_state, &cur, PWRW_EXPORT_ST_QUEUED, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            break;
        }
    }

    __atomic_store_n(&s_cancel_req, false, __ATOMIC_RELAXED);
    __atomic_store_n(&s_rec_preempt, false, __ATOMIC_RELAXED);
    const uint32_t now_ms = now_ms_u32();
    __atomic_store_n(&s_last_progress_ms, now_ms, __ATOMIC_RELAXED);

    portENTER_CRITICAL(&s_status_mux);
    pwrw_export_status_t prev_hwm_st = s_st;
    portEXIT_CRITICAL(&s_status_mux);

    pwrw_export_status_t ns;
    memset(&ns, 0, sizeof(ns));
    ns.state = PWRW_EXPORT_ST_QUEUED;
    ns.block_gate = PWRW_EXPORT_GATE_OK;
    ns.files_done = 0u;
    ns.files_total = PWRW_EXPORT_FIXED_DATA_COUNT + 1u;
    ns.files_succeeded_data = 0u;
    ns.files_expected_data = PWRW_EXPORT_FIXED_DATA_COUNT;
    ns.manifest_written = false;
    ns.redact_names = redact_names;
    ns.start_uptime_ms = now_ms;
    ns.last_progress_ms = now_ms;
    ns.worker_stack_hwm_bytes = prev_hwm_st.worker_stack_hwm_bytes;
    update_st_fields_locked(&ns);

    pwrw_export_job_t job = {
        .kind = 0u, .redact_names = redact_names, .fn = NULL, .arg = NULL,
    };
    if (xQueueSend(s_worker_q, &job, 0u) != pdTRUE) {
        set_state_both(PWRW_EXPORT_ST_ERROR);
        portENTER_CRITICAL(&s_status_mux);
        s_st.last_error = ESP_FAIL;
        portEXIT_CRITICAL(&s_status_mux);
        return PWRW_EXPORT_GATE_EXPORT_RUNNING;
    }
    return PWRW_EXPORT_GATE_OK;
}

bool pwrw_diag_worker_post(void (*fn)(void *), void *arg)
{
    if (fn == NULL || !ensure_worker_started() || s_worker_q == NULL) {
        return false;
    }
    pwrw_export_job_t job = {
        .kind = 1u, .redact_names = false, .fn = fn, .arg = arg,
    };
    return xQueueSend(s_worker_q, &job, 0u) == pdTRUE;
}

void pwrw_export_request_cancel(void)
{
    // 只置取消原子水位：QUEUED 项由 worker 出队后立即收尾并释放队列槽位；
    // RUNNING 项在下一个 4KB/文件边界退出；不在调用方直接改 QUEUED 状态以免留下占满队列的陈旧 token。
    __atomic_store_n(&s_cancel_req, true, __ATOMIC_RELEASE);
}

void pwrw_export_notify_recording_start(void)
{
    __atomic_store_n(&s_rec_preempt, true, __ATOMIC_RELEASE);
}

// ---------------- 写卡与 CRC 回读辅助 ----------------

typedef struct {
    FILE *f;
    char path[160];
    uint32_t crc_state;
    uint32_t bytes;
    bool io_failed;
    int32_t err_code;
    bool aborted;
    int abort_kind;
    uint8_t *io_buf;
    char *fmt_buf;
    char *esc;
} exp_writer_t;

static void exp_open(exp_writer_t *ew, const char *dir_path, const char *file_name)
{
    memset(ew->path, 0, sizeof(ew->path));
    snprintf(ew->path, sizeof(ew->path), "%s/%s", dir_path, file_name);
    ew->f = NULL;
    ew->crc_state = pwrw_crc32_begin();
    ew->bytes = 0u;
    ew->io_failed = false;
    ew->err_code = 0;
    ew->aborted = false;
    ew->abort_kind = 0;
    const int ak = export_abort_kind_now();
    if (ak != 0) {
        ew->aborted = true;
        ew->abort_kind = ak;
        return;
    }
    ew->f = fopen(ew->path, "wb");
    if (ew->f == NULL) {
        ew->io_failed = true;
        ew->err_code = errno != 0 ? errno : (int32_t)ESP_FAIL;
        return;
    }
    touch_progress();
}

static bool exp_write(exp_writer_t *ew, const void *data, size_t len)
{
    if (ew->io_failed || ew->aborted) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    const uint8_t *p = (const uint8_t *)data;
    size_t off = 0u;
    while (off < len) {
        const int ak = export_abort_kind_now();
        if (ak != 0) {
            ew->aborted = true;
            ew->abort_kind = ak;
            return false;
        }
        size_t chunk = len - off;
        if (chunk > EXPORT_IO_CHUNK) {
            chunk = EXPORT_IO_CHUNK;
        }
        if (ew->f == NULL || fwrite(p + off, 1u, chunk, ew->f) != chunk) {
            ew->io_failed = true;
            ew->err_code = errno != 0 ? errno : (int32_t)ESP_FAIL;
            return false;
        }
        ew->crc_state = pwrw_crc32_update(ew->crc_state, p + off, chunk);
        ew->bytes += (uint32_t)chunk;
        off += chunk;
        touch_progress();
    }
    return true;
}

#define exp_raw(ew_, lit_) exp_write((ew_), (lit_), sizeof(lit_) - 1u)

static bool exp_printf(exp_writer_t *ew, const char *fmt, ...)
{
    if (ew->io_failed || ew->aborted) {
        return false;
    }
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(ew->fmt_buf, EXPORT_FMT_BUF_SIZE, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= EXPORT_FMT_BUF_SIZE) {
        ew->io_failed = true;
        ew->err_code = (int32_t)ESP_ERR_INVALID_SIZE;
        return false;
    }
    return exp_write(ew, ew->fmt_buf, (size_t)n);
}

static bool exp_json_str(exp_writer_t *ew, const char *s)
{
    if (!exp_raw(ew, "\"")) {
        return false;
    }
    if (s != NULL) {
        const int en = pwrw_json_escape(ew->esc, EXPORT_ESC_BUF_SIZE, s);
        if (en < 0) {
            return exp_raw(ew, "\"");
        }
        if (!exp_write(ew, ew->esc, (size_t)en)) {
            return false;
        }
    }
    return exp_raw(ew, "\"");
}

static bool exp_json_str_or_null(exp_writer_t *ew, const char *s, bool is_null)
{
    if (is_null) {
        return exp_raw(ew, "null");
    }
    return exp_json_str(ew, s);
}

static bool exp_hex_body(exp_writer_t *ew, const uint8_t *b, size_t n)
{
    static const char hd[] = "0123456789ABCDEF";
    char hx[16];
    size_t i = 0u;
    while (i < n) {
        const size_t k = (n - i) > 8u ? 8u : (n - i);
        for (size_t j = 0u; j < k; ++j) {
            hx[2u * j] = hd[b[i + j] >> 4];
            hx[2u * j + 1u] = hd[b[i + j] & 0x0Fu];
        }
        if (!exp_write(ew, hx, 2u * k)) {
            return false;
        }
        i += k;
    }
    return true;
}

static bool exp_hex_str(exp_writer_t *ew, const uint8_t *b, size_t n)
{
    return exp_raw(ew, "\"") && exp_hex_body(ew, b, n) && exp_raw(ew, "\"");
}

// 写完一个文件（或打开/写失败收尾）：返回 true 表示导出任务继续后续文件；false 表示任务被抢占/取消须立即退出。
static bool exp_finish_and_verify(exp_writer_t *ew, pwrw_manifest_file_t *mf)
{
    if (ew->f == NULL) {
        mf->ok = false;
        mf->bytes = ew->bytes;
        mf->crc32 = pwrw_crc32_end(ew->crc_state);
        mf->error_code = ew->aborted ? -ew->abort_kind
                                     : (ew->err_code != 0 ? ew->err_code : (int32_t)EIO);
        return !ew->aborted;
    }
    bool ok_io = !ew->io_failed;
    if (ew->aborted) {
        (void)fclose(ew->f);
        ew->f = NULL;
        mf->ok = false;
        mf->bytes = ew->bytes;
        mf->crc32 = pwrw_crc32_end(ew->crc_state);
        mf->error_code = -ew->abort_kind;
        return false;
    }
    if (fflush(ew->f) != 0) {
        ok_io = false;
        if (ew->err_code == 0) {
            ew->err_code = errno != 0 ? errno : (int32_t)EIO;
        }
    }
    if (fsync(fileno(ew->f)) != 0) {
        ok_io = false;
        if (ew->err_code == 0) {
            ew->err_code = errno != 0 ? errno : (int32_t)EIO;
        }
    }
    if (fclose(ew->f) != 0) {
        ok_io = false;
        if (ew->err_code == 0) {
            ew->err_code = errno != 0 ? errno : (int32_t)EIO;
        }
    }
    ew->f = NULL;
    touch_progress();

    const uint32_t w_crc = pwrw_crc32_end(ew->crc_state);
    mf->bytes = ew->bytes;
    mf->crc32 = w_crc;
    if (!ok_io) {
        mf->ok = false;
        mf->error_code = ew->err_code != 0 ? ew->err_code : (int32_t)EIO;
        return true;
    }

    FILE *rb = fopen(ew->path, "rb");
    if (rb == NULL) {
        mf->ok = false;
        mf->error_code = errno != 0 ? errno : (int32_t)EIO;
        return true;
    }
    uint32_t rb_state = pwrw_crc32_begin();
    uint32_t rb_bytes = 0u;
    bool rb_err = false;
    for (;;) {
        const int ak = export_abort_kind_now();
        if (ak != 0) {
            ew->aborted = true;
            ew->abort_kind = ak;
            break;
        }
        const size_t n = fread(ew->io_buf, 1u, EXPORT_IO_CHUNK, rb);
        if (n == 0u) {
            break;
        }
        rb_state = pwrw_crc32_update(rb_state, ew->io_buf, n);
        rb_bytes += (uint32_t)n;
        touch_progress();
    }
    if (ferror(rb)) {
        rb_err = true;
    }
    (void)fclose(rb);
    if (ew->aborted) {
        mf->ok = false;
        mf->bytes = ew->bytes;
        mf->crc32 = w_crc;
        mf->error_code = -ew->abort_kind;
        return false;
    }
    const uint32_t r_crc = pwrw_crc32_end(rb_state);
    const bool match = !rb_err && rb_bytes == ew->bytes && r_crc == w_crc;
    mf->ok = match;
    mf->bytes = rb_bytes;
    mf->crc32 = r_crc;
    mf->error_code = match ? 0 : (rb_err ? (int32_t)EIO : (int32_t)ESP_ERR_INVALID_CRC);
    touch_progress();
    return true;
}

static void sync_progress_counts(const pwrw_manifest_file_t *mf, uint32_t data_count,
                                 bool manifest_done)
{
    uint32_t ok_data = 0u;
    uint32_t total_b = 0u;
    const pwrw_manifest_file_t *first_bad = NULL;
    for (uint32_t i = 0u; i < data_count; ++i) {
        if (mf[i].ok) {
            ++ok_data;
            total_b += mf[i].bytes;
        } else if (first_bad == NULL) {
            first_bad = &mf[i];
        }
    }
    portENTER_CRITICAL(&s_status_mux);
    s_st.files_succeeded_data = ok_data;
    s_st.files_done = ok_data + (manifest_done ? 1u : 0u);
    s_st.total_bytes = total_b;
    s_st.progress_pct = s_st.files_total > 0u
                            ? (s_st.files_done * 100u) / s_st.files_total
                            : 0u;
    if (s_st.progress_pct > 100u) {
        s_st.progress_pct = 100u;
    }
    if (first_bad != NULL) {
        size_t n = 0u;
        const char *src = first_bad->name != NULL ? first_bad->name : "";
        while (n + 1u < sizeof(s_st.failed_file) && src[n] != '\0') {
            s_st.failed_file[n] = src[n];
            ++n;
        }
        s_st.failed_file[n] = '\0';
        (void)snprintf(s_st.fail_reason, sizeof(s_st.fail_reason), "error %" PRId32,
                       first_bad->error_code);
    } else {
        s_st.failed_file[0] = '\0';
        s_st.fail_reason[0] = '\0';
    }
    portEXIT_CRITICAL(&s_status_mux);
}

static void record_field_error(pwrw_manifest_field_err_t *arr, uint32_t *count,
                               const char *section, int32_t err_code)
{
    if (*count >= EXPORT_FIELD_ERR_MAX) {
        return;
    }
    arr[*count].section = section;
    arr[*count].error_code = err_code;
    (*count)++;
}

// ---------------- core dump 分区布局解析（输出纯 ELF 镜像字节） ----------------

typedef struct {
    bool plan_export;       // 计划导出 core_dump.elf（ABSENT 为 false）
    bool core_err;          // 本应有但校验/读取失败
    int32_t error_code;
    const esp_partition_t *part;
    uint32_t elf_off;
    uint32_t elf_len;
    char task[24];
    uint32_t pc;
    uint32_t exc_cause;
    char panic_reason[160];
    char app_sha[APP_ELF_SHA256_SZ + 4u];
} core_plan_info_t;

static uint32_t le_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void copy_bounded(char *dst, size_t cap, const char *src)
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

static void probe_core_dump(core_plan_info_t *ci)
{
    memset(ci, 0, sizeof(*ci));
    ci->error_code = 0;
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                           ESP_PARTITION_SUBTYPE_DATA_COREDUMP,
                                                           NULL);
    if (part == NULL) {
        return; // ABSENT
    }
    ci->part = part;
    uint8_t hdr[24];
    memset(hdr, 0xFF, sizeof(hdr));
    if (esp_partition_read(part, 0u, hdr, sizeof(hdr)) != ESP_OK) {
        ci->core_err = true;
        ci->error_code = (int32_t)ESP_FAIL;
        return;
    }
    const uint32_t tot_len = le_u32(&hdr[0]);
    const uint32_t dump_ver = le_u32(&hdr[4]) & 0xFFFFu;
    if (tot_len == 0xFFFFFFFFu || tot_len == 0u) {
        return; // 擦除空白分区：正常无转储
    }

    uint32_t hdr_sz = 0u, ck_sz = 0u;
    switch (dump_ver) {
    case 0x0102u: hdr_sz = 24u; ck_sz = 4u; break;  // ELF_CRC32_V2_1
    case 0x0100u: hdr_sz = 20u; ck_sz = 4u; break;  // ELF_CRC32_V2
    case 0x0103u: hdr_sz = 24u; ck_sz = 32u; break; // ELF_SHA256_V2_1
    case 0x0101u: hdr_sz = 20u; ck_sz = 32u; break; // ELF_SHA256_V2
    case 0x0104u: hdr_sz = 12u; ck_sz = 32u; break; // ELF_SHA256_V2_2
    default: break;
    }
    if (hdr_sz == 0u || tot_len > part->size || tot_len <= hdr_sz + ck_sz + 52u) {
        ci->core_err = true;
        ci->error_code = (int32_t)ESP_ERR_INVALID_SIZE;
        return;
    }
    const esp_err_t chk = esp_core_dump_image_check();
    if (chk != ESP_OK) {
        ci->core_err = true;
        ci->error_code = (int32_t)chk;
        return;
    }
    size_t img_addr = 0u, img_size = 0u;
    if (esp_core_dump_image_get(&img_addr, &img_size) != ESP_OK || img_size == 0u) {
        ci->core_err = true;
        ci->error_code = (int32_t)ESP_FAIL;
        return;
    }
    ci->elf_off = hdr_sz;
    ci->elf_len = tot_len - hdr_sz - ck_sz;

    uint8_t magic[4] = { 0 };
    if (esp_partition_read(part, ci->elf_off, magic, sizeof(magic)) != ESP_OK ||
        magic[0] != 0x7Fu || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
        ci->core_err = true;
        ci->error_code = (int32_t)ESP_ERR_INVALID_RESPONSE;
        return;
    }
    esp_core_dump_summary_t summary;
    if (esp_core_dump_get_summary(&summary) == ESP_OK) {
        summary.exc_task[sizeof(summary.exc_task) - 1u] = '\0';
        summary.app_elf_sha256[APP_ELF_SHA256_SZ - 1u] = '\0';
        copy_bounded(ci->task, sizeof(ci->task), summary.exc_task);
        copy_bounded(ci->app_sha, sizeof(ci->app_sha), (const char *)summary.app_elf_sha256);
        ci->pc = summary.exc_pc;
        ci->exc_cause = summary.ex_info.exc_cause;
    }
    (void)esp_core_dump_get_panic_reason(ci->panic_reason, sizeof(ci->panic_reason));
    ci->plan_export = true;
#else
    (void)le_u32;
#endif
}

// ---------------- 导出任务共享上下文（内存全部来自单次 PSRAM scratch carve） ----------------

typedef struct {
    exp_writer_t ew;
    char *manifest_buf;
    pwrw_manifest_file_t mf[PWRW_EXPORT_FIXED_DATA_COUNT + 1u];
    pwrw_manifest_field_err_t field_errs[EXPORT_FIELD_ERR_MAX];
    uint32_t field_err_count;

    char dir_name[56];
    char dir_path[96];
    char created_rtc[32];
    bool rtc_valid;
    int64_t created_epoch_s;
    bool time_synced;
    bool redact;

    pwrw_bridge_snapshot_t *bs;
    diag_boot_record_t *boot_arr;
    uint32_t boot_count;
    uint32_t boot_next_seq;
    diag_esp_power_slot_snap_t *pwr_slots;
    diag_esp_store_stats_t pwr_store;

#ifdef BEECORD_HAS_MED
    med_service_diag_snapshot_t *med_snap;
#endif
    device_snapshot_t *dm_snap;
    TaskStatus_t *task_arr;
    screen_lvgl_lp_trace_item_t *lp_trace;
    buzz_audio_mic_event_t *mic_ev;

    pwrw_log_ring_esp_snap_t log_snap;
    uint32_t log_exported_ring_bytes;

    core_plan_info_t core;
    pwrw_core_status_t core_final_status;
} job_env_t;

static EXT_RAM_BSS_ATTR job_env_t s_env;

static const char *reset_name_str(uint8_t reason)
{
    static const char *const names[] = {
        "UNKNOWN", "POWERON", "EXT", "SW", "PANIC", "INT_WDT", "TASK_WDT", "WDT",
        "DEEPSLEEP", "BROWNOUT", "SDIO", "USB", "JTAG", "EFUSE", "PWR_GLITCH", "CPU_LOCKUP",
    };
    return reason < sizeof(names) / sizeof(names[0]) ? names[reason] : "UNKNOWN";
}

static const char *diag_slot_str(uint8_t slot)
{
    static const char *const names[] = {"unknown", "factory", "ota_0", "ota_1"};
    return slot < sizeof(names) / sizeof(names[0]) ? names[slot] : "unknown";
}

static const char *diag_board_str(uint8_t board)
{
    static const char *const names[] = {"unknown", "2.06", "2.16"};
    return board < sizeof(names) / sizeof(names[0]) ? names[board] : "unknown";
}

static bool boot_local_str(const diag_boot_record_t *r, char out[32])
{
    rtc_datetime_t dt;
    if (r->rtc_local_epoch_s < 0 || !rtc_epoch_to_datetime(r->rtc_local_epoch_s, &dt)) {
        return false;
    }
    snprintf(out, 32, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
             (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    return true;
}

static bool sample_local_str(const diag_power_sample_t *s, char out[32])
{
    if ((s->flags & DIAG_POWER_FLAG_RTC_VALID) == 0u || s->rtc_local_epoch_s < 0) {
        return false;
    }
    rtc_datetime_t dt;
    if (!rtc_epoch_to_datetime(s->rtc_local_epoch_s, &dt)) {
        return false;
    }
    snprintf(out, 32, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
             (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    return true;
}

static const char *save_reason_str(uint8_t reason)
{
    static const char *const names[] = {
        "periodic", "manual", "state", "error", "voltage", "temperature", "lowvolt", "repair",
    };
    return reason < sizeof(names) / sizeof(names[0]) ? names[reason] : "unknown";
}

static const char *review_kind_str(pwrw_review_class_t cls)
{
    switch (cls) {
    case PWRW_REVIEW_NORMAL: return "normal";
    case PWRW_REVIEW_SW_RESET: return "sw_reset";
    case PWRW_REVIEW_LOSS: return "loss";
    case PWRW_REVIEW_LOWVOLT: return "lowvolt";
    case PWRW_REVIEW_PANIC: return "panic";
    case PWRW_REVIEW_USB: return "usb";
    default: return "unknown";
    }
}

static const char *supply_mode_str(pwrw_supply_mode_t m)
{
    switch (m) {
    case PWRW_SUPPLY_CHARGING: return "charging";
    case PWRW_SUPPLY_USB_FULL: return "usb_full";
    case PWRW_SUPPLY_USB_IDLE: return "usb_idle";
    default: return "battery";
    }
}

static const char *health_str(pwrw_health_t h)
{
    switch (h) {
    case PWRW_HEALTH_RECOVERED: return "recovered";
    case PWRW_HEALTH_FAIL: return "fail";
    case PWRW_HEALTH_UNKNOWN: return "unknown";
    default: return "ok";
    }
}

// ---------------- 文件 1：boot_history.jsonl ----------------

static void write_boot_record_jsonl(job_env_t *env, const diag_boot_record_t *r)
{
    exp_writer_t *ew = &env->ew;
    char local[32];
    const bool has_local = boot_local_str(r, local);
    (void)exp_printf(ew, "{\"type\":\"boot\",\"seq\":%" PRIu32 ",\"resetReason\":%u,"
                         "\"resetName\":\"%s\",\"pmicOn\":%u,\"pmicOff\":%u,\"slot\":\"%s\","
                         "\"firmware\":\"%s\",\"build\":%" PRIu32 ",\"board\":\"%s\","
                         "\"rtcValid\":%s,\"rtcLocal\":",
                     r->seq, (unsigned)r->reset_reason, reset_name_str(r->reset_reason),
                     (unsigned)r->pmic_on, (unsigned)r->pmic_off, diag_slot_str(r->slot),
                     r->fw_version, r->fw_build, diag_board_str(r->board),
                     (r->flags & DIAG_FLAG_RTC_VALID) != 0u ? "true" : "false");
    (void)exp_json_str_or_null(ew, local, !has_local);
    (void)exp_printf(ew, ",\"rtcLocalEpochS\":%" PRId64 ",\"rtcOs\":%s,\"utcOffsetMin\":%d,"
                         "\"lastTrustedEpochMs\":",
                     r->rtc_local_epoch_s, (r->flags & DIAG_FLAG_RTC_OS) != 0u ? "true" : "false",
                     (int)r->utc_offset_min);
    if (r->last_trusted_epoch_ms > 0) {
        (void)exp_printf(ew, "%" PRId64, r->last_trusted_epoch_ms);
    } else {
        (void)exp_raw(ew, "null");
    }
    (void)exp_printf(ew, ",\"timeSynced\":%s,\"batteryValid\":%s,\"vbatMv\":%u,"
                         "\"batteryPct\":%u,\"charging\":%s,\"pmicValid\":%s,"
                         "\"rtcErr\":%" PRId32 ",\"powerErr\":%" PRId32 ",\"pmicErr\":%" PRId32 "}\n",
                     (r->flags & DIAG_FLAG_TIME_SYNCED) != 0u ? "true" : "false",
                     (r->flags & DIAG_FLAG_BATTERY_VALID) != 0u ? "true" : "false",
                     (unsigned)r->vbat_mv, (unsigned)r->battery_pct,
                     (r->flags & DIAG_FLAG_CHARGING) != 0u ? "true" : "false",
                     (r->flags & DIAG_FLAG_PMIC_VALID) != 0u ? "true" : "false",
                     r->rtc_err, r->power_err, r->pmic_err);
}

static bool write_file_boot_history(job_env_t *env)
{
    uint32_t next_seq = 0u;
    bool save_ok = false;
    uint32_t rejected = 0u;
    env->boot_count = diag_esp_copy_boot_history(env->boot_arr, DIAG_HISTORY_CAPACITY,
                                                 &next_seq, &save_ok, &rejected);
    env->boot_next_seq = next_seq;
    (void)pwrw_bridge_get_snapshot(env->bs);

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(0u));
    (void)exp_printf(ew, "{\"type\":\"diagExportInfo\",\"schemaVersion\":%u,\"board\":\"2.16\","
                         "\"firmware\":\"%s\",\"build\":%u,\"redactMedicationNames\":%s,"
                         "\"rtcValid\":%s,\"createdRtcLocal\":",
                     (unsigned)PWRW_EXPORT_SCHEMA_VERSION, FW_VERSION, (unsigned)FW_BUILD,
                     env->redact ? "true" : "false", env->rtc_valid ? "true" : "false");
    (void)exp_json_str_or_null(ew, env->created_rtc, !env->rtc_valid);
    (void)exp_raw(ew, "}\n");

    (void)exp_printf(ew, "{\"type\":\"history\",\"count\":%u,\"capacity\":%u,\"nextSeq\":%" PRIu32
                         ",\"saveOk\":%s,\"rejected\":%" PRIu32 "}\n",
                     (unsigned)env->boot_count, (unsigned)DIAG_HISTORY_CAPACITY, env->boot_next_seq,
                     save_ok ? "true" : "false", rejected);

    for (uint32_t i = 0u; i < env->boot_count && !ew->io_failed && !ew->aborted; ++i) {
        write_boot_record_jsonl(env, &env->boot_arr[i]);
    }

    if (env->bs->review_ready) {
        const pwrw_review_input_t *in = &env->bs->review_in;
        const pwrw_review_result_t *res = &env->bs->review_res;
        (void)exp_printf(ew, "{\"type\":\"powerReview\",\"ready\":true,\"seq\":%" PRIu32
                             ",\"ackSeq\":%" PRIu32 ",\"hasUnread\":%s,\"kind\":\"%s\","
                             "\"resetReason\":%u,\"resetName\":\"%s\",\"triggerUnreadCard\":%s,"
                             "\"expectedManualPoweroff\":%s,\"hasAlignedPrePower\":%s,",
                             in->seq, env->bs->review_ack_seq,
                             env->bs->has_unread_review ? "true" : "false",
                             review_kind_str(res->cls), (unsigned)in->reset_reason,
                             reset_name_str(in->reset_reason),
                             res->trigger_unread_card ? "true" : "false",
                             in->expected_manual_poweroff ? "true" : "false",
                             res->has_aligned_pre_power ? "true" : "false");
        (void)exp_printf(ew, "\"preVbatMv\":%u,\"prePctValid\":%s,\"prePct\":%u,"
                             "\"preUptimeS\":%" PRIu32 ",\"hint\":%d,\"stackOverflow\":%s,"
                             "\"coredumpPresent\":%s,\"incidentValid\":%s,\"incidentRtcValid\":%s,"
                             "\"incidentRtcEpochS\":%" PRId64 "}\n",
                         (unsigned)res->pre_vbat_mv, res->pre_pct_valid ? "true" : "false",
                         (unsigned)res->pre_pct, res->pre_uptime_s, (int)res->hint,
                         res->stack_overflow ? "true" : "false",
                         in->coredump_present ? "true" : "false",
                         in->incident_valid ? "true" : "false",
                         in->incident_rtc_valid ? "true" : "false",
                         in->incident_rtc_epoch_s);
    } else {
        (void)exp_raw(ew, "{\"type\":\"powerReview\",\"ready\":false}\n");
    }

    const bool cont = exp_finish_and_verify(ew, &env->mf[0]);
    env->mf[0].name = pwrw_export_fixed_filename(0u);
    sync_progress_counts(env->mf, 1u, false);
    return cont;
}

// ---------------- 文件 2：power_windows.jsonl ----------------

static void write_power_sample_jsonl(job_env_t *env, uint8_t slot, uint32_t boot_seq,
                                     const diag_power_sample_t *s)
{
    exp_writer_t *ew = &env->ew;
    char local[32];
    const bool has_local = sample_local_str(s, local);
    const bool adc_valid = (s->flags & DIAG_POWER_FLAG_ADC_VALID) != 0u;
    const uint8_t vm = s->adc_valid_mask;
    const bool die_valid = (vm & DIAG_ADC_VALID_DIE) != 0u;
    const bool ts_valid = (vm & DIAG_ADC_VALID_TS) != 0u;
    const bool esp_valid = (s->flags & DIAG_POWER_FLAG_ESP_TEMP_VALID) != 0u;

    (void)exp_printf(ew, "{\"type\":\"powerSample\",\"slot\":%u,\"bootSeq\":%" PRIu32
                         ",\"seq\":%" PRIu32 ",\"rtcValid\":%s,\"rtcLocal\":",
                     (unsigned)slot, boot_seq, s->seq, has_local ? "true" : "false");
    (void)exp_json_str_or_null(ew, local, !has_local);
    (void)exp_printf(ew, ",\"rtcLocalEpochS\":%" PRId64 ",\"uptimeS\":%" PRIu32
                         ",\"vbatMv\":%u,\"vbatValid\":%s,\"vbusMv\":%u,\"vbusValid\":%s,"
                         "\"vsysMv\":%u,\"vsysValid\":%s,\"adcValid\":%s,\"adcCtrlValid\":%s,"
                         "\"statusValid\":%s,\"vbusGood\":%s,\"dieRaw\":%u,\"dieTempValid\":%s,\"dieTempC\":",
                     s->rtc_local_epoch_s, s->uptime_s, (unsigned)s->vbat_mv,
                     (vm & DIAG_ADC_VALID_VBAT) != 0u ? "true" : "false",
                     (unsigned)s->vbus_mv, (vm & DIAG_ADC_VALID_VBUS) != 0u ? "true" : "false",
                     (unsigned)s->vsys_mv, (vm & DIAG_ADC_VALID_VSYS) != 0u ? "true" : "false",
                     adc_valid ? "true" : "false",
                     (vm & DIAG_ADC_VALID_CTRL) != 0u ? "true" : "false",
                     (s->flags & DIAG_POWER_FLAG_STATUS_VALID) != 0u ? "true" : "false",
                     (s->flags & DIAG_POWER_FLAG_VBUS_GOOD) != 0u ? "true" : "false",
                     (unsigned)s->die_raw, die_valid ? "true" : "false");
    if (die_valid) {
        (void)exp_printf(ew, "%.1f", 22.0 + (7274.0 - (double)s->die_raw) / 20.0);
    } else {
        (void)exp_raw(ew, "null");
    }
    (void)exp_printf(ew, ",\"tsRaw\":%u,\"tsVoltageValid\":%s,\"tsVoltageMv\":",
                     (unsigned)s->ts_raw, ts_valid ? "true" : "false");
    if (ts_valid) {
        (void)exp_printf(ew, "%u", (unsigned)((s->ts_raw + 1u) / 2u));
    } else {
        (void)exp_raw(ew, "null");
    }
    (void)exp_printf(ew, ",\"espTempValid\":%s,\"espTempC\":", esp_valid ? "true" : "false");
    if (esp_valid) {
        (void)exp_printf(ew, "%.1f", (double)s->esp_temp_cdec / 10.0);
    } else {
        (void)exp_raw(ew, "null");
    }
    (void)exp_printf(ew, ",\"batteryPct\":%u,\"flags\":%u,\"charging\":%s,\"recState\":%u,\"irqEnable\":",
                     (unsigned)s->battery_pct, (unsigned)s->flags,
                     (s->flags & DIAG_POWER_FLAG_CHARGING) != 0u ? "true" : "false",
                     (unsigned)s->rec_state);
    (void)exp_hex_str(ew, s->irq_enable, sizeof(s->irq_enable));
    (void)exp_raw(ew, ",\"irqStatus\":");
    (void)exp_hex_str(ew, s->irq_status, sizeof(s->irq_status));
    (void)exp_printf(ew, ",\"adcCtrl\":%u,\"adcRaw\":", (unsigned)s->adc_ctrl);
    (void)exp_hex_str(ew, s->adc_raw, sizeof(s->adc_raw));
    (void)exp_printf(ew, ",\"adcErrorMask\":%" PRIu32 ",\"sampleErr\":%" PRId32
                         ",\"readOk\":%" PRIu32 ",\"readErrs\":%" PRIu32 ",\"internalFree\":%" PRIu32
                         ",\"internalMin\":%" PRIu32 ",\"saveReason\":\"%s\",\"status\":",
                     s->adc_error_mask, s->sample_err, s->read_ok, s->read_errs,
                     s->internal_free, s->internal_min, save_reason_str(s->save_reason));
    (void)exp_hex_str(ew, s->status, sizeof(s->status));
    (void)exp_raw(ew, ",\"protection\":");
    (void)exp_hex_str(ew, s->protection, sizeof(s->protection));
    (void)exp_raw(ew, ",\"dcdc\":");
    (void)exp_hex_str(ew, s->dcdc, sizeof(s->dcdc));
    (void)exp_printf(ew, ",\"adcValidMask\":%u,\"adcDebug\":%u}\n",
                     (unsigned)s->adc_valid_mask, (unsigned)s->adc_debug);
}

static void write_power_window_jsonl(job_env_t *env, uint8_t slot, uint8_t current_slot,
                                     const diag_esp_power_slot_snap_t *ss)
{
    exp_writer_t *ew = &env->ew;
    const diag_power_slot_info_t *info = &ss->info;
    const diag_pmic_config_t *config = &ss->config;
    (void)exp_printf(ew, "{\"type\":\"powerWindow\",\"slot\":%u,\"current\":%s,\"incident\":%s,"
                         "\"formatVersion\":%u,\"bootSeq\":%" PRIu32
                         ",\"count\":%" PRIu32 ",\"nextSampleSeq\":%" PRIu32 ",\"saves\":%" PRIu32
                         ",\"lastSavedUptimeS\":%" PRIu32 ",\"lastSaveReason\":\"%s\","
                         "\"pmic\":{\"firstErr\":%" PRId32 ",\"errorMask\":%" PRIu32 ",\"reg20_27\":\"",
                     (unsigned)slot, (int)slot == (int)current_slot ? "true" : "false",
                     slot == DIAG_POWER_INCIDENT_SLOT ? "true" : "false", info->format_version,
                     info->boot_seq, info->count, info->next_sample_seq, info->saves,
                     info->last_saved_uptime_s, save_reason_str(info->last_save_reason),
                     config->first_err, config->error_mask);
    (void)exp_hex_body(ew, config->power, sizeof(config->power));
    (void)exp_raw(ew, "\",\"reg80_86\":\"");
    (void)exp_hex_body(ew, config->dcdc, sizeof(config->dcdc));
    (void)exp_raw(ew, "\",\"reg50_57\":\"");
    (void)exp_hex_body(ew, config->thermal, sizeof(config->thermal));
    (void)exp_raw(ew, "\",\"irqEnable\":\"");
    (void)exp_hex_body(ew, config->irq_enable, sizeof(config->irq_enable));
    (void)exp_raw(ew, "\",\"irqStatusBeforeInit\":\"");
    (void)exp_hex_body(ew, config->irq_status, sizeof(config->irq_status));
    (void)exp_printf(ew, "\",\"adcCtrl\":%u}}\n", (unsigned)config->adc_ctrl);
}

static bool write_file_power_windows(job_env_t *env)
{
    diag_esp_get_store_stats(&env->pwr_store);
    const uint32_t copied = diag_esp_copy_all_power_slots(env->pwr_slots, DIAG_POWER_SLOT_COUNT);

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(1u));
    (void)exp_printf(ew, "{\"type\":\"powerHistory\",\"historySlots\":%u,\"incidentSlot\":%u,"
                         "\"capacityPerWindow\":%u,\"currentSlot\":%d,\"saveOk\":%s,"
                         "\"saveErrors\":%" PRIu32 ",\"rejected\":%" PRIu32 ",\"periodicSaveS\":%u}\n",
                     (unsigned)DIAG_POWER_HISTORY_SLOTS, (unsigned)DIAG_POWER_INCIDENT_SLOT,
                     (unsigned)DIAG_POWER_CAPACITY,
                     env->pwr_store.current_slot < DIAG_POWER_HISTORY_SLOTS
                         ? (int)env->pwr_store.current_slot : -1,
                     env->pwr_store.last_save_ok ? "true" : "false",
                     env->pwr_store.save_errors, env->pwr_store.rejected,
                     (unsigned)DIAG_POWER_PERIODIC_SAVE_S);

    const uint32_t slots_n = copied < DIAG_POWER_SLOT_COUNT ? copied : DIAG_POWER_SLOT_COUNT;
    for (uint32_t s = 0u; s < slots_n && !ew->io_failed && !ew->aborted; ++s) {
        const diag_esp_power_slot_snap_t *ss = &env->pwr_slots[s];
        if (!ss->valid) {
            continue;
        }
        write_power_window_jsonl(env, (uint8_t)s, env->pwr_store.current_slot, ss);
        const uint32_t cnt = ss->count < DIAG_POWER_CAPACITY ? ss->count : DIAG_POWER_CAPACITY;
        for (uint32_t i = 0u; i < cnt && !ew->io_failed && !ew->aborted; ++i) {
            write_power_sample_jsonl(env, (uint8_t)s, ss->info.boot_seq, &ss->samples[i]);
        }
    }

    const bool cont = exp_finish_and_verify(ew, &env->mf[1]);
    env->mf[1].name = pwrw_export_fixed_filename(1u);
    sync_progress_counts(env->mf, 2u, false);
    return cont;
}

// ---------------- 文件 3：runtime_logs.txt ----------------

static bool write_file_runtime_logs(job_env_t *env)
{
    pwrw_log_ring_esp_snapshot_begin(&env->log_snap);
    const pwrw_log_ring_esp_snap_t snap = env->log_snap;
    env->log_exported_ring_bytes = 0u;

    uint32_t oldest_up_ms = 0u;
    bool have_up = false;
    if (snap.enabled && snap.end_seq > snap.begin_seq) {
        const uint64_t span = snap.end_seq - snap.begin_seq;
        const size_t want = span > EXPORT_IO_CHUNK ? EXPORT_IO_CHUNK : (size_t)span;
        size_t miss = 0u;
        uint64_t fs = 0u;
        const size_t n = pwrw_log_ring_esp_copy_chunk(snap.begin_seq, snap.end_seq,
                                                      snap.begin_seq, want, &fs, &miss,
                                                      env->ew.io_buf);
        if (n > 0u) {
            have_up = pwrw_log_ring_find_first_uptime_ms(env->ew.io_buf, n, &oldest_up_ms);
        }
    }

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(2u));
    (void)exp_printf(ew, "# ringEnabled=%u ringCapacityBytes=%u frozenUsedBytes=%u\n",
                     snap.enabled ? 1u : 0u, (unsigned)snap.capacity_bytes,
                     (unsigned)snap.used_bytes);
    (void)exp_printf(ew, "# sliceBeginSeq=%llu sliceEndSeq=%llu\n",
                     (unsigned long long)snap.begin_seq, (unsigned long long)snap.end_seq);
    (void)exp_printf(ew, "# droppedBytesAtFreeze=%llu isrSkippedAtFreeze=%u oldestUptimeMs=%ld\n",
                     (unsigned long long)snap.dropped_bytes, (unsigned)snap.isr_skipped_count,
                     have_up ? (long)oldest_up_ms : -1L);
    (void)exp_raw(ew, "# Frozen-slice export; any concurrent-overwrite loss emits a [ring-gap] marker below.\n");

    uint32_t gap_total = 0u;
    if (snap.enabled) {
        uint64_t cursor = snap.begin_seq;
        while (cursor < snap.end_seq && !ew->aborted && !ew->io_failed) {
            const uint64_t rem = snap.end_seq - cursor;
            const size_t want = rem > EXPORT_IO_CHUNK ? EXPORT_IO_CHUNK : (size_t)rem;
            uint64_t fs = 0u;
            size_t miss = 0u;
            const size_t n = pwrw_log_ring_esp_copy_chunk(snap.begin_seq, snap.end_seq, cursor,
                                                          want, &fs, &miss, ew->io_buf);
            if (miss > 0u) {
                (void)exp_printf(ew, "# [ring-gap missingBytes=%u fromSeq=%llu]\n",
                                 (unsigned)miss, (unsigned long long)cursor);
                gap_total += (uint32_t)miss;
            }
            if (n > 0u && !exp_write(ew, ew->io_buf, n)) {
                break;
            }
            env->log_exported_ring_bytes += (uint32_t)n;
            touch_progress();
            uint64_t next_c = (n > 0u) ? (fs + (uint64_t)n) : (cursor + (uint64_t)miss);
            if (next_c <= cursor) {
                break;
            }
            cursor = next_c;
        }
    } else {
        (void)exp_raw(ew, "# Log ring disabled or PSRAM allocation failed (known degradation).\n");
    }
    if (!ew->io_failed && !ew->aborted) {
        (void)exp_printf(ew, "# concurrentOverwriteGapBytes=%u exportedRingBytes=%u\n",
                         (unsigned)gap_total, (unsigned)env->log_exported_ring_bytes);
    }

    const bool cont = exp_finish_and_verify(ew, &env->mf[2]);
    env->mf[2].name = pwrw_export_fixed_filename(2u);
    sync_progress_counts(env->mf, 3u, false);
    return cont;
}

// ---------------- 文件 4：system_snapshot.json ----------------

static void write_heap_group(exp_writer_t *ew, const char *name, uint32_t caps, bool first)
{
    (void)exp_printf(ew, "%s\"%s\":{\"free\":%u,\"minFree\":%u,\"largestBlock\":%u}",
                     first ? "" : ",", name,
                     (unsigned)heap_caps_get_free_size(caps),
                     (unsigned)heap_caps_get_minimum_free_size(caps),
                     (unsigned)heap_caps_get_largest_free_block(caps));
}

static bool write_file_system_snapshot(job_env_t *env)
{
    (void)pwrw_bridge_get_snapshot(env->bs);
    const power_axp_status_snapshot_t *p = &env->bs->pwr;
    const diag_power_sample_t *d = &p->diag;
    const bool dv = p->diag_valid;
    const bool esp_temp_ok = dv && (d->flags & DIAG_POWER_FLAG_ESP_TEMP_VALID) != 0u;

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(3u));

    (void)exp_printf(ew, "{\"uptimeMs\":%" PRIu32 ",\"snapshotAgeMs\":0,\"powerSampleAgeMs\":",
                     env->bs->uptime_ms);
    if (p->sample_age_ms == UINT32_MAX) {
        (void)exp_raw(ew, "null");
    } else {
        (void)exp_printf(ew, "%" PRIu32, p->sample_age_ms);
    }
    (void)exp_raw(ew, ",\"diagCacheAgeMs\":");
    if (p->diag_age_ms == UINT32_MAX) {
        (void)exp_raw(ew, "null");
    } else {
        (void)exp_printf(ew, "%" PRIu32, p->diag_age_ms);
    }
    (void)exp_printf(ew, ",\"power\":{\"sampleOk\":%s,\"pctKnown\":%s,\"pct\":%u,\"rawPct\":%u,"
                         "\"smoothedPct\":%u,\"vbatMv\":%u,\"vbatValid\":%s,\"charging\":%s,"
                         "\"vbusPresent\":%s,\"vbusValid\":%s,\"batteryPresent\":%s,"
                         "\"lowPctConfirmed\":%s,\"vlowConfirmed\":%s,\"lowTrack\":%s,"
                         "\"lowCount\":%u,\"consecSampleErrs\":%" PRIu32 ",\"readOk\":%" PRIu32
                         ",\"readErrs\":%" PRIu32 ",\"supplyMode\":\"%s\",\"supplyModeCode\":%d,"
                         "\"intervalDurationS\":%" PRIu32 ",\"intervalStartRtcEpochS\":%" PRId64
                         ",\"intervalRestored\":%s,\"health\":\"%s\",\"healthCode\":%d,",
                     p->sample_ok ? "true" : "false", p->pct_known ? "true" : "false",
                     (unsigned)p->ui_pct, (unsigned)p->raw_pct, (unsigned)p->smoothed_pct,
                     (unsigned)p->vbat_mv, (p->sample_ok && p->vbat_mv > 0u) ? "true" : "false",
                     p->charging ? "true" : "false", p->vbus_present ? "true" : "false",
                     p->vbus_valid ? "true" : "false", p->battery_present ? "true" : "false",
                     p->low_pct_confirmed ? "true" : "false",
                     p->vlow_confirmed ? "true" : "false", p->low_track ? "true" : "false",
                     (unsigned)p->low_count, p->consec_sample_errs, p->read_ok, p->read_errs,
                     supply_mode_str(env->bs->supply_mode), (int)env->bs->supply_mode,
                     env->bs->interval_duration_s, env->bs->interval_start_rtc_epoch_s,
                     env->bs->interval_restored ? "true" : "false",
                     health_str(env->bs->health), (int)env->bs->health);

    (void)exp_printf(ew, "\"diagValid\":%s,\"vbusMv\":%u,\"vsysMv\":%u,\"flags\":%u,\"adcCtrl\":%u,"
                         "\"dieRaw\":%u,\"tsRaw\":%u,\"espTempValid\":%s,\"espTempC\":",
                     dv ? "true" : "false", dv ? (unsigned)d->vbus_mv : 0u,
                     dv ? (unsigned)d->vsys_mv : 0u, dv ? (unsigned)d->flags : 0u,
                     dv ? (unsigned)d->adc_ctrl : 0xFFu, dv ? (unsigned)d->die_raw : 0u,
                     dv ? (unsigned)d->ts_raw : 0u, esp_temp_ok ? "true" : "false");
    if (esp_temp_ok) {
        (void)exp_printf(ew, "%.1f", (double)d->esp_temp_cdec / 10.0);
    } else {
        (void)exp_raw(ew, "null");
    }
    (void)exp_raw(ew, ",\"adcRaw\":");
    if (dv) {
        (void)exp_hex_str(ew, d->adc_raw, sizeof(d->adc_raw));
    } else {
        (void)exp_json_str(ew, "");
    }
    (void)exp_raw(ew, ",\"protection\":");
    if (dv) {
        (void)exp_hex_str(ew, d->protection, sizeof(d->protection));
    } else {
        (void)exp_json_str(ew, "");
    }
    (void)exp_raw(ew, ",\"dcdc\":");
    if (dv) {
        (void)exp_hex_str(ew, d->dcdc, sizeof(d->dcdc));
    } else {
        (void)exp_json_str(ew, "");
    }
    (void)exp_raw(ew, ",\"status\":");
    if (dv) {
        (void)exp_hex_str(ew, d->status, sizeof(d->status));
    } else {
        (void)exp_json_str(ew, "");
    }
    (void)exp_printf(ew, ",\"adcValidMask\":%u,\"adcErrorMask\":%" PRIu32 ",\"sampleErr\":%" PRId32 "},",
                     dv ? (unsigned)d->adc_valid_mask : 0u, dv ? d->adc_error_mask : 0u,
                     dv ? d->sample_err : 0);

    uint8_t exp_dcdc[POWER_GUARD_DCDC_CFG_LEN];
    memset(exp_dcdc, 0, sizeof(exp_dcdc));
    power_guard_dcdc_cfg_expected(exp_dcdc);
    (void)exp_raw(ew, "\"rails\":{\"expectedDcdc\":");
    (void)exp_hex_str(ew, exp_dcdc, sizeof(exp_dcdc));
    (void)exp_printf(ew, ",\"driftEvents\":%" PRIu32 ",\"fixOk\":%" PRIu32 ",\"fixFail\":%" PRIu32
                         ",\"adcRepairCount\":%" PRIu32 ",\"adcRepairFailsTotal\":%" PRIu32 "},",
                     p->rail_drift_events, p->rail_fix_ok, p->rail_fix_fail,
                     p->adc_repair_count, p->adc_repair_fails_total);

    diag_esp_get_store_stats(&env->pwr_store);
    (void)exp_printf(ew, "\"i2c\":{\"firstErr\":%" PRIu32 ",\"recoverOk\":%" PRIu32
                         ",\"resyncFail\":%" PRIu32 "},\"powerStore\":{\"lastSaveOk\":%s,"
                         "\"saveErrors\":%" PRIu32 ",\"rejected\":%" PRIu32
                         ",\"historyRejected\":%" PRIu32 ",\"historySaveOk\":%s,\"currentSlot\":%u},",
                     p->i2c_first_err, p->i2c_recover_ok, p->i2c_resync_fail,
                     env->pwr_store.last_save_ok ? "true" : "false",
                     env->pwr_store.save_errors, env->pwr_store.rejected,
                     env->pwr_store.history_rejected,
                     env->pwr_store.history_save_ok ? "true" : "false",
                     (unsigned)env->pwr_store.current_slot);

    (void)exp_printf(ew, "\"lowThresholds\":{\"vlowMv\":%u,\"vlowReleaseMv\":%u,\"lowTrackMv\":%u},",
                     (unsigned)POWER_GUARD_VLOW_MV, (unsigned)POWER_GUARD_VLOW_RELEASE_MV,
                     (unsigned)POWER_GUARD_LOW_TRACK_MV);

    lpm_service_diag_t lp;
    lpm_service_get_diag(&lp);
    screen_lvgl_lp_diag_t ld;
    screen_pwr_get_lvgl_lp_diag(&ld);
    (void)exp_printf(ew, "\"lpm\":{\"reqMode\":%d,\"effMask\":%u,\"capMask\":%u,\"state\":%d,"
                         "\"wantLvglPause\":%s,\"micAllowIdleClose\":%s,\"holdCpuFreqMax\":%s,"
                         "\"holdNoLightSleep\":%s,\"pmTicklessActive\":%s,\"pmTicklessCompiled\":%s,"
                         "\"micIdleFused\":%s,\"micConsecFail\":%u,\"pmMinFreqTarget\":%d,"
                         "\"pmCfgErr\":%" PRIu32 ",\"pmLockErr\":%" PRIu32 "},",
                     lp.req_mode, (unsigned)lp.eff_mask, (unsigned)lp.cap_mask, lp.state,
                     lp.want_lvgl_pause ? "true" : "false",
                     lp.mic_allow_idle_close ? "true" : "false",
                     lp.hold_cpu_freq_max ? "true" : "false",
                     lp.hold_no_light_sleep ? "true" : "false",
                     lp.pm_tickless_active ? "true" : "false",
                     lp.pm_tickless_compiled ? "true" : "false",
                     lp.mic_idle_fused ? "true" : "false", (unsigned)lp.mic_consec_fail,
                     lp.pm_min_freq_target, lp.pm_cfg_err_cnt, lp.pm_lock_err_cnt);

    (void)exp_printf(ew, "\"screen\":{\"off\":%s,\"overlayActive\":%s,\"lvglOffPaused\":%s,"
                         "\"sleepMode\":%u,\"lowPowerFused\":%s,\"keepAwakeHolds\":%u,"
                         "\"lpDiag\":{\"allowed\":%s,\"paused\":%s,\"pauseCnt\":%" PRIu32
                         ",\"resumeCnt\":%" PRIu32 ",\"pauseSkipCnt\":%" PRIu32
                         ",\"kickCnt\":%" PRIu32 ",\"lastWakeUs\":%" PRIu32
                         ",\"pumpTailCalls\":%" PRIu32 ",\"earlyAllowOffCnt\":%" PRIu32
                         ",\"gateTimeoutCnt\":%" PRIu32 "},\"lpTrace\":[",
                     screen_pwr_is_off() ? "true" : "false",
                     screen_pwr_is_overlay_active() ? "true" : "false",
                     screen_pwr_is_lvgl_off_paused() ? "true" : "false",
                     (unsigned)screen_pwr_get_sleep_mode(),
                     screen_pwr_low_power_fused() ? "true" : "false",
                     (unsigned)screen_pwr_get_keep_awake_holds(),
                     ld.allowed ? "true" : "false", ld.paused ? "true" : "false",
                     ld.pauseCnt, ld.resumeCnt, ld.pauseSkipCnt, ld.kickCnt,
                     ld.lastWakeUs, ld.pumpTailCalls, ld.earlyAllowOffCnt, ld.gateTimeoutCnt);

    const uint32_t tr_n = screen_pwr_copy_lvgl_lp_trace(env->lp_trace, 32u);
    for (uint32_t i = 0u; i < tr_n && !ew->io_failed && !ew->aborted; ++i) {
        (void)exp_printf(ew, "%s{\"seq\":%" PRIu32 ",\"tMs\":%" PRIu32 ",\"type\":%u,\"aux\":%" PRIu32 "}",
                         i > 0u ? "," : "", env->lp_trace[i].seq, env->lp_trace[i].t_ms,
                         (unsigned)env->lp_trace[i].type, env->lp_trace[i].aux);
    }
    (void)exp_printf(ew, "],\"metronomeRunning\":%s,\"pslogRunning\":%s},",
                     env->bs->metronome_running ? "true" : "false",
                     env->bs->pslog_running ? "true" : "false");

    (void)exp_raw(ew, "\"memory\":{");
    write_heap_group(ew, "internal", MALLOC_CAP_INTERNAL, true);
    write_heap_group(ew, "psram", MALLOC_CAP_SPIRAM, false);
    write_heap_group(ew, "default", MALLOC_CAP_DEFAULT, false);
    (void)exp_raw(ew, "},");

#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    const uint32_t total_tasks = uxTaskGetNumberOfTasks();
    const uint32_t want_tasks = total_tasks < EXPORT_TASKS_MAX ? total_tasks : EXPORT_TASKS_MAX;
    uint32_t total_rt = 0u;
    const uint32_t got_tasks = uxTaskGetSystemState(env->task_arr, want_tasks, &total_rt);
    const uint32_t n_tasks = got_tasks < want_tasks ? got_tasks : want_tasks;
    static const char *const tstates[] = {"run", "rdy", "blk", "sus", "del", "inv"};
    (void)exp_printf(ew, "\"tasksTruncated\":%s,\"diagWorkerStackHwmBytes\":%" PRIu32 ",\"tasks\":[",
                     total_tasks > n_tasks ? "true" : "false",
                     (uint32_t)uxTaskGetStackHighWaterMark(NULL) * (uint32_t)sizeof(StackType_t));
    for (uint32_t i = 0u; i < n_tasks && !ew->io_failed && !ew->aborted; ++i) {
        const TaskStatus_t *ts = &env->task_arr[i];
        const unsigned st = (unsigned)ts->eCurrentState;
        (void)exp_printf(ew, "%s{\"name\":", i > 0u ? "," : "");
        (void)exp_json_str(ew, ts->pcTaskName != NULL ? ts->pcTaskName : "");
        (void)exp_printf(ew, ",\"taskNumber\":%u,\"state\":%u,\"stateName\":\"%s\","
                             "\"prio\":%u,\"basePrio\":%u,\"stackHwmBytes\":%" PRIu32 "}",
                         (unsigned)ts->xTaskNumber, st,
                         st < sizeof(tstates) / sizeof(tstates[0]) ? tstates[st] : "inv",
                         (unsigned)ts->uxCurrentPriority, (unsigned)ts->uxBasePriority,
                         (uint32_t)ts->usStackHighWaterMark * (uint32_t)sizeof(StackType_t));
    }
    (void)exp_raw(ew, "]");
#else
    (void)exp_raw(ew, "\"tasksTruncated\":false,\"diagWorkerStackHwmBytes\":0,\"tasks\":[]");
#endif
    (void)exp_raw(ew, "}\n");

    const bool cont = exp_finish_and_verify(ew, &env->mf[3]);
    env->mf[3].name = pwrw_export_fixed_filename(3u);
    sync_progress_counts(env->mf, 4u, false);
    return cont;
}

// ---------------- 文件 5：module_counters.json ----------------

typedef struct {
    char name[256];
    uint32_t size;
    bool is_dir;
} export_dir_entry_t;

static bool name_has_ogg_suffix(const char *name)
{
    const size_t n = strlen(name);
    if (n < 4u) {
        return false;
    }
    const char *s = name + n - 4u;
    return s[0] == '.' &&
           (s[1] == 'O' || s[1] == 'o') &&
           (s[2] == 'G' || s[2] == 'g') &&
           (s[3] == 'G' || s[3] == 'g');
}

static void write_mc_audio(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    buzz_audio_diag_t ad;
    buzz_audio_get_diag(&ad);
    beep_play_diag_t bd;
    beep_play_get_diag(&bd);
    (void)exp_printf(ew, "\"audio\":{\"hwOpen\":%s,\"gainDb\":%.2f,\"createCalls\":%" PRIu32
                         ",\"createFailures\":%" PRIu32 ",\"openCalls\":%" PRIu32
                         ",\"openFailures\":%" PRIu32 ",\"closeCalls\":%" PRIu32
                         ",\"holdCnt\":%" PRIu32 ",\"wasIdleClosed\":%s,\"idleCloseCalls\":%" PRIu32
                         ",\"idleCloseErrs\":%" PRIu32 ",\"idleReopens\":%" PRIu32
                         ",\"openRoundFailsTotal\":%" PRIu32 ",\"consecRoundFails\":%u,"
                         "\"lastOpenHwMs\":%" PRIu32 ",\"maxOpenHwMs\":%" PRIu32
                         ",\"idleTxQuiesceOk\":%" PRIu32 ",\"beepPlay\":{\"createCalls\":%" PRIu32
                         ",\"openCalls\":%" PRIu32 ",\"openFailures\":%" PRIu32
                         ",\"playErrors\":%" PRIu32 ",\"playersActive\":%" PRIu32
                         ",\"cached\":%s},\"beepBusy\":%s,\"beepEnabled\":%s,\"micEvents\":[",
                     ad.hw_open ? "true" : "false", (double)ad.gain_db, ad.create_calls,
                     ad.create_failures, ad.open_calls, ad.open_failures, ad.close_calls,
                     ad.hold_cnt, ad.was_idle_closed ? "true" : "false", ad.idle_close_calls,
                     ad.idle_close_errs, ad.idle_reopens, ad.open_round_fails_total,
                     (unsigned)ad.consec_round_fails, ad.last_open_hw_ms, ad.max_open_hw_ms,
                     ad.idle_tx_quiesce_ok, bd.create_calls, bd.open_calls, bd.open_failures,
                     bd.play_errors, bd.players_active, bd.cached ? "true" : "false",
                     beep_is_busy() ? "true" : "false", beep_is_enabled() ? "true" : "false");

    const uint32_t ev_n = buzz_audio_copy_mic_events(env->mic_ev, 48u);
    for (uint32_t i = 0u; i < ev_n; ++i) {
        (void)exp_printf(ew, "%s{\"seq\":%" PRIu32 ",\"tMs\":%" PRIu32 ",\"kind\":%u}",
                         i > 0u ? "," : "", env->mic_ev[i].seq, env->mic_ev[i].t_ms,
                         (unsigned)env->mic_ev[i].kind);
    }
    (void)exp_raw(ew, "]}");
}

static void write_mc_recorder(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    char path_copy[96];
    copy_bounded(path_copy, sizeof(path_copy), buzz_recorder_current_path());
    uint32_t rms_last = 0u, rms_min = 0u, rms_max = 0u;
    buzz_recorder_meter_diag(&rms_last, &rms_min, &rms_max);
    uint32_t frames = 0u, enc_errs = 0u;
    uint64_t samples_in = 0u, pipe_bytes = 0u;
    buzz_recorder_pipe_counters(&frames, &samples_in, &pipe_bytes, &enc_errs);
    (void)exp_printf(ew, "\"recorder\":{\"state\":%d,\"busyOrStarting\":%s,\"startGuard\":%s,"
                         "\"elapsedMs\":%" PRIu32 ",\"level\":%u,\"levelPeak\":%u,"
                         "\"bytesWritten\":%" PRIu64 ",\"markCount\":%" PRIu32 ",\"path\":",
                     (int)buzz_recorder_state(),
                     buzz_recorder_rec_busy_or_starting() ? "true" : "false",
                     buzz_recorder_start_guard_active() ? "true" : "false",
                     buzz_recorder_elapsed_ms(), (unsigned)buzz_recorder_level(),
                     (unsigned)buzz_recorder_level_peak(), buzz_recorder_bytes_written(),
                     buzz_recorder_mark_count());
    (void)exp_json_str(ew, path_copy);
    (void)exp_printf(ew, ",\"rmsLast\":%" PRIu32 ",\"rmsMin\":%" PRIu32 ",\"rmsMax\":%" PRIu32
                         ",\"bitrate\":%d,\"pipe\":{\"frames\":%" PRIu32
                         ",\"samplesIn\":%" PRIu64 ",\"bytesOut\":%" PRIu64
                         ",\"encodeErrs\":%" PRIu32 "}}",
                     rms_last, rms_min, rms_max, buzz_recorder_get_bitrate(), frames,
                     samples_in, pipe_bytes, enc_errs);
}

static void write_mc_storage(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    const bool mounted = buzz_sdcard_mounted();
    const int32_t sd_err = (int32_t)buzz_sdcard_last_error();
    uint64_t total_b = 0u, free_b = 0u;
    bool fat_ok = false;
    int32_t fat_err = 0;
    if (mounted) {
        const esp_err_t fr = esp_vfs_fat_info(BOARD_SD_MOUNT_POINT, &total_b, &free_b);
        fat_ok = (fr == ESP_OK);
        fat_err = (int32_t)fr;
        if (!fat_ok) {
            record_field_error(env->field_errs, &env->field_err_count,
                               "module_counters.storage.fatInfo", (int32_t)fr);
        }
    }
    const device_snapshot_t *dm = env->dm_snap;
    (void)exp_printf(ew, "\"storage\":{\"mounted\":%s,\"lastError\":%" PRId32
                         ",\"fatInfoOk\":%s,\"fatInfoErr\":%" PRId32
                         ",\"totalBytes\":%" PRIu64 ",\"freeBytes\":%" PRIu64
                         ",\"storageState\":%d,\"storageError\":%" PRId32
                         ",\"fileCount\":%u,\"totalCount\":%u,\"pendingCount\":%u,",
                     mounted ? "true" : "false", sd_err, fat_ok ? "true" : "false", fat_err,
                     total_b, free_b, (int)dm->storage_state, dm->storage_error,
                     (unsigned)dm->file_count, (unsigned)dm->total_count,
                     (unsigned)dm->pending_count);

    export_dir_entry_t *list = NULL;
    uint32_t n_list = 0u;
    bool truncated = false;
    int32_t list_err = 0;
    if (mounted) {
        list = heap_caps_malloc(EXPORT_ROOT_FILES_MAX * sizeof(export_dir_entry_t),
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (list == NULL) {
            list_err = (int32_t)ESP_ERR_NO_MEM;
            record_field_error(env->field_errs, &env->field_err_count,
                               "module_counters.storage.dirAlloc", list_err);
        } else {
            DIR *dp = opendir(BOARD_SD_MOUNT_POINT);
            if (dp == NULL) {
                list_err = errno != 0 ? errno : (int32_t)EIO;
                record_field_error(env->field_errs, &env->field_err_count,
                                   "module_counters.storage.opendir", list_err);
            } else {
                struct dirent *de;
                while ((de = readdir(dp)) != NULL) {
                    if (de->d_name[0] == '.' &&
                        (de->d_name[1] == '\0' || (de->d_name[1] == '.' && de->d_name[2] == '\0'))) {
                        continue;
                    }
                    if (export_abort_kind_now() != 0) {
                        break;
                    }
                    if (n_list >= EXPORT_ROOT_FILES_MAX) {
                        truncated = true;
                        break;
                    }
                    export_dir_entry_t *e = &list[n_list];
                    memset(e, 0, sizeof(*e));
                    copy_bounded(e->name, sizeof(e->name), de->d_name);
                    char fp[320];
                    snprintf(fp, sizeof(fp), "%s/%s", BOARD_SD_MOUNT_POINT, e->name);
                    struct stat st;
                    if (stat(fp, &st) == 0) {
                        const uint64_t sz = st.st_size > 0 ? (uint64_t)st.st_size : 0u;
                        e->size = sz > UINT32_MAX ? UINT32_MAX : (uint32_t)sz;
                        e->is_dir = S_ISDIR(st.st_mode);
                    }
                    ++n_list;
                }
                (void)closedir(dp);
            }
        }
    }
    (void)exp_printf(ew, "\"rootEntriesCount\":%u,\"rootEntriesTruncated\":%s,\"rootEntriesError\":%" PRId32
                         ",\"rootEntries\":[",
                     (unsigned)n_list, truncated ? "true" : "false", list_err);
    for (uint32_t i = 0u; i < n_list; ++i) {
        if (ew->aborted || ew->io_failed) {
            break;
        }
        const export_dir_entry_t *e = &list[i];
        bool has_sidecar = false;
        if (!e->is_dir && name_has_ogg_suffix(e->name)) {
            char sp[340];
            const size_t nl = strlen(e->name);
            const int sn = snprintf(sp, sizeof(sp), "%s/", BOARD_SD_MOUNT_POINT);
            if (sn > 0 && (size_t)sn + nl + 2u < sizeof(sp)) {
                memcpy(sp + sn, e->name, nl - 3u);
                memcpy(sp + sn + nl - 3u, "json", 5u);
                struct stat sst;
                has_sidecar = (stat(sp, &sst) == 0);
            }
        }
        if (i > 0u) {
            (void)exp_raw(ew, ",");
        }
        (void)exp_raw(ew, "{\"name\":");
        (void)exp_json_str(ew, e->name);
        (void)exp_printf(ew, ",\"size\":%" PRIu32 ",\"isDir\":%s,\"hasSidecar\":%s}",
                         e->size, e->is_dir ? "true" : "false",
                         has_sidecar ? "true" : "false");
    }
    if (list != NULL) {
        free(list);
    }
    (void)exp_raw(ew, "]}");
}

static void write_mc_ble(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    buzz_dl_snapshot_t dl;
    memset(&dl, 0, sizeof(dl));
    buzz_dl_snapshot(&dl);
    const device_snapshot_t *dm = env->dm_snap;
    (void)exp_raw(ew, "\"ble\":{\"running\":");
    (void)exp_printf(ew, "%s,\"connected\":%s,\"subscribed\":%s,\"mtu\":%u,\"connGen\":%" PRIu32
                         ",\"deviceName\":",
                     buzz_ble_is_running() ? "true" : "false",
                     buzz_ble_is_connected() ? "true" : "false",
                     buzz_ble_notify_subscribed() ? "true" : "false",
                     (unsigned)buzz_ble_mtu(), buzz_ble_conn_generation());
    (void)exp_json_str(ew, buzz_ble_device_name());
    (void)exp_printf(ew, ",\"bleState\":%d,\"bleMode\":%d,\"windowRemainingS\":%u,"
                         "\"transferState\":%d,\"sentChunks\":%" PRIu32 ",\"totalChunks\":%" PRIu32
                         ",\"transferId\":",
                     (int)dm->ble_state, (int)dm->ble_mode,
                     (unsigned)dm->ble_window_remaining_s, (int)dm->transfer_state,
                     dm->sent_chunks, dm->total_chunks);
    (void)exp_json_str(ew, dm->transfer_id);
    (void)exp_printf(ew, ",\"dl\":{\"busy\":%s,\"active\":%s,\"waitEnd\":%s,"
                         "\"id\":", buzz_dl_busy() ? "true" : "false",
                     dl.active ? "true" : "false", dl.wait_end ? "true" : "false");
    (void)exp_json_str(ew, dl.id);
    (void)exp_printf(ew, ",\"sentChunks\":%" PRIu32 ",\"totalChunks\":%" PRIu32 "}}",
                     dl.sent_chunks, dl.total_chunks);
}

static void write_ota_partition_json(exp_writer_t *ew, const esp_partition_t *part)
{
    if (part == NULL) {
        (void)exp_raw(ew, "null");
        return;
    }
    (void)exp_raw(ew, "{\"label\":");
    (void)exp_json_str(ew, part->label);
    (void)exp_printf(ew, ",\"offset\":%" PRIu32 ",\"size\":%" PRIu32 ",\"subtype\":%u}",
                     (unsigned)part->address, (unsigned)part->size, (unsigned)part->subtype);
}

static void write_mc_ota(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    fw_update_t *fw = buzz_fw_context();
    const fw_update_state_t st = fw != NULL ? fw_update_state(fw) : FW_UPDATE_STATE_IDLE;
    const fw_update_error_t le = fw != NULL ? fw_update_last_error(fw) : FW_UPDATE_OK;
    const char *st_name = fw != NULL ? fw_update_state_name(st) : "uninitialized";
    const char *le_name = fw != NULL ? fw_update_error_name(le) : "uninitialized";
    (void)exp_printf(ew, "\"ota\":{\"busy\":%s,\"state\":%d,\"stateName\":", buzz_fw_busy() ? "true" : "false",
                     (int)st);
    (void)exp_json_str(ew, st_name != NULL ? st_name : "unknown");
    (void)exp_printf(ew, ",\"lastError\":%d,\"lastErrorName\":", (int)le);
    (void)exp_json_str(ew, le_name != NULL ? le_name : "unknown");
    (void)exp_printf(ew, ",\"nextOffset\":%" PRIu32 ",\"targetSlot\":",
                     fw != NULL ? fw_update_next_offset(fw) : 0u);
    (void)exp_json_str_or_null(ew, fw != NULL ? fw_update_target_slot(fw) : NULL,
                               fw == NULL || fw_update_target_slot(fw) == NULL);
    (void)exp_raw(ew, ",\"activeSlot\":");
    (void)exp_json_str_or_null(ew, fw != NULL ? fw_update_active_slot(fw) : NULL,
                               fw == NULL || fw_update_active_slot(fw) == NULL);
    (void)exp_raw(ew, ",\"runningPartition\":");
    write_ota_partition_json(ew, esp_ota_get_running_partition());
    (void)exp_raw(ew, ",\"nextUpdatePartition\":");
    write_ota_partition_json(ew, esp_ota_get_next_update_partition(NULL));
    (void)exp_raw(ew, ",\"buzzFwInfo\":");

    memset(ew->esc, 0, EXPORT_ESC_BUF_SIZE);
    buzz_fw_info_json(ew->esc, EXPORT_ESC_BUF_SIZE);
    const size_t jl = strlen(ew->esc);
    if (jl >= 2u && ew->esc[0] == '{' && ew->esc[jl - 1u] == '}') {
        (void)exp_write(ew, ew->esc, jl);
    } else {
        (void)exp_raw(ew, "{\"error\":\"bad_json\"}");
    }
    (void)exp_raw(ew, "}");
}

static void write_mc_touch_settings(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    uint32_t t_total = 0u, t_err = 0u;
    ui_touch_indev_stats(&t_total, &t_err);
    const settings_time_context_t tc = settings_get_time_context();
    (void)exp_printf(ew, "\"touchAndKeys\":{\"touchReads\":%" PRIu32 ",\"touchErrs\":%" PRIu32 "},"
                         "\"settings\":{\"recQuality\":%u,\"micGainDb\":%.2f,\"beepEnabled\":%u,"
                         "\"brightness\":%u,\"screenOffS\":%u,\"bleMode\":%u,\"theme\":%u,"
                         "\"autoRotate\":%u,\"timeContext\":{\"utcOffsetMin\":%d,\"synced\":%s,"
                         "\"lastTrustedEpochMs\":%" PRId64 "}}",
                     t_total, t_err,
                     (unsigned)settings_get_u8(SETTINGS_REC_QUALITY),
                     (double)settings_get_float(SETTINGS_MIC_GAIN_DB),
                     (unsigned)settings_get_u8(SETTINGS_BEEP_ENABLED),
                     (unsigned)settings_get_u8(SETTINGS_BRIGHTNESS),
                     (unsigned)settings_get_u8(SETTINGS_SCREEN_OFF_S),
                     (unsigned)settings_get_u8(SETTINGS_BLE_MODE),
                     (unsigned)settings_get_u8(SETTINGS_THEME),
                     (unsigned)settings_get_u8(SETTINGS_AUTO_ROTATE),
                     (int)tc.utc_offset_min, tc.synced ? "true" : "false",
                     tc.last_trusted_epoch_ms);
}

static bool write_file_module_counters(job_env_t *env)
{
    device_model_snapshot(env->dm_snap);
    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(4u));
    (void)exp_raw(ew, "{");
    write_mc_audio(env);
    (void)exp_raw(ew, ",");
    write_mc_recorder(env);
    (void)exp_raw(ew, ",");
    write_mc_storage(env);
    (void)exp_raw(ew, ",");
    write_mc_ble(env);
    (void)exp_raw(ew, ",");
    write_mc_ota(env);
    (void)exp_raw(ew, ",");
    write_mc_touch_settings(env);
    (void)exp_raw(ew, "}\n");

    const bool cont = exp_finish_and_verify(ew, &env->mf[4]);
    env->mf[4].name = pwrw_export_fixed_filename(4u);
    sync_progress_counts(env->mf, 5u, false);
    return cont;
}

// ---------------- 文件 6：medical_events.json ----------------

#ifdef BEECORD_HAS_MED
static void write_med_id_str(job_env_t *env, const uint8_t id[MED_ID_BYTES])
{
    char hex[MED_ID_HEX_LEN + 1u];
    med_id_format(id, hex);
    (void)exp_json_str(&env->ew, hex);
}
#endif

static bool write_file_medical_events(job_env_t *env)
{
    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, pwrw_export_fixed_filename(5u));
#ifdef BEECORD_HAS_MED
    med_service_diag_copy_snapshot(env->med_snap);
    const med_service_diag_snapshot_t *ms = env->med_snap;
    uint32_t oldest_seq = 0u;
    for (uint32_t i = 0u; i < ms->event_count && i < MED_STORE_MAX_EVENTS; ++i) {
        const uint32_t s = ms->events[i].seq;
        if (s != 0u && (oldest_seq == 0u || s < oldest_seq)) {
            oldest_seq = s;
        }
    }
    const uint32_t max_seq = ms->meta.next_seq > 0u ? ms->meta.next_seq - 1u : 0u;
    (void)exp_printf(ew, "{\"inited\":%s,\"planVersion\":%" PRIu32 ",\"hasPlan\":%s,"
                         "\"timeValid\":%s,\"timeSuspect\":%s,\"localDate\":",
                     ms->inited ? "true" : "false", ms->plan.plan_version,
                     ms->plan.plan_version != 0u ? "true" : "false",
                     ms->time_valid ? "true" : "false", ms->time_suspect ? "true" : "false");
    (void)exp_json_str(ew, ms->local_date);
    (void)exp_printf(ew, ",\"todayCount\":%" PRIu32 ",\"buffered\":%" PRIu32
                         ",\"unsaved\":%" PRIu32 ",\"maxSeq\":%" PRIu32
                         ",\"ackedSeq\":%" PRIu32 ",\"oldestSeq\":%" PRIu32
                         ",\"dropped\":%" PRIu32 ",\"storeEpoch\":%" PRIu32
                         ",\"corruptCount\":%" PRIu32 ",\"lastSaveOk\":%s,"
                         "\"redactMedicationNames\":%s,",
                     ms->today_count, ms->event_count, ms->unsaved_count, max_seq,
                     ms->meta.acked_seq, oldest_seq, ms->meta.dropped, ms->meta.store_epoch,
                     ms->meta.corrupt_count, ms->last_save_ok ? "true" : "false",
                     env->redact ? "true" : "false");

    (void)exp_printf(ew, "\"plan\":{\"planVersion\":%" PRIu32 ",\"slotCount\":%u,\"slots\":[",
                     ms->plan.plan_version, (unsigned)ms->plan.slot_count);
    const uint32_t slot_cap = ms->plan.slot_count < MED_SLOTS_MAX ? ms->plan.slot_count : MED_SLOTS_MAX;
    for (uint32_t s = 0u; s < slot_cap; ++s) {
        const med_slot_t *sl = &ms->plan.slots[s];
        if (s > 0u) {
            (void)exp_raw(ew, ",");
        }
        (void)exp_raw(ew, "{\"slotId\":");
        write_med_id_str(env, sl->id);
        char lbl[MED_LABEL_MAX + 1u];
        copy_bounded(lbl, sizeof(lbl), sl->label);
        (void)exp_raw(ew, ",\"label\":");
        (void)exp_json_str(ew, lbl);
        (void)exp_printf(ew, ",\"localMin\":%u,\"daysMask\":%u,\"enabled\":%u,\"items\":[",
                         (unsigned)sl->local_min, (unsigned)sl->days_mask, (unsigned)sl->enabled);
        const uint32_t ic = sl->item_count < MED_ITEMS_PER_SLOT_MAX ? sl->item_count
                                                                     : MED_ITEMS_PER_SLOT_MAX;
        for (uint32_t k = 0u; k < ic; ++k) {
            const med_item_t *it = &sl->items[k];
            char raw_name[MED_NAME_MAX + 1u], raw_dose[MED_DOSE_MAX + 1u];
            char out_name[MED_NAME_MAX + 16u], out_dose[MED_DOSE_MAX + 16u];
            copy_bounded(raw_name, sizeof(raw_name), it->name);
            copy_bounded(raw_dose, sizeof(raw_dose), it->dose);
            (void)pwrw_export_value_or_redact(env->redact, raw_name, out_name, sizeof(out_name));
            (void)pwrw_export_value_or_redact(env->redact, raw_dose, out_dose, sizeof(out_dose));
            if (k > 0u) {
                (void)exp_raw(ew, ",");
            }
            (void)exp_raw(ew, "{\"itemId\":");
            write_med_id_str(env, it->id);
            (void)exp_raw(ew, ",\"name\":");
            (void)exp_json_str(ew, out_name);
            (void)exp_raw(ew, ",\"dose\":");
            (void)exp_json_str(ew, out_dose);
            (void)exp_raw(ew, "}");
        }
        (void)exp_raw(ew, "]}");
    }
    (void)exp_raw(ew, "]},\"rem\":[");

    const uint32_t rem_n = ms->rem_count < MED_STORE_REM_MAX ? ms->rem_count : MED_STORE_REM_MAX;
    for (uint32_t i = 0u; i < rem_n; ++i) {
        const med_rem_entry_t *re = &ms->rem[i];
        if (i > 0u) {
            (void)exp_raw(ew, ",");
        }
        (void)exp_raw(ew, "{\"slotId\":");
        write_med_id_str(env, re->slot_id);
        (void)exp_printf(ew, ",\"promptCount\":%u,\"finished\":%u,\"nextPromptAtMs\":%" PRId64
                             ",\"snoozeUntilMs\":%" PRId64 ",\"lastPromptAtMs\":%" PRId64 "}",
                         (unsigned)re->prompt_count, (unsigned)re->finished,
                         re->next_prompt_at_ms, re->snooze_until_ms, re->last_prompt_at_ms);
    }
    (void)exp_raw(ew, "],\"events\":[");

    const uint32_t ev_n = ms->event_count < MED_STORE_MAX_EVENTS ? ms->event_count
                                                                  : MED_STORE_MAX_EVENTS;
    for (uint32_t i = 0u; i < ev_n; ++i) {
        const med_event_t *e = &ms->events[i];
        if (i > 0u) {
            (void)exp_raw(ew, ",");
        }
        (void)exp_printf(ew, "{\"seq\":%" PRIu32 ",\"status\":%u,\"auto\":%s,\"revision\":%" PRIu32
                             ",\"origin\":%u,\"updatedAtMs\":%" PRId64 ",\"updatedOffsetMin\":%d,"
                             "\"localDate\":",
                         e->seq, (unsigned)e->status, e->auto_flag ? "true" : "false",
                         e->revision, (unsigned)e->origin, e->updated_at_ms,
                         (int)e->updated_offset_min);
        char d[MED_DATE_LEN + 1u];
        copy_bounded(d, sizeof(d), e->local_date);
        (void)exp_json_str(ew, d);
        (void)exp_raw(ew, ",\"eventId\":");
        write_med_id_str(env, e->event_id);
        (void)exp_raw(ew, ",\"slotId\":");
        write_med_id_str(env, e->slot_id);
        (void)exp_raw(ew, ",\"itemId\":");
        write_med_id_str(env, e->item_id);
        (void)exp_raw(ew, "}");
    }
    (void)exp_raw(ew, "],\"nvsStats\":");
    nvs_stats_t ns;
    memset(&ns, 0, sizeof(ns));
    const esp_err_t ner = nvs_get_stats(NULL, &ns);
    if (ner == ESP_OK) {
        (void)exp_printf(ew, "{\"totalEntries\":%u,\"availableEntries\":%u,\"usedEntries\":%u,"
                             "\"freeEntries\":%u}}",
                         (unsigned)ns.total_entries, (unsigned)ns.available_entries,
                         (unsigned)ns.used_entries, (unsigned)ns.free_entries);
    } else {
        record_field_error(env->field_errs, &env->field_err_count, "medical_events.nvsStats",
                           (int32_t)ner);
        (void)exp_printf(ew, "{\"error\":%" PRId32 "}}", (int32_t)ner);
    }
#else
    (void)exp_raw(ew, "{\"inited\":false,\"supported\":false}\n");
#endif

    const bool cont = exp_finish_and_verify(ew, &env->mf[5]);
    env->mf[5].name = pwrw_export_fixed_filename(5u);
    sync_progress_counts(env->mf, 6u, false);
    return cont;
}

// ---------------- 可选文件 7：core_dump.elf（纯 ELF 字节流） ----------------

static bool write_file_core_dump(job_env_t *env)
{
    const core_plan_info_t *ci = &env->core;
    env->mf[6].name = "core_dump.elf";
    env->mf[6].ok = false;
    env->mf[6].bytes = 0u;
    env->mf[6].crc32 = 0u;
    env->mf[6].error_code = 0;

    if (!ci->plan_export) {
        if (ci->core_err) {
            env->mf[6].error_code = ci->error_code != 0 ? ci->error_code : (int32_t)ESP_FAIL;
            env->core_final_status = PWRW_CORE_ERROR;
        } else {
            env->core_final_status = PWRW_CORE_ABSENT;
        }
        sync_progress_counts(env->mf, PWRW_EXPORT_FIXED_DATA_COUNT, false);
        return true;
    }

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, "core_dump.elf");
    uint32_t sent = 0u;
    while (sent < ci->elf_len && !ew->aborted && !ew->io_failed) {
        const uint32_t rem = ci->elf_len - sent;
        const size_t want = rem > EXPORT_IO_CHUNK ? EXPORT_IO_CHUNK : (size_t)rem;
        if (esp_partition_read(ci->part, ci->elf_off + sent, ew->io_buf, want) != ESP_OK) {
            ew->io_failed = true;
            ew->err_code = (int32_t)ESP_FAIL;
            break;
        }
        if (!exp_write(ew, ew->io_buf, want)) {
            break;
        }
        sent += (uint32_t)want;
        touch_progress();
    }
    const bool cont = exp_finish_and_verify(ew, &env->mf[6]);
    env->core_final_status = env->mf[6].ok ? PWRW_CORE_PRESENT : PWRW_CORE_ERROR;
    uint32_t data_count = PWRW_EXPORT_FIXED_DATA_COUNT;
    sync_progress_counts(env->mf, data_count, false);
    return cont;
}

// ---------------- manifest.json 原子收尾与任务主流程 ----------------

static const char *ota_slot_str_now(void)
{
    const esp_partition_t *p = esp_ota_get_running_partition();
    if (p == NULL) {
        return "unknown";
    }
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        return "factory";
    }
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
        return "ota_0";
    }
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) {
        return "ota_1";
    }
    return p->label[0] != '\0' ? p->label : "unknown";
}

static void finalize_state(int st, int32_t last_err)
{
    const uint32_t now_ms = now_ms_u32();
    const uint32_t hwm_b = (uint32_t)uxTaskGetStackHighWaterMark(NULL) * (uint32_t)sizeof(StackType_t);
    portENTER_CRITICAL(&s_status_mux);
    s_st.state = st;
    if (last_err != 0) {
        s_st.last_error = last_err;
    }
    s_st.end_uptime_ms = now_ms;
    s_st.duration_ms = (uint32_t)(now_ms - s_st.start_uptime_ms);
    s_st.worker_stack_hwm_bytes = hwm_b;
    portEXIT_CRITICAL(&s_status_mux);
    __atomic_store_n(&s_state, st, __ATOMIC_RELEASE);
}

static void *scratch_carve(uint8_t *base, size_t cap, size_t *off, size_t size)
{
    if (off == NULL || *off > cap) {
        return NULL;
    }
    const size_t aligned = (*off + 15u) & ~(size_t)15u;
    if (aligned > cap || size > cap - aligned) {
        return NULL;
    }
    *off = aligned + size;
    return base + aligned;
}

static bool write_manifest_last(job_env_t *env)
{
    if (export_abort_kind_now() != 0) {
        return false;
    }
    pwrw_manifest_ota_t ota;
    fw_update_t *fw = buzz_fw_context();
    const fw_update_state_t ost = fw != NULL ? fw_update_state(fw) : FW_UPDATE_STATE_IDLE;
    const fw_update_error_t ole = fw != NULL ? fw_update_last_error(fw) : FW_UPDATE_OK;
    const char *ost_name = fw != NULL ? fw_update_state_name(ost) : "uninitialized";
    const char *ole_name = fw != NULL ? fw_update_error_name(ole) : "uninitialized";
    ota.state = (int32_t)ost;
    ota.state_name = ost_name != NULL ? ost_name : "unknown";
    ota.last_error = (int32_t)ole;
    ota.last_error_name = ole_name != NULL ? ole_name : "unknown";
    ota.busy = buzz_fw_busy();

    pwrw_manifest_in_t min;
    memset(&min, 0, sizeof(min));
    min.created_rtc_local = env->created_rtc;
    min.rtc_valid = env->rtc_valid;
    min.time_synced = env->time_synced;
    min.created_epoch_s = env->created_epoch_s;
    min.uptime_ms_at_manifest = now_ms_u32();
    min.redact_medication_names = env->redact;
    min.board = "2.16";
    min.device_name = buzz_ble_device_name() != NULL ? buzz_ble_device_name() : "";
    min.fw_version = FW_VERSION;
    min.fw_build = (uint32_t)FW_BUILD;
    min.idf_version = esp_get_idf_version();
    min.ota_slot = ota_slot_str_now();
    min.running_app_elf_sha256 = esp_app_get_elf_sha256_str();
    min.ota = ota;

    min.core.status = env->core_final_status;
    min.core.size_bytes = (env->core_final_status == PWRW_CORE_PRESENT) ? env->mf[6].bytes : 0u;
    min.core.task = env->core.task;
    min.core.pc = env->core.pc;
    min.core.exc_cause = env->core.exc_cause;
    min.core.panic_reason = env->core.panic_reason;
    min.core.crash_app_elf_sha256 = env->core.app_sha;

    min.log_ring.enabled = env->log_snap.enabled;
    min.log_ring.capacity_bytes = env->log_snap.capacity_bytes;
    min.log_ring.exported_bytes = env->log_exported_ring_bytes;
    min.log_ring.dropped_bytes_total = env->log_snap.dropped_bytes > UINT32_MAX
                                           ? UINT32_MAX : (uint32_t)env->log_snap.dropped_bytes;
    min.log_ring.isr_skipped_count = env->log_snap.isr_skipped_count;

    const uint32_t expected_data = env->core_final_status == PWRW_CORE_ABSENT
                                       ? PWRW_EXPORT_FIXED_DATA_COUNT
                                       : (PWRW_EXPORT_FIXED_DATA_COUNT + 1u);
    min.files = env->mf;
    min.file_count = expected_data;
    min.field_errors = env->field_err_count > 0u ? env->field_errs : NULL;
    min.field_error_count = env->field_err_count;

    if (pwrw_manifest_build_json(&min, env->manifest_buf, EXPORT_MANIFEST_BUF_SIZE) != 0) {
        portENTER_CRITICAL(&s_status_mux);
        s_st.manifest_written = false;
        portEXIT_CRITICAL(&s_status_mux);
        finalize_state(PWRW_EXPORT_ST_ERROR, (int32_t)ESP_ERR_INVALID_SIZE);
        return false;
    }

    exp_writer_t *ew = &env->ew;
    exp_open(ew, env->dir_path, "manifest.json");
    (void)exp_write(ew, env->manifest_buf, strlen(env->manifest_buf));
    pwrw_manifest_file_t m_manifest;
    memset(&m_manifest, 0, sizeof(m_manifest));
    m_manifest.name = "manifest.json";
    const bool cont = exp_finish_and_verify(ew, &m_manifest);
    if (!cont || ew->aborted || !m_manifest.ok) {
        // 写失败或被抢占时绝不留下可能被误认为完整的 manifest.json（此目录与文件均为本次新建）
        (void)remove(ew->path);
        portENTER_CRITICAL(&s_status_mux);
        s_st.manifest_written = false;
        portEXIT_CRITICAL(&s_status_mux);
        if (cont) {
            finalize_state(PWRW_EXPORT_ST_ERROR, m_manifest.error_code != 0 ? m_manifest.error_code
                                                                             : (int32_t)EIO);
            return false;
        }
        finalize_state(export_abort_kind_now() == 2 ? PWRW_EXPORT_ST_ABORTED_REC
                                                    : PWRW_EXPORT_ST_CANCELLED, 0);
        return false;
    }

    const uint32_t ok_data = pwrw_manifest_files_succeeded(&min);
    portENTER_CRITICAL(&s_status_mux);
    s_st.manifest_written = true;
    s_st.files_succeeded_data = ok_data;
    s_st.files_expected_data = expected_data;
    s_st.files_done = ok_data + 1u;
    s_st.files_total = expected_data + 1u;
    s_st.total_bytes += (uint32_t)strlen(env->manifest_buf);
    s_st.progress_pct = 100u;
    portEXIT_CRITICAL(&s_status_mux);
    finalize_state(pwrw_manifest_is_ok(&min) ? PWRW_EXPORT_ST_DONE : PWRW_EXPORT_ST_PARTIAL, 0);
    return true;
}

static void run_export_job(const pwrw_export_job_t *job)
{
    set_state_both(PWRW_EXPORT_ST_RUNNING);
    touch_progress();

    uint8_t *scratch = heap_caps_malloc(EXPORT_JOB_SCRATCH_BYTES,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (scratch == NULL) {
        finalize_state(PWRW_EXPORT_ST_ERROR, (int32_t)ESP_ERR_NO_MEM);
        return;
    }

    job_env_t *env = &s_env;
    memset(env, 0, sizeof(*env));
    size_t off = 0u;
#define CARVE_ONE(t_, field_, n_) do { \
        env->field_ = (t_ *)scratch_carve(scratch, EXPORT_JOB_SCRATCH_BYTES, &off, \
                                           sizeof(t_) * (size_t)(n_)); \
        if (env->field_ == NULL) { \
            free(scratch); \
            finalize_state(PWRW_EXPORT_ST_ERROR, (int32_t)ESP_ERR_NO_MEM); \
            return; \
        } \
    } while (0)
    CARVE_ONE(uint8_t, ew.io_buf, EXPORT_IO_CHUNK);
    CARVE_ONE(char, ew.fmt_buf, EXPORT_FMT_BUF_SIZE);
    CARVE_ONE(char, ew.esc, EXPORT_ESC_BUF_SIZE);
    CARVE_ONE(char, manifest_buf, EXPORT_MANIFEST_BUF_SIZE);
    CARVE_ONE(pwrw_bridge_snapshot_t, bs, 1u);
    CARVE_ONE(diag_boot_record_t, boot_arr, DIAG_HISTORY_CAPACITY);
    CARVE_ONE(diag_esp_power_slot_snap_t, pwr_slots, DIAG_POWER_SLOT_COUNT);
#ifdef BEECORD_HAS_MED
    CARVE_ONE(med_service_diag_snapshot_t, med_snap, 1u);
#endif
    CARVE_ONE(device_snapshot_t, dm_snap, 1u);
    CARVE_ONE(TaskStatus_t, task_arr, EXPORT_TASKS_MAX);
    CARVE_ONE(screen_lvgl_lp_trace_item_t, lp_trace, 32u);
    CARVE_ONE(buzz_audio_mic_event_t, mic_ev, 48u);
#undef CARVE_ONE

    env->redact = job->redact_names;
    for (uint32_t i = 0u; i < PWRW_EXPORT_FIXED_DATA_COUNT; ++i) {
        env->mf[i].name = pwrw_export_fixed_filename(i);
    }
    env->mf[6].name = "core_dump.elf";

    // 开写前完整门禁双查（含 FAT 剩余空间 >= 4MB；自身 export_running 不计入）
    pwrw_export_gate_in_t gin;
    collect_gate_in(&gin, true);
    gin.export_running = false;
    const pwrw_export_gate_t gate = pwrw_export_gate_check(&gin);
    if (gate != PWRW_EXPORT_GATE_OK) {
        portENTER_CRITICAL(&s_status_mux);
        s_st.block_gate = gate;
        portEXIT_CRITICAL(&s_status_mux);
        free(scratch);
        finalize_state(PWRW_EXPORT_ST_ERROR, (int32_t)gate);
        return;
    }

    // RTC 与目录名采集
    rtc_datetime_t dt;
    bool rtc_ok = false;
    rtc_pcf_clock_snapshot(&dt, &rtc_ok);
    char date_hms[32];
    date_hms[0] = '\0';
    if (rtc_ok && rtc_datetime_valid(&dt)) {
        env->rtc_valid = true;
        env->created_epoch_s = rtc_datetime_to_epoch(&dt);
        snprintf(date_hms, sizeof(date_hms), "%04u%02u%02u_%02u%02u%02u",
                 (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
                 (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
        snprintf(env->created_rtc, sizeof(env->created_rtc), "%04u-%02u-%02u %02u:%02u:%02u",
                 (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
                 (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    } else {
        env->created_epoch_s = -1;
    }
    env->time_synced = settings_get_time_context().synced != 0u;

    (void)pwrw_bridge_get_snapshot(env->bs);
    const uint32_t next_seq = diag_history_next_seq();
    uint32_t boot_seq = next_seq > 0u ? (next_seq - 1u) : 0u;
    if (env->bs->review_ready && env->bs->review_in.seq != 0u) {
        boot_seq = env->bs->review_in.seq;
    }
    probe_core_dump(&env->core);

    bool dir_ok = false;
    int32_t dir_err = 0;
    for (uint32_t collision = 0u; collision < 1000u; ++collision) {
        char cand[56];
        if (pwrw_export_make_dirname(env->rtc_valid ? date_hms : NULL, boot_seq,
                                     now_ms_u32() / 1000u, collision, cand, sizeof(cand)) != 0) {
            dir_err = (int32_t)ESP_FAIL;
            break;
        }
        char full[112];
        snprintf(full, sizeof(full), "%s/%s", BOARD_SD_MOUNT_POINT, cand);
        struct stat st;
        if (stat(full, &st) == 0) {
            continue; // 同名已存在，绝不覆盖，尝试 _2/_3...
        }
        if (mkdir(full, 0755) == 0) {
            copy_bounded(env->dir_name, sizeof(env->dir_name), cand);
            copy_bounded(env->dir_path, sizeof(env->dir_path), full);
            dir_ok = true;
            break;
        }
        if (errno == EEXIST) {
            continue;
        }
        dir_err = errno != 0 ? errno : (int32_t)EIO;
        break;
    }
    if (!dir_ok) {
        free(scratch);
        finalize_state(PWRW_EXPORT_ST_ERROR, dir_err != 0 ? dir_err : (int32_t)EIO);
        return;
    }

    const uint32_t expected_data = env->core.core_err
                                       ? (PWRW_EXPORT_FIXED_DATA_COUNT + 1u)
                                       : (env->core.plan_export ? (PWRW_EXPORT_FIXED_DATA_COUNT + 1u)
                                                                : PWRW_EXPORT_FIXED_DATA_COUNT);
    portENTER_CRITICAL(&s_status_mux);
    copy_bounded(s_st.dir_name, sizeof(s_st.dir_name), env->dir_name);
    copy_bounded(s_st.dir_path, sizeof(s_st.dir_path), env->dir_path);
    s_st.files_expected_data = expected_data;
    s_st.files_total = expected_data + 1u;
    s_st.redact_names = env->redact;
    portEXIT_CRITICAL(&s_status_mux);
    touch_progress();

    bool cont = write_file_boot_history(env);
    if (cont) cont = write_file_power_windows(env);
    if (cont) cont = write_file_runtime_logs(env);
    if (cont) cont = write_file_system_snapshot(env);
    if (cont) cont = write_file_module_counters(env);
    if (cont) cont = write_file_medical_events(env);
    if (cont) cont = write_file_core_dump(env);

    if (!cont || env->ew.aborted) {
        const int ak = env->ew.abort_kind != 0 ? env->ew.abort_kind : export_abort_kind_now();
        free(scratch);
        finalize_state(ak == 2 ? PWRW_EXPORT_ST_ABORTED_REC : PWRW_EXPORT_ST_CANCELLED, 0);
        ESP_LOGW(TAG, "export aborted state=%s dir=%s", pwrw_export_state_name(ak == 2 ?
                 PWRW_EXPORT_ST_ABORTED_REC : PWRW_EXPORT_ST_CANCELLED), env->dir_name);
        return;
    }

    (void)write_manifest_last(env);
    pwrw_export_status_t st_now;
    pwrw_export_esp_get_status(&st_now);
    ESP_LOGI(TAG, "export finished state=%s dir=%s files=%lu/%lu manifest=%d",
             pwrw_export_state_name(st_now.state), env->dir_name,
             (unsigned long)st_now.files_done, (unsigned long)st_now.files_total,
             st_now.manifest_written ? 1 : 0);
    free(scratch);
}

static void diag_worker_main(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "diag_worker persistent loop ready (stack 8KB internal)");
    for (;;) {
        pwrw_export_job_t job;
        if (xQueueReceive(s_worker_q, &job, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (job.kind == 1u) {
            if (job.fn != NULL) {
                job.fn(job.arg);
            }
            const uint32_t hwm_b = (uint32_t)uxTaskGetStackHighWaterMark(NULL) * (uint32_t)sizeof(StackType_t);
            portENTER_CRITICAL(&s_status_mux);
            s_st.worker_stack_hwm_bytes = hwm_b;
            portEXIT_CRITICAL(&s_status_mux);
            continue;
        }
        if (__atomic_load_n(&s_state, __ATOMIC_ACQUIRE) != PWRW_EXPORT_ST_QUEUED) {
            continue;
        }
        if (__atomic_load_n(&s_cancel_req, __ATOMIC_RELAXED)) {
            finalize_state(PWRW_EXPORT_ST_CANCELLED, 0);
            continue;
        }
        run_export_job(&job);
        // 任务结束后若本轮曾被取消标志置位（已收尾）清理之，不影响下一轮 request_start 复位
    }
}
