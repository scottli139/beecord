// med_store 宿主单测（W1 T1.4）：blob 编解码/CRC、计划应用规则、事件合并与整包原子、
// 确认水位、按日分片容量/淘汰、损坏回退、storeEpoch 递增、rem 存取。
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "med_store.h"
#include "test.h"

// ---------- 内存持久化后端（按键存储 + 失败注入） ----------

#define MEM_KEYS 12
#define MEM_BLOB_MAX MED_STORE_BLOB_MAX

typedef struct {
    bool used;
    char key[16];
    uint32_t len;
    uint8_t data[MEM_BLOB_MAX];
} mem_blob_t;

typedef struct {
    mem_blob_t keys[MEM_KEYS];
    bool fail_save;  // 所有 save 失败
    int fail_after;  // >0：从此刻起第 N 次 save 失败（之后恢复成功）
    int save_count;
    int erase_count;
} mem_io_t;

static mem_io_t s_io;
static med_store_t s_st;

static mem_blob_t *mem_find(mem_io_t *m, const char *key)
{
    for (int i = 0; i < MEM_KEYS; i++) {
        if (m->keys[i].used && strcmp(m->keys[i].key, key) == 0) {
            return &m->keys[i];
        }
    }
    return NULL;
}

static mem_blob_t *mem_alloc(mem_io_t *m, const char *key, bool *created)
{
    mem_blob_t *b = mem_find(m, key);
    if (b != NULL) {
        *created = false;
        return b;
    }
    for (int i = 0; i < MEM_KEYS; i++) {
        if (!m->keys[i].used) {
            memset(&m->keys[i], 0, sizeof(m->keys[i]));
            m->keys[i].used = true;
            snprintf(m->keys[i].key, sizeof(m->keys[i].key), "%s", key);
            *created = true;
            return &m->keys[i];
        }
    }
    return NULL;
}

static int mem_load(void *ctx, const char *key, uint8_t *buf, uint32_t cap)
{
    mem_io_t *m = ctx;
    mem_blob_t *b = mem_find(m, key);
    if (b == NULL || b->len > cap) {
        return -1;
    }
    memcpy(buf, b->data, b->len);
    return (int)b->len;
}

static int mem_save(void *ctx, const char *key, const uint8_t *buf, uint32_t len)
{
    mem_io_t *m = ctx;
    m->save_count++;
    if (m->fail_save) {
        return -1;
    }
    if (m->fail_after > 0) {
        m->fail_after--;
        if (m->fail_after == 0) {
            return -1;
        }
    }
    if (len > MEM_BLOB_MAX) {
        return -1;
    }
    bool created = false;
    mem_blob_t *b = mem_alloc(m, key, &created);
    if (b == NULL) {
        return -1;
    }
    memcpy(b->data, buf, len);
    b->len = len;
    return 0;
}

static int mem_erase(void *ctx, const char *key)
{
    mem_io_t *m = ctx;
    mem_blob_t *b = mem_find(m, key);
    if (b != NULL) {
        b->used = false;
    }
    m->erase_count++;
    return 0;
}

static const med_store_io_t s_backend = {.load = mem_load, .save = mem_save, .erase = mem_erase};

static void io_reset(void)
{
    memset(&s_io, 0, sizeof(s_io));
}

static void corrupt_key(const char *key, uint32_t byte_offset)
{
    mem_blob_t *b = mem_find(&s_io, key);
    CHECK(b != NULL);
    if (b != NULL && b->len > 0u) {
        b->data[byte_offset % b->len] ^= 0x5Au;
    }
}

// ---------- 构造辅助 ----------

static void set_str(char *dst, size_t cap, const char *src, uint8_t *len)
{
    const size_t n = strlen(src);
    CHECK(n < cap);
    memcpy(dst, src, n + 1u);
    *len = (uint8_t)n;
}

