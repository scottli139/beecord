// med_store_esp 宿主单测（W1 T2.1）：用假 NVS 后端验证 bee_med 适配器——
// 命名空间/键名校验、load/save/erase 与 commit 失败传播、容量统计，
// 以及通过 med_store 完成计划/事件/rem 的持久化与损坏/重启回退。
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "med_store.h"
#include "med_store_esp.h"
#include "nvs.h"
#include "test.h"

// ---------- 假 NVS（内存表 + 失败注入） ----------

#define FAKE_SLOTS 16
#define FAKE_BLOB_MAX 2048

typedef struct {
    bool used;
    char key[16];
    uint32_t len;
    uint8_t data[FAKE_BLOB_MAX];
} fake_blob_t;

typedef struct {
    bool open;
    char ns[16];
    fake_blob_t blobs[FAKE_SLOTS];
    int opens;
    int commits;
    int set_calls;
    int erase_calls;
    bool fail_set;
    bool fail_commit;
    nvs_stats_t stats;
} fake_nvs_t;

static fake_nvs_t s_nvs;

static fake_blob_t *fake_find(const char *key)
{
    for (int i = 0; i < FAKE_SLOTS; i++) {
        if (s_nvs.blobs[i].used && strcmp(s_nvs.blobs[i].key, key) == 0) {
            return &s_nvs.blobs[i];
        }
    }
    return NULL;
}

