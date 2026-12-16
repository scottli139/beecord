// med_model 宿主单测（W1 T1.4）：校验、ID/日期/时间、planDigest 共享向量、
// 合并全序共享向量、occurrence 推导、聚合表、提醒状态机。
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "med_model.h"
#include "med_model_vectors.h"
#include "med_proto.h"
#include "test.h"

#define ID_SLOT1 "0123456789abcdef0123456789abcdef"
#define ID_SLOT2 "11223344556677889900aabbccddeeff"
#define ID_ITEM1 "fedcba9876543210fedcba9876543210"
#define ID_ITEM2 "00112233445566778899aabbccddeeff"

static void set_str(char *dst, size_t cap, const char *src, uint8_t *len)
{
    const size_t n = strlen(src);
    CHECK(n < cap);
    memcpy(dst, src, n + 1u);
    *len = (uint8_t)n;
}

static med_plan_t make_plan(void)
{
    med_plan_t p;
    memset(&p, 0, sizeof(p));
    p.plan_version = 1;
    p.slot_count = 1;
    med_slot_t *s = &p.slots[0];
    CHECK(med_id_parse(ID_SLOT1, s->id));
    set_str(s->label, sizeof(s->label), "早餐后", &s->label_len);
    s->local_min = 8u * 60u;
    s->days_mask = 0x7Fu;
    s->enabled = 1;
    s->item_count = 1;
    CHECK(med_id_parse(ID_ITEM1, s->items[0].id));
    set_str(s->items[0].name, sizeof(s->items[0].name), "维生素 D3", &s->items[0].name_len);
    set_str(s->items[0].dose, sizeof(s->items[0].dose), "1 粒", &s->items[0].dose_len);
    return p;
}

static void test_id_parse_format(void)
{
    uint8_t id[MED_ID_BYTES];
    char hex[MED_ID_HEX_LEN + 1];
    CHECK(med_id_parse(ID_ITEM1, id));
    CHECK(id[0] == 0xFE && id[15] == 0x10);
    CHECK(!med_id_is_zero(id));
    med_id_format(id, hex);
    CHECK(strcmp(hex, ID_ITEM1) == 0);
    CHECK(!med_id_parse("FEDCBA9876543210FEDCBA9876543210", id)); // 大写拒绝
    CHECK(!med_id_parse("fedcba9876543210fedcba987654321", id));  // 31 位
    CHECK(!med_id_parse("fedcba9876543210fedcba9876543210a", id)); // 33 位
    CHECK(!med_id_parse("fedcba9876543210fedcba987654321g", id));
    CHECK(!med_id_parse(NULL, id));
    uint8_t zero[MED_ID_BYTES] = {0};
    CHECK(med_id_is_zero(zero));
}