static med_plan_t make_plan(uint32_t version)
{
    med_plan_t p;
    memset(&p, 0, sizeof(p));
    p.plan_version = version;
    p.slot_count = 1;
    med_slot_t *s = &p.slots[0];
    CHECK(med_id_parse("0123456789abcdef0123456789abcdef", s->id));
    set_str(s->label, sizeof(s->label), "早餐后", &s->label_len);
    s->local_min = 8u * 60u;
    s->days_mask = 0x7Fu;
    s->enabled = 1;
    s->item_count = 1;
    CHECK(med_id_parse("fedcba9876543210fedcba9876543210", s->items[0].id));
    set_str(s->items[0].name, sizeof(s->items[0].name), "维生素 D3", &s->items[0].name_len);
    set_str(s->items[0].dose, sizeof(s->items[0].dose), "1 粒", &s->items[0].dose_len);
    return p;
}

// 由 slot_tag/item_tag 生成唯一逻辑键（6×4 = 24 个/日）与唯一 eventId。
static med_event_t make_event(uint8_t slot_tag, uint8_t item_tag, const char *date, uint32_t rev,
                              int64_t ts)
{
    med_event_t e;
    memset(&e, 0, sizeof(e));
    memset(e.event_id, (int)(0x40u + slot_tag * 8u + item_tag), sizeof(e.event_id));
    memset(e.slot_id, (int)slot_tag, sizeof(e.slot_id));
    memset(e.item_id, (int)item_tag, sizeof(e.item_id));
    memcpy(e.local_date, date, MED_DATE_LEN + 1);
    e.status = MED_STATUS_TAKEN;
    e.auto_flag = 0;
    e.revision = rev;
    e.updated_at_ms = ts;
    e.updated_offset_min = 480;
    e.origin = MED_ORIGIN_STUDIO;
    return e;
}

static void init_store(void)
{
    med_store_init(&s_st, &s_backend, &s_io);
}

// ---------- 用例 ----------

static void test_init_empty_writes_meta(void)
{
    io_reset();
    init_store();
    CHECK_EQ_INT(med_store_plan_version(&s_st), 0);
    CHECK_EQ_INT(med_store_plan_digest(&s_st), 0);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_oldest_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1); // 无 plan 镜像：0 + 1
    CHECK(med_store_last_save_ok(&s_st));
    CHECK(mem_find(&s_io, "meta") != NULL);
    CHECK(mem_find(&s_io, "plan") == NULL);
}

static void test_apply_plan_rules_and_reload(void)
{
    io_reset();
    init_store();
    med_plan_t p = make_plan(1);
    uint32_t digest = 0;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, &digest), MED_STORE_OK);
    CHECK_EQ_INT(digest, med_plan_digest(&p));
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);
    CHECK_EQ_INT(med_store_plan_digest(&s_st), digest);
    CHECK(mem_find(&s_io, "plan") != NULL);

    // 同版本同摘要：幂等 ok，不写盘
    const int saves_before = s_io.save_count;
    uint32_t digest2 = 0;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, &digest2), MED_STORE_OK);
    CHECK_EQ_INT(digest2, digest);
    CHECK_EQ_INT(s_io.save_count, saves_before);

    // 同版本不同摘要：冲突，不写盘
    p.slots[0].local_min = 9u * 60u;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, NULL), MED_STORE_ERR_CONFLICT);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);
    CHECK(mem_find(&s_io, "plan") != NULL);

    // 旧版本：冲突
    med_plan_t older = make_plan(1);
    older.slots[0].local_min = 10u * 60u;
    // 先升到 2 再试旧版本
    p.slots[0].local_min = 8u * 60u;
    p.plan_version = 2;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, &digest), MED_STORE_OK);
    older.plan_version = 1;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &older, NULL), MED_STORE_ERR_CONFLICT);

    // 非法计划
    med_plan_t bad = make_plan(3);
    bad.slots[0].days_mask = 0;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &bad, NULL), MED_STORE_ERR_INVALID);

    // 保存失败：运行态保持旧计划
    med_plan_t p3 = make_plan(3);
    s_io.fail_save = true;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p3, NULL), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 2);
    CHECK(!med_store_last_save_ok(&s_st));
    s_io.fail_save = false;

    // 重载：版本 2 及摘要一致
    init_store();
    CHECK_EQ_INT(med_store_plan_version(&s_st), 2);
    CHECK_EQ_INT(med_store_plan_digest(&s_st), digest);
    CHECK(med_store_last_save_ok(&s_st));
}

