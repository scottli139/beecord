// 用药提醒硬件无关模型（med_model.h，W1 T1.4，BUZZLINK.md §8.8）。
// 校验、occurrence 推导、聚合状态表、事件合并全序、提醒状态机与 planDigest；
// 禁 esp_* 头、零 malloc，可宿主单测。
#ifndef MED_MODEL_H
#define MED_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---------- 上限与常量（§8.8.2；MEDICATION_PLAN.md §2.1） ----------

#define MED_SLOTS_MAX 6u
#define MED_ITEMS_PER_SLOT_MAX 4u
#define MED_ITEMS_MAX (MED_SLOTS_MAX * MED_ITEMS_PER_SLOT_MAX) // 24
#define MED_LABEL_MAX 24u
#define MED_NAME_MAX 32u
#define MED_DOSE_MAX 16u
#define MED_ID_BYTES 16u
#define MED_ID_HEX_LEN 32u
#define MED_DATE_LEN 10u
#define MED_PLAN_JSON_MAX 3600u

#define MED_EPOCH_MIN_MS 1704067200000LL // 2024-01-01T00:00:00Z
#define MED_EPOCH_MAX_MS 4102444799999LL // 2099-12-31T23:59:59.999Z
#define MED_OFFSET_MIN (-720)
#define MED_OFFSET_MAX 840

#define MED_PROMPT_MAX 4u              // 到点首次 + 最多 3 次重提
#define MED_REPROMPT_MS (10LL * 60LL * 1000LL) // 重提间隔 10 分钟
#define MED_SNOOZE_MS (10LL * 60LL * 1000LL)   // 稍后 10 分钟
#define MED_MISS_AFTER_MS (60LL * 60LL * 1000LL) // 超过 due+60min 记为错过

typedef enum {
    MED_STATUS_TAKEN = 0,
    MED_STATUS_SKIPPED = 1,
    MED_STATUS_MISSED = 2,
} med_status_t;

// 用于聚合输入的"无终态"占位（med_status_t 之外的哨兵值）
#define MED_STATUS_NONE 0xFFu

typedef enum {
    MED_ORIGIN_DEVICE = 0,
    MED_ORIGIN_STUDIO = 1,
} med_origin_t;

typedef struct {
    uint8_t id[MED_ID_BYTES];
    char name[MED_NAME_MAX + 1];
    uint8_t name_len;
    char dose[MED_DOSE_MAX + 1];
    uint8_t dose_len;
} med_item_t;

typedef struct {
    uint8_t id[MED_ID_BYTES];
    char label[MED_LABEL_MAX + 1];
    uint8_t label_len;
    uint16_t local_min; // 0..1439
    uint8_t days_mask;  // bit0=周一 .. bit6=周日
    uint8_t enabled;    // 0/1
    uint8_t item_count;
    med_item_t items[MED_ITEMS_PER_SLOT_MAX];
} med_slot_t;

typedef struct {
    uint32_t plan_version; // 0 = 无计划
    uint8_t slot_count;
    med_slot_t slots[MED_SLOTS_MAX];
} med_plan_t;

typedef struct {
    uint8_t event_id[MED_ID_BYTES];
    uint8_t slot_id[MED_ID_BYTES];
    uint8_t item_id[MED_ID_BYTES];
    char local_date[MED_DATE_LEN + 1]; // "YYYY-MM-DD"
    uint8_t status;      // med_status_t
    uint8_t auto_flag;   // 0/1
    uint32_t revision;
    int64_t updated_at_ms;
    int16_t updated_offset_min;
    uint8_t origin;      // med_origin_t
    uint32_t seq;        // 仅设备侧记录有意义（Studio 输入为 0）
} med_event_t;

// ---------- ID / 日期 / 时间 ----------

// 严格 32 位小写 hex（[0-9a-f]）→ 16 字节原值。
bool med_id_parse(const char *hex32, uint8_t out[MED_ID_BYTES]);
void med_id_format(const uint8_t id[MED_ID_BYTES], char out[MED_ID_HEX_LEN + 1]);
bool med_id_is_zero(const uint8_t id[MED_ID_BYTES]);

// 合法公历日期 YYYY-MM-DD，范围 2024-01-01..2099-12-31。
bool med_date_valid(const char *date);
int med_date_compare(const char *a, const char *b); // -1/0/1；固定格式按字典序等价时间序
bool med_date_to_compact(const char *date, uint32_t *out); // 20261216
void med_date_from_compact(uint32_t compact, char out[MED_DATE_LEN + 1]);

bool med_hhmm_parse(const char *s, uint16_t *minutes); // 严格 "HH:MM"
void med_hhmm_format(uint16_t minutes, char out[6]);

// rtc_weekday() 约定 0=周日..6=周六 → daysMask 位（bit0=周一）；
// 非法输入返回 0。日期 → daysMask 位（按公历推算，宿主无 RTC 也可用）。
uint8_t med_days_mask_from_weekday(int rtc_weekday);
uint8_t med_days_mask_for_date(const char *date); // 非法日期返回 0

