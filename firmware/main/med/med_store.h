// 用药提醒硬件无关存储编解码（med_store.h，W1 T1.4，BUZZLINK.md §8.8）。
// plan / meta / 按本地日期分片的事件 / rem 的二进制序列化（magic + format + CRC16）、
// 合并事务、确认水位、按日保留淘汰与 storeEpoch；存储后端由回调注入
// （设备侧 NVS 适配在 med_store_esp.c，宿主单测注入内存表）。禁 esp_* 头。
//
// 二进制 blob 统一布局（多字节小端）：
//   [magic0][magic1][format=1][byte3][payload_len u16][payload][crc16]
//   crc16 = CRC-16/CCITT-FALSE 覆盖 header..payload（不含 CRC 本身）。
//   plan='MP' byte3=0   payload = planVersion u32 | mirrorEpoch u32 | 规范二进制计划
//   meta='MM' byte3=0   payload = storeEpoch,nextSeq,ackedSeq,dropped,corruptCount (u32×5)
//                                 | dayCount u8 | 4×compactDate u32（升序，未用=0）
//   rem ='MR' byte3=条数 payload = 条数 × 41 B（slotId16 + state1 + next/snooze/last i64×3）
//   day ='MD' byte3=条数 payload = 条数 × 68 B（eventId/slotId/itemId 48 + status/flags
//                                 + revision u32 + updatedAt i64 + offset i16 + seq u32）
//   state 字节：bits0..2=promptCount(0..4)，bit4=finished，其余必须为 0。
//   分片记录不存 localDate（由键 dYYYYMMDD 隐含）。
//
// med_store_t 内嵌全部运行时数据与写盘 scratch（约 13 KB，零 malloc）；
// 设备侧由 med_service 放 PSRAM 静态区，宿主单测普通静态存储即可。
#ifndef MED_STORE_H
#define MED_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "med_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MED_STORE_DAYS_MAX 4u          // 今日 + 3 个历史日分片
#define MED_STORE_EVENTS_PER_DAY 24u   // 单日分片上限（6 时段 × 4 项）
#define MED_STORE_MAX_EVENTS (MED_STORE_DAYS_MAX * MED_STORE_EVENTS_PER_DAY)
#define MED_STORE_REM_MAX MED_SLOTS_MAX
#define MED_STORE_BLOB_MAX 2048u
#define MED_STORE_MERGE_MAX 8u         // 单次批量合并上限（PUT 契约）

#define MED_STORE_OK 0
#define MED_STORE_ERR_INVALID (-1)
#define MED_STORE_ERR_FULL (-2)     // 单日分片满 24 条
#define MED_STORE_ERR_CONFLICT (-3) // 计划版本冲突（4601）
#define MED_STORE_ERR_STORAGE (-4)  // 底层保存失败（4500）

typedef struct {
    // 读整个键到 buf（cap）；返回 blob 长度（≥0），<0 = 不存在或底层错误。
    int (*load)(void *ctx, const char *key, uint8_t *buf, uint32_t cap);
    // 写入整键；0 成功，<0 失败（失败不得改变旧值——由后端保证）。
    int (*save)(void *ctx, const char *key, const uint8_t *buf, uint32_t len);
    // 删除键（可选，NULL 时淘汰只从 meta 移除、旧键成为孤立数据）。
    int (*erase)(void *ctx, const char *key);
} med_store_io_t;

typedef struct {
    uint32_t store_epoch;   // 每次事件存储被重置（损坏／清除）时 +1
    uint32_t next_seq;      // 下一个要分配的 seq（≥1）；maxSeq = next_seq - 1
    uint32_t acked_seq;     // 已确认水位（只在显式 ACK 时前进）
    uint32_t dropped;       // 累计被淘汰的未确认记录数（已全确认分片轮换不计）
    uint32_t corrupt_count; // 损坏日分片诊断计数
} med_store_meta_t;

typedef struct {
    uint8_t slot_id[MED_ID_BYTES];
    uint8_t prompt_count; // 0..MED_PROMPT_MAX
    uint8_t finished;     // 0/1
    int64_t next_prompt_at_ms;
    int64_t snooze_until_ms;
    int64_t last_prompt_at_ms;
} med_rem_entry_t;