static void test_plan_corrupt_treated_empty(void)
{
    io_reset();
    init_store();
    med_plan_t p = make_plan(1);
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, NULL), MED_STORE_OK);
    corrupt_key("plan", 10);
    init_store();
    CHECK_EQ_INT(med_store_plan_version(&s_st), 0);
    CHECK_EQ_INT(med_store_plan_digest(&s_st), 0);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1); // meta 仍有效
    CHECK(mem_find(&s_io, "plan") != NULL); // 旧坏 blob 不回写/不删除
    // 设备视为无计划后，同版本 1 可重新下发
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, NULL), MED_STORE_OK);
    init_store();
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);
}

static void test_meta_corrupt_increments_epoch(void)
{
    io_reset();
    init_store();
    med_plan_t p = make_plan(1);
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, NULL), MED_STORE_OK); // mirrorEpoch = 1
    med_event_t e = make_event(1, 1, "2026-12-16", 1, 1797350700000LL);
    med_event_t w = {0};
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);

    corrupt_key("meta", 0);
    init_store();
    // meta 损坏：计数归零、storeEpoch = 1 + 1 = 2、plan 仍有效
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 2);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);
    CHECK(mem_find(&s_io, "meta") != NULL);

    // 再次损坏 meta：plan 镜像已同步为 2 → 代数继续递增到 3
    corrupt_key("meta", 5);
    init_store();
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 3);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1);

    // 无 plan 时 meta 损坏 → epoch 归 1
    io_reset();
    init_store();
    corrupt_key("meta", 0);
    init_store();
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1);
}

static void test_merge_new_update_idempotent(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t e = make_event(1, 1, today, 1, 1797350700000LL);
    med_event_t w = {0};
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 1);
    CHECK_EQ_INT(w.revision, 1);
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    CHECK_EQ_INT(med_store_oldest_seq(&s_st), 1);
    CHECK_EQ_INT(med_store_today_count(&s_st, today), 1);
    const med_event_t *found = med_store_find_event(&s_st, e.slot_id, e.item_id, today);
    CHECK(found != NULL && found->seq == 1 && found->revision == 1);

    // 完全相同：幂等，不消耗 seq、不写盘
    const int saves_before = s_io.save_count;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    CHECK_EQ_INT(s_io.save_count, saves_before);

    // 更新（时间戳更大、revision 更大）：同键覆盖，新 seq，count 不变
    med_event_t e2 = e;
    e2.revision = 2;
    e2.updated_at_ms += 1000;
    e2.status = MED_STATUS_SKIPPED;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e2, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 2);
    CHECK_EQ_INT(w.status, MED_STATUS_SKIPPED);
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 2);
    CHECK_EQ_INT(med_store_oldest_seq(&s_st), 2); // 旧 seq=1 成空洞

    // 输入较旧：本地胜出，不消耗 seq
    med_event_t e1 = e;
    e1.updated_at_ms += 500;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e1, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 2);
    CHECK_EQ_INT(w.status, MED_STATUS_SKIPPED);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 2);

    // 重载后状态一致
    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 2);
    found = med_store_find_event(&s_st, e.slot_id, e.item_id, today);
    CHECK(found != NULL && found->seq == 2 && found->revision == 2);
    CHECK_EQ_INT(found->status, MED_STATUS_SKIPPED);

    // future_date / 重复键拒绝
    med_event_t fut = make_event(2, 1, "2026-12-17", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &fut, 1, today, &w), MED_STORE_ERR_INVALID);
    med_event_t dup[2] = {e2, e2};
    CHECK_EQ_INT(med_store_merge_events(&s_st, dup, 2, today, &w), MED_STORE_ERR_INVALID);
    // 更早日期接受
    med_event_t old = make_event(2, 1, "2026-12-15", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &old, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_event_count(&s_st), 2);
    CHECK_EQ_INT(med_store_today_count(&s_st, today), 1);
}