static void test_date_and_time(void)
{
    CHECK(med_date_valid("2024-01-01"));
    CHECK(med_date_valid("2026-12-16"));
    CHECK(med_date_valid("2024-02-29"));
    CHECK(!med_date_valid("2025-02-29"));
    CHECK(!med_date_valid("2023-12-31"));
    CHECK(!med_date_valid("2100-01-01"));
    CHECK(!med_date_valid("2026-13-01"));
    CHECK(!med_date_valid("2026-12-32"));
    CHECK(!med_date_valid("2026-1-01"));
    CHECK(!med_date_valid(NULL));
    CHECK(med_date_compare("2026-12-15", "2026-12-16") < 0);
    CHECK(med_date_compare("2026-12-16", "2026-12-16") == 0);
    CHECK(med_date_compare("2026-12-17", "2026-12-16") > 0);

    uint32_t compact = 0;
    CHECK(med_date_to_compact("2026-12-16", &compact));
    CHECK_EQ_INT(compact, 20261216);
    char date[MED_DATE_LEN + 1];
    med_date_from_compact(compact, date);
    CHECK(strcmp(date, "2026-12-16") == 0);
    CHECK(!med_date_to_compact("2026-02-30", &compact));

    uint16_t min = 0;
    CHECK(med_hhmm_parse("08:00", &min));
    CHECK_EQ_INT(min, 480);
    CHECK(med_hhmm_parse("23:59", &min));
    CHECK_EQ_INT(min, 1439);
    CHECK(!med_hhmm_parse("24:00", &min));
    CHECK(!med_hhmm_parse("08:60", &min));
    CHECK(!med_hhmm_parse("8:00", &min));
    char hhmm[6];
    med_hhmm_format(480, hhmm);
    CHECK(strcmp(hhmm, "08:00") == 0);
    med_hhmm_format(1439, hhmm);
    CHECK(strcmp(hhmm, "23:59") == 0);

    // 星期映射：rtc 0=周日..6=周六 → bit0=周一
    CHECK_EQ_INT(med_days_mask_from_weekday(0), 0x40); // 周日
    CHECK_EQ_INT(med_days_mask_from_weekday(1), 0x01); // 周一
    CHECK_EQ_INT(med_days_mask_from_weekday(6), 0x20); // 周六
    CHECK_EQ_INT(med_days_mask_from_weekday(-1), 0);
    CHECK_EQ_INT(med_days_mask_from_weekday(7), 0);
    CHECK_EQ_INT(med_days_mask_for_date("2024-01-01"), 0x01); // 周一
    CHECK_EQ_INT(med_days_mask_for_date("2026-12-16"), 0x04); // 周三
    CHECK_EQ_INT(med_days_mask_for_date("2026-12-20"), 0x40); // 周日
    CHECK_EQ_INT(med_days_mask_for_date("bad"), 0);

    int64_t ms = 0;
    CHECK(med_local_to_epoch_ms("2024-01-01", 480, 480, &ms));
    CHECK(ms == 1704067200000LL); // 2024-01-01 08:00 +08:00 == 00:00Z
    CHECK(med_local_to_epoch_ms("2026-12-16", 480, 480, &ms));
    CHECK(ms == 1797379200000LL);
    CHECK(!med_local_to_epoch_ms("2026-12-16", 1440, 480, &ms));
    CHECK(!med_local_to_epoch_ms("2026-12-16", 0, 841, &ms));
}

static void test_utf8_and_trim(void)
{
    CHECK(med_utf8_valid("Vitamin D3", 10));
    CHECK(med_utf8_valid("早餐后", 9));
    CHECK(med_utf8_valid("\xF0\x9F\x92\x8A", 4)); // 4 字节 emoji
    CHECK(!med_utf8_valid("A\x01", 2));
    CHECK(!med_utf8_valid("A\x7F", 2));
    CHECK(!med_utf8_valid("A\xC0\x80", 3)); // overlong
    CHECK(!med_utf8_valid("A\xED\xA0\x80", 4)); // 代理项
    CHECK(!med_utf8_valid("A\x80", 2)); // 孤立续字节
    CHECK(!med_utf8_valid("\xE6\x97", 2)); // 截断
    CHECK(!med_utf8_valid("A\x00", 2)); // NUL

    CHECK(med_text_trimmed_nonempty(" 早餐 \t", 9));
    CHECK(!med_text_trimmed_nonempty(" \t\r\n", 4));
    CHECK(!med_text_trimmed_nonempty("", 0));
}

static void test_plan_validate(void)
{
    med_plan_t p = make_plan();
    CHECK(med_plan_valid(&p));

    p = make_plan();
    p.plan_version = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slot_count = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slot_count = MED_SLOTS_MAX + 1u;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].label_len = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    set_str(p.slots[0].label, sizeof(p.slots[0].label), "   ", &p.slots[0].label_len);
    CHECK(!med_plan_valid(&p)); // 去空白后为空

    p = make_plan();
    p.slots[0].label_len = 25;
    memset(p.slots[0].label, 'a', 25);
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].label[0] = (char)0xC0; // 非法 UTF-8
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].local_min = 1440;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].days_mask = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].days_mask = 0x80;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].enabled = 2;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].item_count = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].item_count = MED_ITEMS_PER_SLOT_MAX + 1u;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].items[0].name_len = 0;
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    set_str(p.slots[0].items[0].name, sizeof(p.slots[0].items[0].name), "  ",
            &p.slots[0].items[0].name_len);
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].items[0].name_len = 33;
    memset(p.slots[0].items[0].name, 'a', 33);
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slots[0].items[0].dose_len = 17;
    memset(p.slots[0].items[0].dose, 'd', 17);
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slot_count = 2;
    memcpy(&p.slots[1], &p.slots[0], sizeof(med_slot_t)); // 重复 slotId
    CHECK(!med_plan_valid(&p));

    p = make_plan();
    p.slot_count = 2;
    memcpy(&p.slots[1], &p.slots[0], sizeof(med_slot_t));
    CHECK(med_id_parse(ID_SLOT2, p.slots[1].id));
    // 重复 itemId（跨时段也不允许）
    CHECK(!med_plan_valid(&p));
    CHECK(med_id_parse(ID_ITEM2, p.slots[1].items[0].id));
    CHECK(med_plan_valid(&p));
}

