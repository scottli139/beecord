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
#define MED_SNAPSHOT_STATUS_NONE 0xFFu

// item flags
#define MED_SNAP_ITEM_AUTO 0x01u     // auto=true（自动 missed）
#define MED_SNAP_ITEM_UNSAVED 0x02u  // 录音期未落盘
// slot flags
#define MED_SNAP_SLOT_DISABLED 0x01u // 已停用（计划保留）
#define MED_SNAP_SLOT_REMOVED 0x02u  // 计划已移除（仅历史事件展示）

typedef struct {
    int64_t updated_at_ms;
    char name[33]; // UTF-8 ≤32 字节 + NUL
    char dose[17]; // UTF-8 ≤16 字节 + NUL
    uint8_t status; // 0xFF=无终态，否则 med_status_t
    uint8_t flags;
    uint8_t reserved[4];
} med_snapshot_item_t;

typedef struct {
    char label[25]; // UTF-8 ≤24 字节 + NUL
    char local_time[6];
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
    uint8_t reserved[7];
    med_snapshot_item_t items[MED_SNAPSHOT_ITEMS];
} med_snapshot_slot_t;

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
    uint8_t recording;     // 录音或暂停中（提示音静音标识）
    uint8_t prompt_active; // 存在到点未处理提醒
    int8_t prompt_slot;    // 当前提醒对应计划下标；-1=无
    uint8_t alert_pending; // 录音停止后一次性的"有待处理的用药提醒"
    uint32_t buffered_count;
    uint32_t today_count;
    uint32_t unsaved_count;
    uint32_t max_seq;
    uint32_t acked_seq;
    uint32_t oldest_seq;
    uint32_t dropped;
    uint8_t reserved[8];
    med_snapshot_slot_t slots[MED_SNAPSHOT_SLOTS];
} med_snapshot_t;

#ifdef __cplusplus
}
#endif