static void test_events_since_paging_and_batch(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t batch[3];
    batch[0] = make_event(1, 1, today, 1, 1797350700000LL);
    batch[1] = make_event(1, 2, today, 1, 1797350700000LL);
    batch[2] = make_event(1, 3, today, 1, 1797350700000LL);
    med_event_t winners[3];
    memset(winners, 0, sizeof(winners));
    CHECK_EQ_INT(med_store_merge_events(&s_st, batch, 3, today, winners), MED_STORE_OK);
    CHECK_EQ_INT(winners[0].seq, 1);
    CHECK_EQ_INT(winners[1].seq, 2);
    CHECK_EQ_INT(winners[2].seq, 3);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 3);
    CHECK_EQ_INT(med_store_event_count(&s_st), 3);

    const med_event_t *out[12] = {0};
    CHECK_EQ_INT(med_store_events_since(&s_st, 0, 12, out), 3);
    CHECK_EQ_INT(out[0]->seq, 1);
    CHECK_EQ_INT(out[1]->seq, 2);
    CHECK_EQ_INT(out[2]->seq, 3);
    CHECK_EQ_INT(med_store_events_since(&s_st, 0, 2, out), 2);
    CHECK_EQ_INT(out[1]->seq, 2);
    CHECK_EQ_INT(med_store_events_since(&s_st, 1, 12, out), 2);
    CHECK_EQ_INT(out[0]->seq, 2);
    CHECK_EQ_INT(med_store_events_since(&s_st, 3, 12, out), 0);
    CHECK_EQ_INT(med_store_events_since(&s_st, 0, 0, out), 0);

    // 重载后顺序与 seq 保持
    init_store();
    CHECK_EQ_INT(med_store_events_since(&s_st, 0, 12, out), 3);
    CHECK_EQ_INT(out[0]->seq, 1);
    CHECK_EQ_INT(out[2]->seq, 3);
}

static void test_ack_discipline(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t batch[3];
    for (uint8_t i = 0; i < 3; i++) {
        batch[i] = make_event(1, (uint8_t)(i + 1u), today, 1, 1797350700000LL);
    }
    med_event_t winners[3];
    CHECK_EQ_INT(med_store_merge_events(&s_st, batch, 3, today, winners), MED_STORE_OK);
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 0); // PUT 不隐式推进

    uint32_t acked = 0;
    CHECK_EQ_INT(med_store_ack(&s_st, 2, &acked), MED_STORE_OK);
    CHECK_EQ_INT(acked, 2);
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 2);

    const int saves_before = s_io.save_count;
    CHECK_EQ_INT(med_store_ack(&s_st, 1, &acked), MED_STORE_OK); // 不回退
    CHECK_EQ_INT(acked, 2);
    CHECK_EQ_INT(s_io.save_count, saves_before); // 未前进不写盘

    CHECK_EQ_INT(med_store_ack(&s_st, 99, &acked), MED_STORE_OK); // 超过 maxSeq 截断
    CHECK_EQ_INT(acked, 3);
    CHECK_EQ_INT(med_store_ack(&s_st, 0, &acked), MED_STORE_OK);
    CHECK_EQ_INT(acked, 3);

    init_store();
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 3);

    // 保存失败：运行态保持旧水位
    io_reset();
    init_store();
    CHECK_EQ_INT(med_store_merge_events(&s_st, batch, 2, today, winners), MED_STORE_OK);
    s_io.fail_save = true;
    CHECK_EQ_INT(med_store_ack(&s_st, 2, &acked), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 0);
    s_io.fail_save = false;
    init_store();
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 0);
}