typedef struct {
    const med_store_io_t *io; // NULL = 纯内存（无持久化）
    void *ctx;
    bool last_save_ok;

    med_store_meta_t meta;
    med_plan_t plan; // plan.plan_version == 0 = 无计划
    uint32_t plan_digest;

    uint8_t shard_count;
    char shard_dates[MED_STORE_DAYS_MAX][MED_DATE_LEN + 1];
    uint8_t shard_event_count[MED_STORE_DAYS_MAX];
    med_event_t events[MED_STORE_DAYS_MAX][MED_STORE_EVENTS_PER_DAY];

    uint8_t rem_count;
    med_rem_entry_t rem[MED_STORE_REM_MAX];

    // 内部：写盘 scratch、按行工作缓冲、计划解析暂存与 PUT 输入/胜者区
    // （随结构体放 PSRAM/宿主内存，不占任务栈）
    uint8_t scratch[MED_STORE_BLOB_MAX];
    med_event_t work[MED_STORE_EVENTS_PER_DAY];
    med_plan_t plan_stage;
    med_event_t put_events[MED_STORE_MERGE_MAX];
    med_event_t put_winners[MED_STORE_MERGE_MAX];
} med_store_t;

// 初始化并装载持久态。规则：
// - plan 损坏/缺失 → 视为无计划（不回写旧 blob）；
// - meta 有效 → 装载计数与列出的日分片；日分片缺失/损坏 → 视为该日无记录、
//   corrupt_count++ 并尽力删除坏键（meta 回写）；
// - meta 缺失/损坏 → 计数归零、storeEpoch = 有效 plan 的镜像代数 + 1（无镜像则 1）并回写；
// - rem 损坏 → 视为空（不阻断）。
void med_store_init(med_store_t *st, const med_store_io_t *io, void *ctx);

// ---------- 计划 ----------
uint32_t med_store_plan_version(const med_store_t *st); // 0 = 无计划
uint32_t med_store_plan_digest(const med_store_t *st);
// 应用计划（§8.8.4）：> 当前校验并持久化成功后切换；== 且摘要同幂等；否则 CONFLICT。
int med_store_apply_plan(med_store_t *st, const med_plan_t *plan, uint32_t *digest_out);

// ---------- 事件读取 ----------
uint32_t med_store_event_count(const med_store_t *st);
uint32_t med_store_today_count(const med_store_t *st, const char *today);
uint32_t med_store_store_epoch(const med_store_t *st);
uint32_t med_store_max_seq(const med_store_t *st);
uint32_t med_store_acked_seq(const med_store_t *st);
uint32_t med_store_dropped(const med_store_t *st);
uint32_t med_store_oldest_seq(const med_store_t *st); // 0 = 无记录
const med_event_t *med_store_find_event(const med_store_t *st, const uint8_t slot_id[MED_ID_BYTES],
                                        const uint8_t item_id[MED_ID_BYTES], const char *local_date);
// 按 seq 升序取 seq > since_seq 的当前记录指针（最多 limit 条），返回条数。
// 指针在下一次修改调用前有效。
uint32_t med_store_events_since(const med_store_t *st, uint32_t since_seq, uint32_t limit,
                                const med_event_t **out);

// ---------- 事件写入 ----------
// 批量合并（MED_EVENT_PUT 与设备自动 missed 共用；§8.8.7 合并全序）。
// - 输入先校验字段与（today 非空时）localDate ≤ today；同一输入键重复 → INVALID。
// - 逐条合并：输入严格胜出或新建 → 分配新 seq 并写入；本地胜出/完全相等 → 不消耗 seq。
// - winners[count] 回填每条请求对应的设备侧胜者记录（含 seq）。
// - 整包原子：任一保存失败（或单日分片满 24 条 → FULL）时不改变运行态，
//   已写出的 blob 尽力恢复旧内容，返回 STORAGE/FULL。
// - 需要新建分片且已满 4 片时按 §8.8.6 淘汰：先已全确认里最早的，再最早未确认分片；
//   仅未确认分片被淘汰的记录数累加 dropped；today 分片永不淘汰。
int med_store_merge_events(med_store_t *st, const med_event_t *in, uint8_t count,
                           const char *today, med_event_t *winners);

// 显式确认水位：ackedSeq = max(ackedSeq, min(through_seq, maxSeq))；只在前进时写盘。
int med_store_ack(med_store_t *st, uint32_t through_seq, uint32_t *acked_out);

// 重置事件存储（清除/诊断）：storeEpoch +1，计数归零，删除全部分片；meta 写失败 → STORAGE。
int med_store_clear_events(med_store_t *st);

// ---------- 提醒簿记（rem；仅当前本地日，日期切换由服务重置） ----------
uint8_t med_store_rem_count(const med_store_t *st);
const med_rem_entry_t *med_store_rem_at(const med_store_t *st, uint8_t idx);
const med_rem_entry_t *med_store_rem_find(const med_store_t *st, const uint8_t slot_id[MED_ID_BYTES]);
// 整体替换并持久化；保存失败运行态不变，返回 STORAGE。
int med_store_rem_set(med_store_t *st, const med_rem_entry_t *entries, uint8_t count);

bool med_store_last_save_ok(const med_store_t *st);

#ifdef __cplusplus
}
#endif

#endif // MED_STORE_H