static void test_shared_digest_vectors(void)
{
    CHECK(kMedDigestVectorCount >= 2u);
    for (size_t i = 0; i < kMedDigestVectorCount; i++) {
        const med_digest_vector_t *v = &kMedDigestVectors[i];
        med_plan_t plan;
        CHECK(med_proto_parse_plan_json(v->plan_json, v->plan_json_len, &plan) == 0);
        uint8_t canon[256];
        const size_t n = med_plan_canonical(&plan, canon, sizeof(canon));
        CHECK_EQ_INT(n, v->canonical_len);
        CHECK(memcmp(canon, v->canonical, v->canonical_len) == 0);
        CHECK_EQ_INT(med_plan_digest(&plan), v->digest);
    }
    // digest 不计 planVersion
    const med_digest_vector_t *v0 = &kMedDigestVectors[0];
    med_plan_t plan;
    CHECK(med_proto_parse_plan_json(v0->plan_json, v0->plan_json_len, &plan) == 0);
    plan.plan_version = 99;
    CHECK_EQ_INT(med_plan_digest(&plan), v0->digest);
}

static void vec_event(const med_merge_event_vector_t *v, med_event_t *e)
{
    memset(e, 0, sizeof(*e));
    CHECK(med_id_parse(v->event_id, e->event_id));
    CHECK(med_id_parse(v->slot_id, e->slot_id));
    CHECK(med_id_parse(v->item_id, e->item_id));
    memcpy(e->local_date, v->local_date, MED_DATE_LEN + 1);
    if (strcmp(v->status, "taken") == 0) {
        e->status = MED_STATUS_TAKEN;
    } else if (strcmp(v->status, "skipped") == 0) {
        e->status = MED_STATUS_SKIPPED;
    } else {
        e->status = MED_STATUS_MISSED;
    }
    e->auto_flag = v->auto_flag;
    e->revision = v->revision;
    e->updated_at_ms = v->updated_at_ms;
    e->updated_offset_min = v->offset_min;
    e->origin = strcmp(v->origin, "studio") == 0 ? MED_ORIGIN_STUDIO : MED_ORIGIN_DEVICE;
}

static void test_shared_merge_vectors(void)
{
    CHECK(kMedMergeVectorCount >= 5u);
    for (size_t i = 0; i < kMedMergeVectorCount; i++) {
        const med_merge_vector_t *v = &kMedMergeVectors[i];
        med_event_t a, b;
        vec_event(&v->a, &a);
        vec_event(&v->b, &b);
        CHECK(med_event_valid(&a));
        CHECK(med_event_valid(&b));
        CHECK(med_event_same_key(&a, &b));
        const int cmp = med_event_compare(&a, &b);
        if (v->expected == 0u) {
            CHECK(cmp > 0);
            CHECK(med_event_newer(&a, &b));
            CHECK(!med_event_newer(&b, &a));
        } else if (v->expected == 1u) {
            CHECK(cmp < 0);
            CHECK(med_event_newer(&b, &a));
        } else {
            CHECK(cmp == 0);
            CHECK(med_event_equal(&a, &b));
            CHECK(!med_event_newer(&a, &b));
        }
        // 对称性
        const int rcmp = med_event_compare(&b, &a);
        CHECK((cmp > 0 && rcmp < 0) || (cmp < 0 && rcmp > 0) || (cmp == 0 && rcmp == 0));
    }
}

