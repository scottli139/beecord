// 用药提醒固件后端服务（med_service.h，W1 T2.2）。
// 硬件无关核心：状态机、1 Hz tick、动作、BLE 命令分发、录音期延迟落盘、
// 时间护栏（TIME_SET 钩子）、提醒簿记与 UI 快照构建。
// 目标端（ESP_PLATFORM）在同一实现文件内提供 FreeRTOS 任务/队列/互斥锁、
// RTC/录音/提示音/NVS 钩子与 med_service_start()；宿主单测注入时钟与存储回调。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "med_model.h"
#include "med_snapshot.h"
#include "med_store.h"
#include "rtc.h"

#define MED_ACTION_ITEM_ALL 0xFFu
#define MED_ACTION_FLAG_IDS 0x01u // 使用 slot_id/item_id 定位（已移除项的回改）

typedef enum {
    MED_ACTION_TAKEN = 0,   // 全部未终态项或单项打卡（已有终态项时为回改）
    MED_ACTION_SKIPPED = 1, // 同上：跳过
    MED_ACTION_SNOOZE = 2,  // 整个 occurrence 稍后 10 分钟
} med_action_kind_t;

typedef struct {
    uint8_t kind;       // med_action_kind_t
    uint8_t slot_index; // 计划时段下标（0..slot_count-1；FLAG_IDS 时忽略）
    uint8_t item_index; // MED_ACTION_ITEM_ALL 或 0..item_count-1
    uint8_t flags;      // MED_ACTION_FLAG_IDS
    uint8_t slot_id[MED_ID_BYTES];
    uint8_t item_id[MED_ID_BYTES];
} med_action_t;

// 注入时钟样本（宿主测试可逐字段控制；目标端由 rtc_pcf/clock service/settings 填入）
typedef struct {
    bool rtc_valid;          // RTC 快照有效（非振荡器停止/读失败）
    bool time_synced;        // settings_time_context.synced（曾成功 TIME_SET）
    int16_t utc_offset_min;  // settings_time_context.utc_offset_min
    rtc_datetime_t local;    // RTC 本地日历时间
    int64_t uptime_ms;       // 单调时钟（毫秒）
} med_service_clock_t;

typedef struct {
    void *ctx;
    void (*read_clock)(void *ctx, med_service_clock_t *out);
    bool (*recorder_busy)(void *ctx); // true = 录音或暂停（延迟落盘 + 静音）
    bool (*fw_busy)(void *ctx);       // true = OTA 接收/校验（写命令回 4009）
    int64_t (*get_last_trusted_ms)(void *ctx);
    void (*set_last_trusted_ms)(void *ctx, int64_t epoch_ms);
    void (*publish)(void *ctx, const med_snapshot_t *snap);
    void (*play_medication_beep)(void *ctx); // 仅在非录音/暂停时调用
} med_service_hooks_t;

// REPL `med status` 只读快照（不含药品名）
typedef struct {
    uint32_t store_epoch;
    uint32_t plan_version;
    uint32_t buffered_count;
    uint32_t today_count;
    uint32_t unsaved_count;
    uint32_t max_seq;
    uint32_t acked_seq;
    uint32_t oldest_seq;
    uint32_t dropped;
    bool time_valid;
    bool time_suspect;
    bool has_plan;
    uint8_t rem_count;
    struct {
        uint8_t slot_id[MED_ID_BYTES];
        uint8_t prompt_count;
        uint8_t finished;
        uint8_t snoozed;
    } rem[MED_STORE_REM_MAX];
} med_service_status_t;

// 初始化（绑定底层存储与钩子；重置运行态并装载持久态）。可重复调用（宿主单测）。
void med_service_init(const med_store_io_t *io, void *io_ctx, const med_service_hooks_t *hooks);

// 目标端：打开 NVS 适配、创建动作队列/互斥锁/任务（prio 2、4 KB）并启动。
// 宿主返回 -1（不创建 RTOS 任务）。
int med_service_start(void);

// BLE MED_* 命令处理（线程安全；返回响应 JSON 字节数，<0 = 调用方/内部错误）。
int med_service_handle_command(uint8_t req_type, const uint8_t *payload, uint32_t length,
                               uint8_t *resp, size_t resp_cap);

// 1 Hz tick（目标端由 med 任务调用；宿主测试直接调用注入时钟）。
void med_service_tick(void);

// 动作投递：目标端入队由 med 任务串行执行；宿主测试同步执行。
// 返回 0 成功，<0 拒绝（invalid / busy / storage）。
int med_service_post_action(const med_action_t *action);

// 立即执行动作（持锁；目标端动作任务与宿主测试共用）。
int med_service_apply_action(const med_action_t *action);

// TIME_SET 成功钩子：清除时间可疑标记、更新 lastTrustedEpochMs、按新时间重推当前本地日。
void med_service_notify_time_set(int64_t epoch_ms, const rtc_datetime_t *local,
                                 int utc_offset_min);

// 只读状态（REPL / 调试）
void med_service_get_status(med_service_status_t *out);

// 录音停止后一次性"有待处理的用药提醒"标志消费/清除
void med_service_clear_alert_pending(void);

// 仅 RAM 诊断抑制提醒亮屏/浮层显示与提醒提示音（不改状态机/次数/计划/事件/NVS），
// 默认 false、重启失效；pwr slog 记录期间自动开启并在停止时恢复原值。
void med_service_diag_set_suppress(bool suppress);
bool med_service_diag_suppressed(void);

// 诊断导出只读快照（调用方分配，锁内仅 memcpy 原始结构，不做任何 NVS/SD I/O）：
// events 按存储分片顺序排列（每条自带 seq），不含写盘 scratch。
typedef struct {
    bool inited;
    char local_date[MED_DATE_LEN + 1];
    bool time_valid;
    bool time_suspect;
    bool last_save_ok;
    uint32_t unsaved_count;
    uint32_t today_count;
    med_plan_t plan;
    med_store_meta_t meta;
    uint8_t rem_count;
    med_rem_entry_t rem[MED_STORE_REM_MAX];
    uint32_t event_count;
    med_event_t events[MED_STORE_MAX_EVENTS];
} med_service_diag_snapshot_t;

void med_service_diag_copy_snapshot(med_service_diag_snapshot_t *out);

#ifdef BEECORD_HAS_PWR_WIDGET
// W2 体检 1Hz 提醒沿监测专用：svc_lock 内只拷 rem_count 与各 slot 的 prompt_count（约百余字节），
// 不调用 refresh_time_locked（避免 read_clock 触发 RTC I²C）、不碰 NVS/SD/事件数组。
typedef struct {
    uint8_t count;
    struct {
        uint8_t slot_id[MED_ID_BYTES];
        uint8_t prompt_count;
    } items[MED_STORE_REM_MAX];
} med_diag_rem_prompts_t;

void med_service_diag_copy_rem_prompts(med_diag_rem_prompts_t *out);
#endif

#ifdef __cplusplus
}
#endif
