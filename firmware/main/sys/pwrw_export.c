#include "pwrw_export.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *const FIXED_FILES[PWRW_EXPORT_FIXED_DATA_COUNT] = {
    "boot_history.jsonl",
    "power_windows.jsonl",
    "runtime_logs.txt",
    "system_snapshot.json",
    "module_counters.json",
    "medical_events.json",
};

const char *pwrw_export_fixed_filename(uint32_t idx)
{
    return idx < PWRW_EXPORT_FIXED_DATA_COUNT ? FIXED_FILES[idx] : NULL;
}

bool pwrw_export_is_known_filename(const char *name)
{
    if (name == NULL) {
        return false;
    }
    for (uint32_t i = 0u; i < PWRW_EXPORT_FIXED_DATA_COUNT; ++i) {
        if (strcmp(name, FIXED_FILES[i]) == 0) {
            return true;
        }
    }
    return strcmp(name, "core_dump.elf") == 0 || strcmp(name, "manifest.json") == 0;
}

bool pwrw_export_is_optional_filename(const char *name)
{
    if (name == NULL) {
        return false;
    }
    return strcmp(name, "core_dump.elf") == 0 || strcmp(name, "medical_events.json") == 0;
}

bool pwrw_export_is_safe_dirname(const char *name)
{
    if (name == NULL) {
        return false;
    }
    const size_t len = strlen(name);
    if (len < 5u || len > 48u || strncmp(name, "DIAG_", 5) != 0) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        const char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

bool pwrw_export_is_allowed_bundle_file(const char *dir_name, const char *file_name)
{
    return pwrw_export_is_safe_dirname(dir_name) && pwrw_export_is_known_filename(file_name);
}

uint32_t pwrw_crc32_begin(void)
{
    return 0xFFFFFFFFu;
}

uint32_t pwrw_crc32_update(uint32_t crc, const void *data, size_t len)
{
    if (data == NULL) {
        return crc;
    }
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= p[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            const uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc;
}

uint32_t pwrw_crc32_end(uint32_t crc)
{
    return ~crc;
}

uint32_t pwrw_crc32(const void *data, size_t len)
{
    return pwrw_crc32_end(pwrw_crc32_update(pwrw_crc32_begin(), data, len));
}

typedef struct {
    char *buf;
    size_t cap;
    size_t used;
    bool ovf;
} writer_t;

static void w_raw(writer_t *w, const char *s, size_t n)
{
    if (w->ovf) {
        return;
    }
    if (w->used + n >= w->cap) {
        w->ovf = true;
        if (w->cap > 0u) {
            w->buf[0] = '\0';
        }
        return;
    }
    if (n > 0u) {
        memcpy(w->buf + w->used, s, n);
        w->used += n;
        w->buf[w->used] = '\0';
    }
}

static void w_str(writer_t *w, const char *s)
{
    if (s != NULL) {
        w_raw(w, s, strlen(s));
    }
}

static void w_fmt(writer_t *w, const char *fmt, ...)
{
    if (w->ovf) {
        return;
    }
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        w->ovf = true;
        if (w->cap > 0u) {
            w->buf[0] = '\0';
        }
        return;
    }
    w_raw(w, tmp, (size_t)n);
}

static void w_json_string(writer_t *w, const char *src)
{
    w_str(w, "\"");
    if (src != NULL) {
        for (const unsigned char *p = (const unsigned char *)src; *p != '\0'; ++p) {
            const unsigned char c = *p;
            switch (c) {
            case '"': w_str(w, "\\\""); break;
            case '\\': w_str(w, "\\\\"); break;
            case '\b': w_str(w, "\\b"); break;
            case '\f': w_str(w, "\\f"); break;
            case '\n': w_str(w, "\\n"); break;
            case '\r': w_str(w, "\\r"); break;
            case '\t': w_str(w, "\\t"); break;
            default:
                if (c < 0x20u) {
                    w_fmt(w, "\\u%04x", (unsigned)c);
                } else {
                    char one[2] = {(char)c, '\0'};
                    w_raw(w, one, 1u);
                }
                break;
            }
        }
    }
    w_str(w, "\"");
}

int pwrw_json_escape(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u || src == NULL) {
        if (dst != NULL && cap > 0u) {
            dst[0] = '\0';
        }
        return -1;
    }
    writer_t w = {dst, cap, 0u, false};
    for (const unsigned char *p = (const unsigned char *)src; *p != '\0'; ++p) {
        const unsigned char c = *p;
        switch (c) {
        case '"': w_str(&w, "\\\""); break;
        case '\\': w_str(&w, "\\\\"); break;
        case '\b': w_str(&w, "\\b"); break;
        case '\f': w_str(&w, "\\f"); break;
        case '\n': w_str(&w, "\\n"); break;
        case '\r': w_str(&w, "\\r"); break;
        case '\t': w_str(&w, "\\t"); break;
        default:
            if (c < 0x20u) {
                w_fmt(&w, "\\u%04x", (unsigned)c);
            } else {
                char one[2] = {(char)c, '\0'};
                w_raw(&w, one, 1u);
            }
            break;
        }
    }
    if (w.ovf) {
        dst[0] = '\0';
        return -1;
    }
    return (int)w.used;
}