static void test_event_validation(void)
{
    med_event_t e;
    memset(&e, 0, sizeof(e));
    CHECK(med_id_parse("11111111111111111111111111111111", e.event_id));
    CHECK(med_id_parse(ID_SLOT1, e.slot_id));
    CHECK(med_id_parse(ID_ITEM1, e.item_id));
    memcpy(e.local_date, "2026-12-16", 11);
    e.status = MED_STATUS_TAKEN;
    e.revision = 1;
    e.updated_at_ms = 1797350700000LL;
    e.updated_offset_min = 480;
    e.origin = MED_ORIGIN_DEVICE;
    CHECK(med_event_valid(&e));

    e.status = 3;
    CHECK(!med_event_valid(&e));
    e.status = MED_STATUS_TAKEN;
    e.origin = 2;
    CHECK(!med_event_valid(&e));
    e.origin = MED_ORIGIN_STUDIO;
    CHECK(med_event_valid(&e));
    e.auto_flag = 1; // studio + auto=true 非法
    CHECK(!med_event_valid(&e));
    e.auto_flag = 0;
    e.revision = 0;
    CHECK(!med_event_valid(&e));
    e.revision = 1;
    e.updated_at_ms = MED_EPOCH_MIN_MS - 1;
    CHECK(!med_event_valid(&e));
    e.updated_at_ms = MED_EPOCH_MAX_MS + 1;
    CHECK(!med_event_valid(&e));
    e.updated_at_ms = MED_EPOCH_MIN_MS;
    e.updated_offset_min = 841;
    CHECK(!med_event_valid(&e));
    e.updated_offset_min = -721;
    CHECK(!med_event_valid(&e));
    e.updated_offset_min = 0;
    memcpy(e.local_date, "2026-02-30", 11);
    CHECK(!med_event_valid(&e));
    CHECK(!med_event_valid(NULL));
}

static void test_aggregate_table(void)
{
    uint8_t n = 0;
    CHECK(med_slot_aggregate(NULL, 0, true, false, &n) == MED_AGG_NONE);
    CHECK_EQ_INT(n, 0);

    const uint8_t taken2[2] = {MED_STATUS_TAKEN, MED_STATUS_TAKEN};
    CHECK(med_slot_aggregate(taken2, 2, true, false, &n) == MED_AGG_TAKEN);
    CHECK_EQ_INT(n, 2);
    const uint8_t skipped2[2] = {MED_STATUS_SKIPPED, MED_STATUS_SKIPPED};
    CHECK(med_slot_aggregate(skipped2, 2, true, false, &n) == MED_AGG_SKIPPED);
    const uint8_t missed2[2] = {MED_STATUS_MISSED, MED_STATUS_MISSED};
    CHECK(med_slot_aggregate(missed2, 2, true, false, &n) == MED_AGG_MISSED);
    const uint8_t mixed_missed[2] = {MED_STATUS_TAKEN, MED_STATUS_MISSED};
    CHECK(med_slot_aggregate(mixed_missed, 2, true, false, &n) == MED_AGG_MISSED_MIXED);
    CHECK_EQ_INT(n, 2);
    const uint8_t mixed_ok[2] = {MED_STATUS_TAKEN, MED_STATUS_SKIPPED};
    CHECK(med_slot_aggregate(mixed_ok, 2, true, false, &n) == MED_AGG_PARTIAL);
    const uint8_t partial[2] = {MED_STATUS_TAKEN, MED_STATUS_NONE};
    CHECK(med_slot_aggregate(partial, 2, true, false, &n) == MED_AGG_PARTIAL);
    CHECK_EQ_INT(n, 1);
    const uint8_t pending[2] = {MED_STATUS_NONE, MED_STATUS_NONE};
    CHECK(med_slot_aggregate(pending, 2, true, false, &n) == MED_AGG_PENDING);
    CHECK(med_slot_aggregate(pending, 2, true, true, &n) == MED_AGG_SNOOZED);
    CHECK(med_slot_aggregate(pending, 2, false, false, &n) == MED_AGG_UPCOMING);
    CHECK(med_slot_aggregate(pending, 2, false, true, &n) == MED_AGG_UPCOMING);
}