static void test_day_capacity(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t w = {0};
    // 填满 24 条（6 时段 × 4 项）
    for (uint8_t s = 1; s <= 6; s++) {
        for (uint8_t it = 1; it <= 4; it++) {
            med_event_t e = make_event(s, it, today, 1, 1797350700000LL);
            CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
        }
    }
    CHECK_EQ_INT(med_store_event_count(&s_st), 24);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 24);
    // 第 25 个新键：FULL（运行态不变）
    med_event_t extra = make_event(7, 1, today, 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &extra, 1, today, &w), MED_STORE_ERR_FULL);
    CHECK_EQ_INT(med_store_event_count(&s_st), 24);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 24);
    // 更新已有键仍成功（count 不变，seq 前进）
    med_event_t upd = make_event(3, 2, today, 2, 1797350700000LL + 1000);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &upd, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 25);
    CHECK_EQ_INT(med_store_event_count(&s_st), 24);

    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 24);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 25);
}

static void test_eviction_order_and_dropped(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-15";
    med_event_t w = {0};
    // 4 个分片：12-12、12-13、12-14、12-15（today）
    const char *days[4] = {"2026-12-12", "2026-12-13", "2026-12-14", "2026-12-15"};
    for (int d = 0; d < 4; d++) {
        med_event_t e = make_event(1, 1, days[d], 1, 1797350700000LL);
        CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
    }
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);
    CHECK_EQ_INT(s_st.shard_count, 4);

    // 新日期（仍在 today 之前）触发淘汰：无确认 → 淘汰最早 12-12
    med_event_t e0 = make_event(1, 1, "2026-12-11", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e0, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(s_st.shard_count, 4);
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);
    CHECK_EQ_INT(med_store_dropped(&s_st), 1);
    CHECK(med_store_find_event(&s_st, e0.slot_id, e0.item_id, "2026-12-12") == NULL);
    CHECK(med_store_find_event(&s_st, e0.slot_id, e0.item_id, "2026-12-11") != NULL);
    CHECK_EQ_INT(s_io.erase_count, 1); // 淘汰键已尽力删除

    // 重载后一致
    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);
    CHECK_EQ_INT(med_store_dropped(&s_st), 1);
}

static void test_eviction_prefers_acked_shard_and_protects_today(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-15";
    med_event_t w = {0};
    // 分片 seq 顺序：12-13(seq1)、12-14(seq2)、12-15(seq3) 先建；随后 12-12 得到 seq4。
    // ack(3) 后 12-13/14/15 全确认，12-12（seq4）未确认。
    const char *order[4] = {"2026-12-13", "2026-12-14", "2026-12-15", "2026-12-12"};
    med_event_t evs[4];
    for (int d = 0; d < 4; d++) {
        evs[d] = make_event(1, (uint8_t)(d + 1), order[d], 1, 1797350700000LL);
        CHECK_EQ_INT(med_store_merge_events(&s_st, &evs[d], 1, today, &w), MED_STORE_OK);
    }
    uint32_t acked = 0;
    CHECK_EQ_INT(med_store_ack(&s_st, 3, &acked), MED_STORE_OK); // ack 3
    CHECK_EQ_INT(acked, 3);

    // 新日期 12-16（today=12-16）触发淘汰：优先淘汰已全确认里最早的 12-13，
    // 不是未确认且日期更早的 12-12。
    med_event_t e5 = make_event(1, 9, "2026-12-16", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e5, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK(med_store_find_event(&s_st, evs[0].slot_id, evs[0].item_id, "2026-12-13") == NULL);
    CHECK(med_store_find_event(&s_st, evs[3].slot_id, evs[3].item_id, "2026-12-12") != NULL);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0); // 已全确认分片轮换不计入 dropped
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);

    // 全部确认后新增 today=12-17：剩余分片 12-12/12-14/12-15/12-16 均确认 → 淘汰最早 12-12
    CHECK_EQ_INT(med_store_ack(&s_st, med_store_max_seq(&s_st), &acked), MED_STORE_OK);
    med_event_t e6 = make_event(1, 10, "2026-12-17", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e6, 1, "2026-12-17", &w), MED_STORE_OK);
    CHECK(med_store_find_event(&s_st, evs[3].slot_id, evs[3].item_id, "2026-12-12") == NULL);
    CHECK(med_store_find_event(&s_st, evs[1].slot_id, evs[1].item_id, "2026-12-14") != NULL);
    CHECK(med_store_find_event(&s_st, e6.slot_id, e6.item_id, "2026-12-17") != NULL);
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);

    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);
    CHECK(med_store_find_event(&s_st, e6.slot_id, e6.item_id, "2026-12-17") != NULL);
}