esp_err_t nvs_open(const char *namespace_name, nvs_open_mode_t open_mode,
                   nvs_handle_t *out_handle)
{
    (void)open_mode;
    s_nvs.opens++;
    if (s_nvs.open) {
        return ESP_OK;
    }
    s_nvs.open = true;
    snprintf(s_nvs.ns, sizeof(s_nvs.ns), "%s", namespace_name);
    *out_handle = 1u;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out_value, size_t *length)
{
    (void)handle;
    if (!s_nvs.open || key == NULL || out_value == NULL || length == NULL) {
        return ESP_FAIL;
    }
    fake_blob_t *b = fake_find(key);
    if (b == NULL) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (*length < b->len) {
        *length = b->len;
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(out_value, b->data, b->len);
    *length = b->len;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length)
{
    (void)handle;
    s_nvs.set_calls++;
    if (!s_nvs.open || key == NULL || value == NULL || strlen(key) > 15u ||
        length > FAKE_BLOB_MAX) {
        return ESP_FAIL;
    }
    if (s_nvs.fail_set) {
        return ESP_FAIL;
    }
    fake_blob_t *b = fake_find(key);
    if (b == NULL) {
        for (int i = 0; i < FAKE_SLOTS; i++) {
            if (!s_nvs.blobs[i].used) {
                b = &s_nvs.blobs[i];
                memset(b, 0, sizeof(*b));
                b->used = true;
                snprintf(b->key, sizeof(b->key), "%s", key);
                break;
            }
        }
    }
    if (b == NULL) {
        return ESP_FAIL;
    }
    memcpy(b->data, value, length);
    b->len = (uint32_t)length;
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char *key)
{
    (void)handle;
    s_nvs.erase_calls++;
    if (!s_nvs.open || key == NULL) {
        return ESP_FAIL;
    }
    fake_blob_t *b = fake_find(key);
    if (b == NULL) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    b->used = false;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    (void)handle;
    s_nvs.commits++;
    return s_nvs.fail_commit ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_get_stats(const char *part_name, nvs_stats_t *nvs_stats)
{
    (void)part_name;
    if (nvs_stats == NULL) {
        return ESP_FAIL;
    }
    *nvs_stats = s_nvs.stats;
    return ESP_OK;
}

// ---------- 构造辅助（与 test_med_store 同口径） ----------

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

static med_event_t make_event(const char *date, int64_t ts)
{
    med_event_t e;
    memset(&e, 0, sizeof(e));
    CHECK(med_id_parse("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", e.event_id));
    CHECK(med_id_parse("0123456789abcdef0123456789abcdef", e.slot_id));
    CHECK(med_id_parse("fedcba9876543210fedcba9876543210", e.item_id));
    memcpy(e.local_date, date, MED_DATE_LEN + 1);
    e.status = MED_STATUS_TAKEN;
    e.auto_flag = 0;
    e.revision = 1;
    e.updated_at_ms = ts;
    e.updated_offset_min = 480;
    e.origin = MED_ORIGIN_DEVICE;
    return e;
}

static med_store_t s_st;

static void test_init_and_stats(void)
{
    memset(&s_nvs, 0, sizeof(s_nvs));
    s_nvs.stats.used_entries = 120u;
    s_nvs.stats.free_entries = 480u;
    s_nvs.stats.available_entries = 455u;
    s_nvs.stats.total_entries = 630u;
    CHECK_EQ_INT(med_store_esp_init(), ESP_OK);
    CHECK(strcmp(s_nvs.ns, "bee_med") == 0);
    CHECK_EQ_INT(med_store_esp_init(), ESP_OK); // 幂等
    CHECK_EQ_INT(s_nvs.opens, 1);
    med_store_esp_stats_t st;
    med_store_esp_get_stats(&st);
    CHECK_EQ_INT(st.used_entries, 120u);
    CHECK_EQ_INT(st.free_entries, 480u);
    CHECK_EQ_INT(st.available_entries, 455u);
    CHECK_EQ_INT(st.total_entries, 630u);
    CHECK(med_store_esp_io() != NULL);
}

static void test_io_roundtrip_key_and_failure_rules(void)
{
    const med_store_io_t *io = med_store_esp_io();
    uint8_t buf[MED_STORE_BLOB_MAX];
    const uint8_t v1[3] = {1, 2, 3};
    const uint8_t v2[4] = {9, 8, 7, 6};
    CHECK_EQ_INT(io->save(NULL, "plan", v1, sizeof(v1)), 0);
    int n = io->load(NULL, "plan", buf, sizeof(buf));
    CHECK_EQ_INT(n, 3);
    CHECK(memcmp(buf, v1, 3) == 0);
    CHECK_EQ_INT(io->load(NULL, "missing", buf, sizeof(buf)), -1);
    // 非法键名（过长 / 未知 / 日分片格式错）一律拒绝，不触碰 NVS
    const int sets_before = s_nvs.set_calls;
    CHECK_EQ_INT(io->save(NULL, "toolongkeyname123", v1, sizeof(v1)), -1);
    CHECK_EQ_INT(io->save(NULL, "other", v1, sizeof(v1)), -1);
    CHECK_EQ_INT(io->save(NULL, "d2026121", v1, sizeof(v1)), -1);
    CHECK_EQ_INT(io->save(NULL, "d2026123a", v1, sizeof(v1)), -1);
    CHECK_EQ_INT(io->save(NULL, "d20261216", v1, sizeof(v1)), 0);
    CHECK_EQ_INT(s_nvs.set_calls, sets_before + 1);
    CHECK_EQ_INT(io->load(NULL, "d20261216", buf, sizeof(buf)), 3);
    // 失败传播：set 失败 / commit 失败都返回 -1 并保留旧值
    s_nvs.fail_set = true;
    CHECK_EQ_INT(io->save(NULL, "plan", v2, sizeof(v2)), -1);
    s_nvs.fail_set = false;
    CHECK_EQ_INT(io->load(NULL, "plan", buf, sizeof(buf)), 3);
    CHECK(memcmp(buf, v1, 3) == 0);
    s_nvs.fail_commit = true;
    CHECK_EQ_INT(io->save(NULL, "plan", v2, sizeof(v2)), -1);
    s_nvs.fail_commit = false;
    // erase 存在 / 不存在均成功，提交失败返回 -1
    CHECK_EQ_INT(io->erase(NULL, "d20261216"), 0);
    CHECK_EQ_INT(io->load(NULL, "d20261216", buf, sizeof(buf)), -1);
    CHECK_EQ_INT(io->erase(NULL, "d20261216"), 0);
    s_nvs.fail_commit = true;
    CHECK_EQ_INT(io->erase(NULL, "plan"), -1);
    s_nvs.fail_commit = false;
}

static void test_store_persist_and_reload_through_nvs(void)
{
    memset(&s_nvs, 0, sizeof(s_nvs));
    s_nvs.open = true;
    s_nvs.opens = 1;
    med_store_init(&s_st, med_store_esp_io(), NULL);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1u);
    CHECK(fake_find("meta") != NULL);
    med_plan_t p = make_plan(2);
    uint32_t digest = 0;
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, &digest), MED_STORE_OK);
    CHECK(fake_find("plan") != NULL);
    med_event_t e = make_event("2026-12-16", 1797350700000LL);
    med_event_t w;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK_EQ_INT(w.seq, 1u);
    CHECK(fake_find("d20261216") != NULL);
    med_rem_entry_t rem;
    memset(&rem, 0, sizeof(rem));
    memcpy(rem.slot_id, p.slots[0].id, MED_ID_BYTES);
    rem.prompt_count = 2u;
    rem.next_prompt_at_ms = 1797351000000LL;
    CHECK_EQ_INT(med_store_rem_set(&s_st, &rem, 1), MED_STORE_OK);
    CHECK(fake_find("rem") != NULL);

    // 模拟断电重启：同一 NVS 重建 med_store
    med_store_init(&s_st, med_store_esp_io(), NULL);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 2u);
    CHECK_EQ_INT(med_store_plan_digest(&s_st), digest);
    CHECK_EQ_INT(med_store_event_count(&s_st), 1u);
    CHECK_EQ_INT(med_store_max_seq(&s_st), 1u);
    const med_rem_entry_t *rr = med_store_rem_find(&s_st, p.slots[0].id);
    CHECK(rr != NULL);
    if (rr != NULL) {
        CHECK_EQ_INT(rr->prompt_count, 2u);
        CHECK_EQ_INT(rr->next_prompt_at_ms, 1797351000000LL);
    }
}