static void test_occurrence_derivation(void)
{
    med_plan_t p = make_plan();
    p.slot_count = 3;
    // slot1: 周一（bit0）启用
    CHECK(med_id_parse(ID_SLOT2, p.slots[1].id));
    set_str(p.slots[1].label, sizeof(p.slots[1].label), "睡前", &p.slots[1].label_len);
    memcpy(&p.slots[1].items[0], &p.slots[0].items[0], sizeof(med_item_t));
    CHECK(med_id_parse(ID_ITEM2, p.slots[1].items[0].id));
    p.slots[1].local_min = 22u * 60u;
    p.slots[1].days_mask = 0x01;
    p.slots[1].enabled = 1;
    p.slots[1].item_count = 1;
    // slot2: 每天但停用（原型复制，ID 唯一）
    memcpy(&p.slots[2], &p.slots[1], sizeof(med_slot_t));
    p.slots[2].id[0] = 0xbb;
    p.slots[2].items[0].id[0] = 0xcc;
    p.slots[2].days_mask = 0x7F;
    p.slots[2].enabled = 0;
    CHECK(med_plan_valid(&p));

    uint8_t idx[MED_SLOTS_MAX];
    CHECK_EQ_INT(med_plan_slots_for_date(&p, "2024-01-01", idx, MED_SLOTS_MAX), 2u); // 周一
    CHECK_EQ_INT(idx[0], 0);
    CHECK_EQ_INT(idx[1], 1);
    CHECK_EQ_INT(med_plan_slots_for_date(&p, "2024-01-02", idx, MED_SLOTS_MAX), 1u); // 周二
    CHECK_EQ_INT(idx[0], 0);
    CHECK_EQ_INT(med_plan_slots_for_date(&p, "bad", idx, MED_SLOTS_MAX), 0u);
    CHECK_EQ_INT(med_plan_slots_for_date(&p, "2024-01-01", idx, 1u), 1u); // max 截断
}

static void test_reminder_cadence_and_miss(void)
{
    const int64_t due = 1797379200000LL;
    med_rem_state_t st;
    med_rem_reset(&st);
    CHECK(med_rem_step(&st, due - 1, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_rem_step(&st, due, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 1);
    CHECK(st.next_prompt_at_ms == due + MED_REPROMPT_MS);
    CHECK(med_rem_step(&st, due + MED_REPROMPT_MS - 1, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_rem_step(&st, due + MED_REPROMPT_MS, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 2);
    CHECK(st.next_prompt_at_ms == due + 2 * MED_REPROMPT_MS);
    CHECK(med_rem_step(&st, due + 2 * MED_REPROMPT_MS, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 3);
    CHECK(med_rem_step(&st, due + 3 * MED_REPROMPT_MS, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 4);
    CHECK_EQ_INT(st.next_prompt_at_ms, 0);
    // 上限 4 次后不再提示
    CHECK(med_rem_step(&st, due + 4 * MED_REPROMPT_MS, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS - 1, due, true) == MED_REM_ACTION_NONE);
    // due+60min 记为错过并终止
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS, due, true) == MED_REM_ACTION_MISS);
    CHECK_EQ_INT(st.finished, 1);
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS + 1, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_missed_timestamp_ms(due) == due + MED_MISS_AFTER_MS);
}

static void test_reminder_resolved_stops(void)
{
    const int64_t due = 1797379200000LL;
    med_rem_state_t st;
    med_rem_reset(&st);
    CHECK(med_rem_step(&st, due, due, true) == MED_REM_ACTION_PROMPT);
    // 所有 item 已终态：终止且不再提示/不写 missed
    CHECK(med_rem_step(&st, due + MED_REPROMPT_MS, due, false) == MED_REM_ACTION_NONE);
    CHECK_EQ_INT(st.finished, 1);
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS + 1, due, false) == MED_REM_ACTION_NONE);
}

static void test_reminder_snooze(void)
{
    const int64_t due = 1797379200000LL;
    med_rem_state_t st;
    med_rem_reset(&st);
    // 未到点不可稍后
    CHECK(!med_rem_can_snooze(&st, due - 1, due));
    CHECK(!med_rem_snooze(&st, due - 1, due));
    CHECK(med_rem_step(&st, due, due, true) == MED_REM_ACTION_PROMPT); // count=1

    // 边界：now + 10min ≤ due + 60min（含等号）
    CHECK(med_rem_can_snooze(&st, due, due));
    CHECK(med_rem_can_snooze(&st, due + 50 * 60000, due));      // due+60m 允许
    CHECK(!med_rem_can_snooze(&st, due + 50 * 60000 + 1, due)); // 超过 1ms 禁用
    // 稍后：next 改到 now+10min，不增加/不重置 promptCount
    CHECK(med_rem_snooze(&st, due + 5 * 60000, due));
    CHECK_EQ_INT(st.prompt_count, 1);
    CHECK_EQ_INT(st.snoozed, 1);
    CHECK(st.snooze_until_ms == due + 15 * 60000);
    CHECK(med_rem_step(&st, due + 14 * 60000, due, true) == MED_REM_ACTION_NONE); // 稍后中不提示
    CHECK(med_rem_step(&st, due + 15 * 60000, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 2); // 稍后到点提示计入次数
    CHECK_EQ_INT(st.snoozed, 0);
    // 下次 = max(due+10min×2, now+10min) = max(due+20, due+25) = due+25
    CHECK(st.next_prompt_at_ms == due + 25 * 60000);

    // 达上限禁用
    med_rem_reset(&st);
    for (uint32_t t = 0; t < 4; t++) {
        CHECK(med_rem_step(&st, due + t * MED_REPROMPT_MS, due, true) == MED_REM_ACTION_PROMPT);
    }
    CHECK_EQ_INT(st.prompt_count, 4);
    CHECK(!med_rem_can_snooze(&st, due + 50 * 60000, due));

    // 稍后到点恰好等于 due+60min：错过优先于提示
    med_rem_reset(&st);
    CHECK(med_rem_step(&st, due, due, true) == MED_REM_ACTION_PROMPT);
    CHECK(med_rem_snooze(&st, due + 50 * 60000, due)); // snooze_until = due+60m
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS, due, true) == MED_REM_ACTION_MISS);
}