static void test_eviction_dropped_only_counts_unacked(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-15";
    med_event_t w = {0};
    // 12-11 两条（seq1/2），12-12/13/14 各一条（seq3/4/5），全部确认
    const char *days[4] = {"2026-12-11", "2026-12-12", "2026-12-13", "2026-12-14"};
    for (int d = 0; d < 4; d++) {
        med_event_t e = make_event(1, 1, days[d], 1, 1797350700000LL);
        CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
        if (d == 0) {
            med_event_t e2 = make_event(1, 2, days[d], 1, 1797350700001LL);
            CHECK_EQ_INT(med_store_merge_events(&s_st, &e2, 1, today, &w), MED_STORE_OK);
        }
    }
    uint32_t acked = 0;
    CHECK_EQ_INT(med_store_ack(&s_st, med_store_max_seq(&s_st), &acked), MED_STORE_OK);
    CHECK_EQ_INT(acked, 5);

    // 第 5 片 12-15（seq6，未确认）：第①档淘汰已全确认的 12-11（2 条），dropped 保持 0
    med_event_t e15 = make_event(1, 1, "2026-12-15", 1, 1797350700002LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e15, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);

    // 再新增 12-16（seq7）：仍有已全确认的 12-12 可轮换，dropped 仍为 0
    med_event_t e16 = make_event(1, 1, "2026-12-16", 1, 1797350700003LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e16, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);
    CHECK_EQ_INT(med_store_event_count(&s_st), 4);

    // 让 12-13、12-14 也各新增一条未确认记录，使当前 4 个非今日分片全部含未确认记录
    med_event_t batch[2] = {
        make_event(1, 9, "2026-12-13", 1, 1797350700004LL),
        make_event(1, 9, "2026-12-14", 1, 1797350700005LL),
    };
    med_event_t winners[2];
    memset(winners, 0, sizeof(winners));
    CHECK_EQ_INT(med_store_merge_events(&s_st, batch, 2, "2026-12-16", winners), MED_STORE_OK);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);

    // 新建第 5 片且排除今日/受影响日后无全确认候选 → 第②档淘汰最早未确认分片 12-13（2 条），dropped=2
    med_event_t e12 = make_event(1, 1, "2026-12-12", 1, 1797350700006LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e12, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_dropped(&s_st), 2);
    CHECK_EQ_INT(med_store_event_count(&s_st), 5);
    CHECK(med_store_find_event(&s_st, e12.slot_id, e12.item_id, "2026-12-12") != NULL);
    CHECK(med_store_find_event(&s_st, e15.slot_id, e15.item_id, "2026-12-15") != NULL);

    init_store();
    CHECK_EQ_INT(med_store_dropped(&s_st), 2);
    CHECK_EQ_INT(med_store_event_count(&s_st), 5);
}