static void test_store_corruption_and_clear_through_nvs(void)
{
    memset(&s_nvs, 0, sizeof(s_nvs));
    s_nvs.open = true;
    s_nvs.opens = 1;
    med_store_init(&s_st, med_store_esp_io(), NULL);
    med_plan_t p = make_plan(1);
    CHECK_EQ_INT(med_store_apply_plan(&s_st, &p, NULL), MED_STORE_OK);
    med_event_t e = make_event("2026-12-16", 1797350700000LL);
    med_event_t w;
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, "2026-12-16", &w), MED_STORE_OK);

    // 日分片损坏：重启后该日视为空、corrupt_count++ 且坏键被 erase
    fake_blob_t *day = fake_find("d20261216");
    CHECK(day != NULL);
    if (day != NULL) {
        day->data[10] ^= 0xFFu;
    }
    med_store_init(&s_st, med_store_esp_io(), NULL);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0u);
    CHECK(fake_find("d20261216") == NULL);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 1u); // meta 仍有效

    // meta 损坏：storeEpoch 递增，plan 保留
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, "2026-12-16", &w), MED_STORE_OK);
    fake_blob_t *meta = fake_find("meta");
    CHECK(meta != NULL);
    if (meta != NULL) {
        meta->data[1] ^= 0x55u;
    }
    med_store_init(&s_st, med_store_esp_io(), NULL);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 2u);
    CHECK_EQ_INT(med_store_plan_version(&s_st), 1u);
    CHECK_EQ_INT(med_store_event_count(&s_st), 0u);

    // 清除事件：删除全部分片键并递增 storeEpoch
    CHECK_EQ_INT(med_store_merge_events(&s_st, &e, 1, "2026-12-16", &w), MED_STORE_OK);
    CHECK(fake_find("d20261216") != NULL);
    CHECK_EQ_INT(med_store_clear_events(&s_st), MED_STORE_OK);
    CHECK(fake_find("d20261216") == NULL);
    CHECK_EQ_INT(med_store_store_epoch(&s_st), 3u);
}

int main(void)
{
    RUN_TEST(test_init_and_stats);
    RUN_TEST(test_io_roundtrip_key_and_failure_rules);
    RUN_TEST(test_store_persist_and_reload_through_nvs);
    RUN_TEST(test_store_corruption_and_clear_through_nvs);
    return test_report();
}
