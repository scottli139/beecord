// 用药提醒 UI 快照结构（med_snapshot.h，W1 T2.5）。
// 独立于 device_model 主通道的定长子通道（≤2 KB，目标端放 PSRAM）：med 服务
// 构建并发布，LVGL 100 ms 泵按值拷贝；不暴露药品 ID 以外的内部错误术语。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MED_SNAPSHOT_SLOTS 6u
#define MED_SNAPSHOT_ITEMS 4u
#define MED_SNAPSHOT_REMOVED_MAX 6u
#define MED_SNAPSHOT_STATUS_NONE 0xFFu
#define MED_SNAPSHOT_SNOOZE_NONE 0xFFFFu

// item flags
#define MED_SNAP_ITEM_AUTO 0x01u     // auto=true（自动 missed）
#define MED_SNAP_ITEM_UNSAVED 0x02u  // 录音期未落盘
// slot flags
#define MED_SNAP_SLOT_DISABLED 0x01u // 已停用（计划保留）
#define MED_SNAP_SLOT_REMOVED 0x02u  // 计划已移除（仅历史事件展示）
#define MED_SNAP_SLOT_SNOOZE_LIMIT 0x04u  // 稍后不可用：已达 4 次上限
#define MED_SNAP_SLOT_SNOOZE_WINDOW 0x08u // 稍后不可用：即将记为错过
#define MED_SNAP_SLOT_CROSS_DAY 0x10u     // 跨午夜宽限（属于 date_label）
// global flags
#define MED_SNAP_FLAG_PLAN_UPDATED 0x01u
#define MED_SNAP_FLAG_TIME_CHANGED 0x02u

typedef struct {
    uint32_t updated_at_s; // UTC 秒（0=无事件）；2038 安全范围内用 32 位
    char name[33];         // UTF-8 ≤32 字节 + NUL
    char dose[17];         // UTF-8 ≤16 字节 + NUL
    uint8_t status;        // 0xFF=无终态，否则 med_status_t
    uint8_t flags;
} med_snapshot_item_t; // 56 B

typedef struct {
    char label[25]; // UTF-8 ≤24 字节 + NUL
    char local_time[6];
    char date_label[6]; // 跨天归属 "MM-DD"；非跨天为空串
    uint16_t snooze_at_min; // 稍后再次提醒的本地分钟（0..1439；NONE=无）
    uint8_t days_mask;
    uint8_t enabled;
    uint8_t active_today;
    uint8_t agg; // med_agg_t
    uint8_t final_count;
    uint8_t item_count;
    uint8_t prompt_count;
    uint8_t finished;
    uint8_t snoozed;
    uint8_t flags;
    med_snapshot_item_t items[MED_SNAPSHOT_ITEMS];
} med_snapshot_slot_t;

// 今日有事件但当前计划已移除（或项已移除）的补充行：只有 ID 与状态，无药品名
typedef struct {
    uint8_t slot_id[16];
    uint8_t item_id[16];
    uint32_t updated_at_s;
    uint8_t status;
    uint8_t flags;
} med_snapshot_removed_t; // 40 B

typedef struct {
    uint32_t generation; // 子通道自有序号（每次 publish 递增）
    uint32_t store_epoch;
    uint32_t plan_version;
    char plan_digest[9]; // 8 位小写 hex + NUL
    uint8_t time_valid;
    uint8_t time_suspect;
    uint8_t has_plan;
    uint8_t slot_count;
    char local_date[11];
    char local_time[6];
    uint8_t weekday;       // 0=周一..6=周日
    uint8_t recording;     // 录音或暂停中（提示音静音标识）
    uint8_t prompt_active; // 存在到点未处理提醒
    int8_t prompt_slot;    // 当前提醒对应计划下标；-1=无
    uint8_t alert_pending; // 录音停止后一次性的"有待处理的用药提醒"
    uint8_t flags;         // MED_SNAP_FLAG_*
    uint8_t prompt_extra_count; // 除当前提醒外同时到点的其它时段数
    uint8_t removed_count; // removed[] 有效条数
    int16_t utc_offset_min; // 当前本地 UTC 偏移（显示修改时间用）
    uint32_t buffered_count;
    uint32_t today_count;
    uint32_t unsaved_count;
    uint32_t pending_sync_count; // 已分配 seq 但尚未 ACK 的事件数
    uint32_t max_seq;
    uint32_t acked_seq;
    uint32_t oldest_seq;
    uint32_t dropped;
    med_snapshot_slot_t slots[MED_SNAPSHOT_SLOTS];
    med_snapshot_removed_t removed[MED_SNAPSHOT_REMOVED_MAX];
} med_snapshot_t;

#ifdef __cplusplus
}
#endif