int pwrw_export_value_or_redact(bool redact, const char *src, char *dst, size_t cap)
{
    if (dst == NULL || cap == 0u || (!redact && src == NULL)) {
        if (dst != NULL && cap > 0u) {
            dst[0] = '\0';
        }
        return -1;
    }
    const char *out_s = redact ? "<redacted>" : src;
    const size_t n = strlen(out_s);
    if (n >= cap) {
        dst[0] = '\0';
        return -1;
    }
    memcpy(dst, out_s, n + 1u);
    return (int)n;
}

static bool is_valid_date_hms(const char *s)
{
    if (s == NULL || strlen(s) != 15u || s[8] != '_') {
        return false;
    }
    for (size_t i = 0u; i < 15u; ++i) {
        if (i == 8u) {
            continue;
        }
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    return true;
}

int pwrw_export_make_dirname(const char *date_hms, uint32_t boot_seq, uint32_t uptime_s,
                             uint32_t collision_index, char *out, size_t cap)
{
    if (out == NULL || cap == 0u) {
        return -1;
    }
    out[0] = '\0';
    char base[64];
    if (date_hms != NULL && is_valid_date_hms(date_hms)) {
        (void)snprintf(base, sizeof(base), "DIAG_%s", date_hms);
    } else {
        (void)snprintf(base, sizeof(base), "DIAG_BOOT%u_U%u", (unsigned)boot_seq, (unsigned)uptime_s);
    }
    int n;
    if (collision_index == 0u) {
        n = snprintf(out, cap, "%s", base);
    } else {
        n = snprintf(out, cap, "%s_%u", base, (unsigned)(collision_index + 1u));
    }
    if (n < 0 || (size_t)n >= cap || !pwrw_export_is_safe_dirname(out)) {
        out[0] = '\0';
        return -1;
    }
    return 0;
}

pwrw_export_gate_t pwrw_export_gate_check(const pwrw_export_gate_in_t *in)
{
    if (in == NULL) {
        return PWRW_EXPORT_GATE_NO_SD;
    }
    if (in->export_running) {
        return PWRW_EXPORT_GATE_EXPORT_RUNNING;
    }
    if (in->format_busy) {
        return PWRW_EXPORT_GATE_FORMAT_BUSY;
    }
    if (!in->sd_mounted) {
        return PWRW_EXPORT_GATE_NO_SD;
    }
    if (in->rec_busy) {
        return PWRW_EXPORT_GATE_REC_BUSY;
    }
    if (in->ota_busy) {
        return PWRW_EXPORT_GATE_OTA_BUSY;
    }
    if (in->dl_busy) {
        return PWRW_EXPORT_GATE_DL_BUSY;
    }
    if (in->sd_free_bytes < PWRW_EXPORT_MIN_FREE_BYTES) {
        return PWRW_EXPORT_GATE_LOW_SPACE;
    }
    if (in->pslog_running) {
        return PWRW_EXPORT_GATE_PSLOG_RUNNING;
    }
    return PWRW_EXPORT_GATE_OK;
}

const char *pwrw_export_gate_name(pwrw_export_gate_t gate)
{
    static const char *const names[] = {
        "ok", "no_sd", "low_space", "rec_busy", "ota_busy",
        "dl_busy", "format_busy", "export_running", "pslog_running",
    };
    return (unsigned)gate < sizeof(names) / sizeof(names[0]) ? names[gate] : "unknown";
}

uint32_t pwrw_manifest_files_expected(const pwrw_manifest_in_t *in)
{
    if (in == NULL) {
        return 0u;
    }
    return in->core.status == PWRW_CORE_ABSENT ? PWRW_EXPORT_FIXED_DATA_COUNT
                                              : (PWRW_EXPORT_FIXED_DATA_COUNT + 1u);
}

uint32_t pwrw_manifest_files_succeeded(const pwrw_manifest_in_t *in)
{
    if (in == NULL || in->files == NULL) {
        return 0u;
    }
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < in->file_count; ++i) {
        if (in->files[i].ok) {
            ++n;
        }
    }
    return n;
}