// 本地日期 + 分钟 + UTC 偏移 → UTC 毫秒（§8.8.2 时间口径，不含时区库）。
bool med_local_to_epoch_ms(const char *date, uint16_t local_min, int16_t offset_min,
                           int64_t *out_ms);

// ---------- 文本 ----------

// 合法 UTF-8 且不含 NUL/控制字符（<0x20、0x7F）。
bool med_utf8_valid(const char *s, size_t len);
// 去掉首尾 ASCII 空白后是否非空（时段名/药品名非空校验）。
bool med_text_trimmed_nonempty(const char *s, size_t len);

// ---------- 计划 ----------

bool med_plan_valid(const med_plan_t *plan);
uint32_t med_fnv1a32(const uint8_t *data, size_t len);
// 规范二进制序列化（§8.8.2；不含 planVersion）；返回写入字节数，0 = 缓冲不足。
size_t med_plan_canonical(const med_plan_t *plan, uint8_t *out, size_t cap);
// FNV-1a 32 摘要（流式计算，无需整份缓冲）。
uint32_t med_plan_digest(const med_plan_t *plan);
// 某本地日期生效的时段下标（按计划顺序；enabled 且 daysMask 命中）。
uint8_t med_plan_slots_for_date(const med_plan_t *plan, const char *date,
                                uint8_t *slot_indices, uint8_t max);

// ---------- 事件与合并全序 ----------

bool med_status_valid(uint8_t status);
bool med_origin_valid(uint8_t origin);
// 字段范围与一致性（origin=studio 时 auto 必须为 0；seq 不参与校验）。
bool med_event_valid(const med_event_t *e);
bool med_event_same_key(const med_event_t *a, const med_event_t *b);
// 全序比较：>0 a 胜, <0 b 胜, 0 完全相等（§8.8.2 合并规则）。
int med_event_compare(const med_event_t *a, const med_event_t *b);
bool med_event_newer(const med_event_t *a, const med_event_t *b); // a 严格胜出
bool med_event_equal(const med_event_t *a, const med_event_t *b);

// ---------- 时段聚合（MEDICATION_PLAN.md §2.3 唯一口径） ----------

typedef enum {
    MED_AGG_NONE = 0,       // 无 item
    MED_AGG_TAKEN,          // 全部 taken
    MED_AGG_SKIPPED,        // 全部 skipped
    MED_AGG_MISSED,         // 全部 missed
    MED_AGG_MISSED_MIXED,   // 全部终态且含 missed（混合）：含错过（n/m）
    MED_AGG_PARTIAL,        // 部分终态 / 仅 taken+skipped 混合：部分记录（n/m）
    MED_AGG_PENDING,        // 无终态、已到时间、未稍后
    MED_AGG_SNOOZED,        // 无终态、已到时间、已稍后
    MED_AGG_UPCOMING,       // 无终态、未到时间
} med_agg_t;

// item_statuses：每项 MED_STATUS_NONE 或终态；final_count 返回已终态项数。
med_agg_t med_slot_aggregate(const uint8_t *item_statuses, uint8_t count, bool due,
                             bool snoozed, uint8_t *final_count);

// ---------- 提醒状态机（每个 occurrence：slotId + localDate） ----------

typedef struct {
    uint8_t prompt_count; // 已提示次数 0..4
    uint8_t finished;     // 已终止（全部终态 / 已 missed）
    uint8_t snoozed;      // 处于稍后
    int64_t next_prompt_at_ms; // 0 = 无安排
    int64_t snooze_until_ms;   // 0 = 无稍后
    int64_t last_prompt_at_ms; // 0 = 尚未提示
} med_rem_state_t;

typedef enum {
    MED_REM_ACTION_NONE = 0,
    MED_REM_ACTION_PROMPT = 1, // 本拍应显示提醒（可播提示音）
    MED_REM_ACTION_MISS = 2,   // 到达 due+60min：为未处理项写自动 missed
} med_rem_action_t;

void med_rem_reset(med_rem_state_t *st);

// 稍后是否可用：未终止、已到点、prompt_count < 4 且 now + 10min ≤ due + 60min。
bool med_rem_can_snooze(const med_rem_state_t *st, int64_t now_ms, int64_t due_ms);
// 按下稍后：把下次提示改到 now + 10min，不增加/不重置 prompt_count。
bool med_rem_snooze(med_rem_state_t *st, int64_t now_ms, int64_t due_ms);

// 推进一拍。has_unfinal = 该 occurrence 仍有未终态 item。
// 规则（§2.3）：到点首次提示；无稍后时下次提示 = due + 10min × promptCount，
// 延迟恢复时不以小于 now+10min 的间隔连播（取 max(due+10min×count, now+10min)）；
// now ≥ due+60min 返回 MISS 并终止；prompt_count 达 4 后不再提示。
med_rem_action_t med_rem_step(med_rem_state_t *st, int64_t now_ms, int64_t due_ms,
                              bool has_unfinal);

// 自动 missed 的固定时间戳：错过边界时刻 due + 60min（§2.2）。
int64_t med_missed_timestamp_ms(int64_t due_ms);

#ifdef __cplusplus
}
#endif

#endif // MED_MODEL_H