static void test_merge_atomic_rollback(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t e1 = make_event(1, 1, today, 1, 1797350700000LL);
    med_event_t w = {0};
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e1, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 1);

    // 场景 1：分片保存（第 1 次 save）失败
    med_event_t e2 = make_event(1, 2, today, 1, 1797350700000LL);
    s_io.fail_after = 1;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e2, 1, today, &w), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    CHECK(med_store_find_event(&s_st, e2.slot_id, e2.item_id, today) == NULL);
    CHECK(!med_store_last_save_ok(&s_st));
    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);

    // 场景 2：分片保存成功、meta 保存（第 2 次 save）失败 → 旧分片 blob 被恢复
    s_io.fail_after = 2;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e2, 1, today, &w), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    CHECK(!med_store_last_save_ok(&s_st));
    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 1);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);
    CHECK(med_store_find_event(&s_st, e2.slot_id, e2.item_id, today) == NULL);

    // 场景 3：跨两日批量更新，第 3 次 save（meta）失败 → 两个分片都恢复
    med_event_t y1 = make_event(2, 1, "2026-12-15", 1, 1797350700000LL);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &y1, 1, today, &w), MED_STORE_OK);
    med_event_t upd_today = make_event(1, 1, today, 2, 1797350700000LL + 1000);
    med_event_t upd_yest = make_event(2, 1, "2026-12-15", 2, 1797350700000LL + 1000);
    med_event_t two[2] = {upd_today, upd_yest};
    med_event_t winners[2];
    const int max_before = (int)med_store_max_seq(&s_st);
    s_io.fail_after = 3;
    CHECK_EQ_INT(med_store_merge_events(&s_st, two, 2, today, winners), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_max_seq(&s_st), max_before);
    s_io.fail_after = 0;
    init_store();
    CHECK_EQ_INT(med_store_max_seq(&s_st), max_before);
    const med_event_t *f = med_store_find_event(&s_st, upd_today.slot_id, upd_today.item_id, today);
    CHECK(f != NULL && f->revision == 1);
    f = med_store_find_event(&s_st, upd_yest.slot_id, upd_yest.item_id, "2026-12-15");
    CHECK(f != NULL && f->revision == 1);
}

static void test_shard_corrupt_diagnostic(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t e = make_event(1, 1, today, 1, 1797350700000LL);
    med_event_t w = {0};
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, today, &w), MED_STORE_OK);
    const int saves_before = s_io.save_count;
    corrupt_key("d20261216", 9);
    init_store();
    CHECK_EQ_INT(med_store_event_count(&s_st), 0); // 坏分片视为无记录
    CHECK_EQ_INT(s_st.meta.corrupt_count, 1);      // 诊断计数 +1
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1);     // meta 计数未丢
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1); // 单分片损坏不递增代数
    CHECK(s_io.save_count > saves_before);         // 诊断计数已回写
    CHECK(mem_find(&s_io, "d20261216") == NULL);   // 坏键已删除
    init_store();
    CHECK_EQ_INT(s_st.meta.corrupt_count, 1);
}

static void test_clear_events(void)
{
    io_reset();
    init_store();
    const char *today = "2026-12-16";
    med_event_t e1 = make_event(1, 1, today, 1, 1797350700000LL);
    med_event_t e2 = make_event(1, 2, today, 1, 1797350700000LL);
    med_event_t w = {0};
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e1, 1, today, &w), MED_STORE_OK);
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e2, 1, today, &w), MED_STORE_OK);
    uint32_t acked = 0;
    CHECK_EQ_INT(med_store_ack(&s_st, 1, &acked), MED_STORE_OK);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1);

    // 保存失败：不清除
    s_io.fail_save = true;
    CHECK_EQ_INT(med_store_clear_events(&s_st), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_event_count(&s_st), 2);
    s_io.fail_save = false;

    CHECK_EQ_INT(med_store_clear_events(&s_st), MED_STORE_OK);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 2);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_acked_seq(&s_st), 0);
    CHECK_EQ_INT(med_store_dropped(&s_st), 0);
    CHECK(mem_find(&s_io, "d20261216") == NULL);
    CHECK(mem_find(&s_io, "meta") != NULL);

    init_store();
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 2);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 0);
}

