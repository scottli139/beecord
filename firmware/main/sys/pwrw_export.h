// W2 全量诊断导出纯逻辑：CRC32、JSON 转义、目录/文件名白名单、脱敏与 manifest JSON 构造。
// 零 esp_* 依赖、零 malloc；规格见 WIDGET_W2_POWER_DIAG_PLAN.md §7（含 manifest 计数口径注释）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PWRW_EXPORT_FIXED_DATA_COUNT 6u
#define PWRW_EXPORT_SCHEMA_VERSION 1u

typedef enum {
    PWRW_CORE_ABSENT = 0,   // 无有效历史 core dump（正常，不计入预期文件）
    PWRW_CORE_PRESENT,      // 已成功导出 core_dump.elf
    PWRW_CORE_ERROR         // 应有 core dump 但校验或读取失败（计 partial）
} pwrw_core_status_t;

typedef struct {
    const char *name;       // 白名单数据文件名（不含 manifest.json 自身）
    bool ok;                // 写入 fsync 后回读 CRC32 一致
    uint32_t bytes;
    uint32_t crc32;
    int32_t error_code;     // ok=false 时记录错误码，ok=true 写 0
} pwrw_manifest_file_t;

typedef struct {
    int32_t state;
    const char *state_name;
    int32_t last_error;
    const char *last_error_name;
    bool busy;
} pwrw_manifest_ota_t;

typedef struct {
    pwrw_core_status_t status;
    uint32_t size_bytes;
    const char *task;
    uint32_t pc;
    uint32_t exc_cause;
    const char *panic_reason;
    const char *crash_app_elf_sha256;
} pwrw_manifest_core_t;

typedef struct {
    bool enabled;
    uint32_t capacity_bytes;
    uint32_t exported_bytes;
    uint32_t dropped_bytes_total;
    uint32_t isr_skipped_count;
} pwrw_manifest_log_ring_t;

typedef struct {
    const char *section;
    int32_t error_code;
} pwrw_manifest_field_err_t;

typedef struct {
    const char *created_rtc_local;      // NULL 或空串写 "unknown"
    bool rtc_valid;
    bool time_synced;
    int64_t created_epoch_s;
    uint32_t uptime_ms_at_manifest;
    bool redact_medication_names;
    const char *board;
    const char *device_name;
    const char *fw_version;
    uint32_t fw_build;
    const char *idf_version;
    const char *ota_slot;
    const char *running_app_elf_sha256;
    pwrw_manifest_ota_t ota;
    pwrw_manifest_core_t core;
    pwrw_manifest_log_ring_t log_ring;
    const pwrw_manifest_file_t *files;  // 数据文件数组（不含 manifest.json 自身）
    uint32_t file_count;                // core.status==ABSENT 时为 6，否则为 7
    const pwrw_manifest_field_err_t *field_errors;
    uint32_t field_error_count;
} pwrw_manifest_in_t;

// 固定 6 个数据文件名（顺序与 PLAN §7.2 表 1..6 完全一致）：idx 0..5 有效，其余返回 NULL。
const char *pwrw_export_fixed_filename(uint32_t idx);
bool pwrw_export_is_known_filename(const char *name);      // 含可选 core_dump.elf 与最后写的 manifest.json
bool pwrw_export_is_optional_filename(const char *name);   // core_dump.elf 与 medical_events.json
bool pwrw_export_is_safe_dirname(const char *name);        // DIAG_ 开头且全为 [A-Za-z0-9_]，长度 5..48

// 校验灰度串口/读取接口的相对路径白名单（防路径穿越；manifest.json 也在白名单内可读）。
bool pwrw_export_is_allowed_bundle_file(const char *dir_name, const char *file_name);

// CRC32（IEEE 802.3，0xEDB88320，与 diag_power.c 及 Python zlib.crc32 一致）。
uint32_t pwrw_crc32_begin(void);
uint32_t pwrw_crc32_update(uint32_t crc, const void *data, size_t len);
uint32_t pwrw_crc32_end(uint32_t crc);
uint32_t pwrw_crc32(const void *data, size_t len);

// JSON 字符串内容转义（不含外层引号）：成功返回写入字节数（不含 NUL），失败返回 -1 并置 dst[0]='\0'。
int pwrw_json_escape(char *dst, size_t cap, const char *src);

// 药名/剂量脱敏或原文拷贝：失败（NULL/容量不足）返回 -1。
int pwrw_export_value_or_redact(bool redact, const char *src, char *dst, size_t cap);

// 目录名生成：collision_index=0 不加后缀，1 加 "_2"，2 加 "_3"…；date_hms 须为 "YYYYMMDD_HHMMSS" 或 NULL（回退 BOOT 命名）。
int pwrw_export_make_dirname(const char *date_hms, uint32_t boot_seq, uint32_t uptime_s,
                             uint32_t collision_index, char *out, size_t cap);

#define PWRW_EXPORT_MIN_FREE_BYTES ((uint64_t)4u * 1024u * 1024u)

typedef enum {
    PWRW_EXPORT_GATE_OK = 0,
    PWRW_EXPORT_GATE_NO_SD,
    PWRW_EXPORT_GATE_LOW_SPACE,
    PWRW_EXPORT_GATE_REC_BUSY,
    PWRW_EXPORT_GATE_OTA_BUSY,
    PWRW_EXPORT_GATE_DL_BUSY,
    PWRW_EXPORT_GATE_FORMAT_BUSY,
    PWRW_EXPORT_GATE_EXPORT_RUNNING,
    PWRW_EXPORT_GATE_PSLOG_RUNNING
} pwrw_export_gate_t;

typedef struct {
    bool sd_mounted;
    bool format_busy;
    uint64_t sd_free_bytes;
    bool rec_busy;
    bool ota_busy;
    bool dl_busy;
    bool export_running;
    bool pslog_running;
} pwrw_export_gate_in_t;

// 导出启动硬门禁（后台与 worker 开写前双查共用）：优先级 运行中导出 > 格式化 > 无卡 > 录音 > OTA > 同步 > 空间 > pslog。
pwrw_export_gate_t pwrw_export_gate_check(const pwrw_export_gate_in_t *in);
const char *pwrw_export_gate_name(pwrw_export_gate_t gate); // 英文短标识（日志/串口状态用）

// manifest 计数与状态推导（数据文件口径，不含 manifest.json 自身）。
uint32_t pwrw_manifest_files_expected(const pwrw_manifest_in_t *in);
uint32_t pwrw_manifest_files_succeeded(const pwrw_manifest_in_t *in);
bool pwrw_manifest_is_ok(const pwrw_manifest_in_t *in);

// 生成完整 manifest.json：成功 0；NULL/缓冲不足 -1；file_count 与 core.status 不匹配 -2。
int pwrw_manifest_build_json(const pwrw_manifest_in_t *in, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