// 延迟恢复（阻塞/重启后落在宽限内）：不连播，间隔取 max(due+10×count, now+10min)
static void test_reminder_late_resume_no_burst(void)
{
    const int64_t due = 1797379200000LL;
    med_rem_state_t st;
    med_rem_reset(&st);
    const int64_t t0 = due + 25 * 60000;
    CHECK(med_rem_step(&st, t0, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 1);
    CHECK(st.next_prompt_at_ms == due + 35 * 60000); // max(due+10, due+35)
    // 同一拍内即使时间再小步推进也不会立刻再响
    CHECK(med_rem_step(&st, t0 + 1000, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_rem_step(&st, due + 35 * 60000, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 2);
    CHECK(st.next_prompt_at_ms == due + 45 * 60000); // max(due+20, due+45)
    CHECK(med_rem_step(&st, due + 45 * 60000, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 3);
    CHECK(st.next_prompt_at_ms == due + 55 * 60000);
    CHECK(med_rem_step(&st, due + 55 * 60000, due, true) == MED_REM_ACTION_PROMPT);
    CHECK_EQ_INT(st.prompt_count, 4);
    CHECK_EQ_INT(st.next_prompt_at_ms, 0);
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS - 1, due, true) == MED_REM_ACTION_NONE);
    CHECK(med_rem_step(&st, due + MED_MISS_AFTER_MS, due, true) == MED_REM_ACTION_MISS);
}

int main(void)
{
    RUN_TEST(test_id_parse_format);
    RUN_TEST(test_date_and_time);
    RUN_TEST(test_utf8_and_trim);
    RUN_TEST(test_plan_validate);
    RUN_TEST(test_shared_digest_vectors);
    RUN_TEST(test_shared_merge_vectors);
    RUN_TEST(test_event_validation);
    RUN_TEST(test_aggregate_table);
    RUN_TEST(test_occurrence_derivation);
    RUN_TEST(test_reminder_cadence_and_miss);
    RUN_TEST(test_reminder_resolved_stops);
    RUN_TEST(test_reminder_snooze);
    RUN_TEST(test_reminder_late_resume_no_burst);
    return test_report();
}