bool pwrw_manifest_is_ok(const pwrw_manifest_in_t *in)
{
    if (in == NULL || in->core.status == PWRW_CORE_ERROR) {
        return false;
    }
    if (in->field_error_count > 0u) {
        return false;
    }
    if (in->file_count != pwrw_manifest_files_expected(in)) {
        return false;
    }
    return pwrw_manifest_files_succeeded(in) == pwrw_manifest_files_expected(in);
}

static bool two_sha_differ(const char *a, const char *b)
{
    return a != NULL && b != NULL && a[0] != '\0' && b[0] != '\0' && strcmp(a, b) != 0;
}

int pwrw_manifest_build_json(const pwrw_manifest_in_t *in, char *out, size_t cap)
{
    if (in == NULL || out == NULL || cap == 0u) {
        return -1;
    }
    if (in->file_count != pwrw_manifest_files_expected(in) || (in->file_count > 0u && in->files == NULL)) {
        return -2;
    }
    writer_t w = {out, cap, 0u, false};
    out[0] = '\0';

    w_str(&w, "{\"schemaVersion\":1,\"bundleKind\":\"beecord-diag-bundle\",\"status\":");
    w_json_string(&w, pwrw_manifest_is_ok(in) ? "ok" : "partial");
    w_str(&w, ",\"createdRtcLocal\":");
    w_json_string(&w, (in->created_rtc_local != NULL && in->created_rtc_local[0] != '\0')
                          ? in->created_rtc_local : "unknown");
    w_fmt(&w, ",\"createdEpochS\":%lld,\"rtcValid\":%s,\"timeSynced\":%s,\"uptimeMsAtManifest\":%u",
          (long long)in->created_epoch_s, in->rtc_valid ? "true" : "false",
          in->time_synced ? "true" : "false", (unsigned)in->uptime_ms_at_manifest);
    w_fmt(&w, ",\"redactMedicationNames\":%s,\"board\":", in->redact_medication_names ? "true" : "false");
    w_json_string(&w, in->board);
    w_str(&w, ",\"deviceName\":");
    w_json_string(&w, in->device_name);

    w_str(&w, ",\"firmware\":{\"version\":");
    w_json_string(&w, in->fw_version);
    w_fmt(&w, ",\"build\":%u,\"idfVersion\":", (unsigned)in->fw_build);
    w_json_string(&w, in->idf_version);
    w_str(&w, ",\"otaSlot\":");
    w_json_string(&w, in->ota_slot);
    w_str(&w, "},\"runningAppElfSha256\":");
    w_json_string(&w, in->running_app_elf_sha256);

    w_fmt(&w, ",\"ota\":{\"state\":%d,\"stateName\":", (int)in->ota.state);
    w_json_string(&w, in->ota.state_name);
    w_fmt(&w, ",\"lastError\":%d,\"lastErrorName\":", (int)in->ota.last_error);
    w_json_string(&w, in->ota.last_error_name);
    w_fmt(&w, ",\"busy\":%s}", in->ota.busy ? "true" : "false");

    const char *core_st = in->core.status == PWRW_CORE_PRESENT ? "present"
                          : (in->core.status == PWRW_CORE_ERROR ? "error" : "absent");
    w_str(&w, ",\"coreDump\":{\"status\":");
    w_json_string(&w, core_st);
    const char *note_str = "请用 crashAppElfSha256 匹配的固件 ELF 解析";
    if (in->core.status == PWRW_CORE_ABSENT) {
        note_str = "无历史有效崩溃转储（正常）";
    } else if (in->core.status == PWRW_CORE_ERROR) {
        note_str = "崩溃转储校验或读取失败未导出（partial）";
    } else if (two_sha_differ(in->running_app_elf_sha256, in->core.crash_app_elf_sha256)) {
        note_str = "崩溃 ELF 与当前运行 ELF sha256 不同，请用崩溃版本固件 ELF 解析";
    }
    w_fmt(&w, ",\"sizeBytes\":%u,\"task\":", (unsigned)in->core.size_bytes);
    w_json_string(&w, in->core.task);
    w_fmt(&w, ",\"pc\":%u,\"excCause\":%u,\"panicReason\":", (unsigned)in->core.pc, (unsigned)in->core.exc_cause);
    w_json_string(&w, in->core.panic_reason);
    w_str(&w, ",\"crashAppElfSha256\":");
    w_json_string(&w, in->core.crash_app_elf_sha256);
    w_str(&w, ",\"note\":");
    w_json_string(&w, note_str);
    w_str(&w, "}");

    w_fmt(&w, ",\"logRing\":{\"enabled\":%s,\"capacityBytes\":%u,\"exportedBytes\":%u,"
              "\"droppedBytesTotal\":%u,\"isrSkippedCount\":%u}",
          in->log_ring.enabled ? "true" : "false", (unsigned)in->log_ring.capacity_bytes,
          (unsigned)in->log_ring.exported_bytes, (unsigned)in->log_ring.dropped_bytes_total,
          (unsigned)in->log_ring.isr_skipped_count);

    w_fmt(&w, ",\"countScope\":\"data_files_excluding_manifest\",\"filesExpected\":%u,\"filesSucceeded\":%u",
          (unsigned)pwrw_manifest_files_expected(in), (unsigned)pwrw_manifest_files_succeeded(in));

    w_str(&w, ",\"optionalFiles\":[\"core_dump.elf\",\"medical_events.json\"]");
    w_str(&w, ",\"files\":[");
    for (uint32_t i = 0u; i < in->file_count; ++i) {
        if (i > 0u) {
            w_str(&w, ",");
        }
        const pwrw_manifest_file_t *f = &in->files[i];
        w_str(&w, "{\"name\":");
        w_json_string(&w, f->name);
        w_str(&w, ",\"status\":");
        w_json_string(&w, f->ok ? "ok" : "error");
        w_fmt(&w, ",\"bytes\":%u,\"crc32\":%u,\"error\":%d}",
              (unsigned)f->bytes, (unsigned)f->crc32, (int)(f->ok ? 0 : f->error_code));
    }
    w_str(&w, "],\"fieldErrors\":[");
    for (uint32_t i = 0u; i < in->field_error_count; ++i) {
        if (i > 0u) {
            w_str(&w, ",");
        }
        w_str(&w, "{\"section\":");
        w_json_string(&w, in->field_errors[i].section);
        w_fmt(&w, ",\"errorCode\":%d}", (int)in->field_errors[i].error_code);
    }
    w_str(&w, "],\"warnings\":[");

    bool first_w = true;
    if (in->core.status == PWRW_CORE_PRESENT &&
        two_sha_differ(in->running_app_elf_sha256, in->core.crash_app_elf_sha256)) {
        w_json_string(&w, "core_dump 为旧版本固件崩溃遗留，与当前运行 ELF sha256 不同，解析时须匹配崩溃版本");
        first_w = false;
    }
    if (in->log_ring.dropped_bytes_total > 0u) {
        if (!first_w) {
            w_str(&w, ",");
        }
        w_json_string(&w, "运行日志环存在覆盖丢弃，覆盖起点与丢弃字节数见 runtime_logs.txt 头注");
        first_w = false;
    }
    if (in->core.status == PWRW_CORE_ERROR) {
        if (!first_w) {
            w_str(&w, ",");
        }
        w_json_string(&w, "core_dump 未能导出，如问题与崩溃相关建议重试或接串口导出");
    }
    w_str(&w, "]}");

    if (w.ovf) {
        out[0] = '\0';
        return -1;
    }
    return 0;
}