static void test_rem_roundtrip(void)
{
    io_reset();
    init_store();
    CHECK_EQ_INT(med_store_rem_count(&s_st), 0);
    med_rem_entry_t entries[2];
    memset(entries, 0, sizeof(entries));
    CHECK(med_id_parse("0123456789abcdef0123456789abcdef", entries[0].slot_id));
    entries[0].prompt_count = 2;
    entries[0].finished = 0;
    entries[0].next_prompt_at_ms = 1797379200000LL + 20 * 60000;
    entries[0].last_prompt_at_ms = 1797379200000LL + 10 * 60000;
    CHECK(med_id_parse("11223344556677889900aabbccddeeff", entries[1].slot_id));
    entries[1].prompt_count = 4;
    entries[1].finished = 1;
    entries[1].snooze_until_ms = 1797379200000LL + 5 * 60000;
    CHECK_EQ_INT(med_store_rem_set(&s_st, entries, 2), MED_STORE_OK);
    CHECK_EQ_INT(med_store_rem_count(&s_st), 2);
    const med_rem_entry_t *r = med_store_rem_find(&s_st, entries[0].slot_id);
    CHECK(r != NULL && r->prompt_count == 2 && r->finished == 0);
    CHECK(med_store_rem_at(&s_st, 5) == NULL);

    init_store();
    CHECK_EQ_INT(med_store_rem_count(&s_st), 2);
    r = med_store_rem_find(&s_st, entries[1].slot_id);
    CHECK(r != NULL && r->prompt_count == 4 && r->finished == 1);
    CHECK(r != NULL && r->snooze_until_ms == 1797379200000LL + 5 * 60000);

    // 非法条目拒绝
    med_rem_entry_t bad = entries[0];
    bad.prompt_count = 5;
    CHECK_EQ_INT(med_store_rem_set(&s_st, &bad, 1), MED_STORE_ERR_INVALID);
    CHECK_EQ_INT(med_store_rem_count(&s_st), 2);

    // 保存失败：运行态不变
    s_io.fail_save = true;
    CHECK_EQ_INT(med_store_rem_set(&s_st, entries, 1), MED_STORE_ERR_STORAGE);
    CHECK_EQ_INT(med_store_rem_count(&s_st), 2);
    s_io.fail_save = false;

    // 损坏 → 视为空
    corrupt_key("rem", 3);
    init_store();
    CHECK_EQ_INT(med_store_rem_count(&s_st), 0);

    // 清空
    CHECK_EQ_INT(med_store_rem_set(&s_st, entries, 1), MED_STORE_OK);
    CHECK_EQ_INT(med_store_rem_set(&s_st, NULL, 0), MED_STORE_OK);
    CHECK_EQ_INT(med_store_rem_count(&s_st), 0);
}

int main(void)
{
    RUN_TEST(test_init_empty_writes_meta);
    RUN_TEST(test_apply_plan_rules_and_reload);
    RUN_TEST(test_plan_corrupt_treated_empty);
    RUN_TEST(test_meta_corrupt_increments_epoch);
    RUN_TEST(test_merge_new_update_idempotent);
    RUN_TEST(test_events_since_paging_and_batch);
    RUN_TEST(test_ack_discipline);
    RUN_TEST(test_day_capacity);
    RUN_TEST(test_eviction_order_and_dropped);
    RUN_TEST(test_eviction_prefers_acked_shard_and_protects_today);
    RUN_TEST(test_eviction_dropped_only_counts_unacked);
    RUN_TEST(test_merge_atomic_rollback);
    RUN_TEST(test_shard_corrupt_diagnostic);
    RUN_TEST(test_clear_events);
    RUN_TEST(test_rem_roundtrip);
    return test_report();
}
