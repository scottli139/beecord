// 用药提醒固件后端服务实现（med_service.c，W1 T2.2）。
// 核心逻辑硬件无关（宿主 test_med_service 注入时钟/存储/录音状态/提示音钩子）；
// ESP_PLATFORM 下在同一文件追加 FreeRTOS 任务（prio 2 / 4 KB）、动作队列、互斥锁
// 与真实 RTC/录音/提示音/NVS 适配，并提供 med_service_start()。
#include "med_service.h"

#include <stdio.h>
#include <string.h>

#include "med_proto.h"
#include "buzz_proto.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "buzz_recorder.h"
#include "buzz_fw.h"
#include "beep.h"
#include "beep_play.h"
#include "device_model.h"
#include "med_store_esp.h"
#include "rtc_pcf.h"
#include "settings.h"

#define MED_EXT_RAM EXT_RAM_BSS_ATTR
#define SVC_LOGW(...) ESP_LOGW("med", __VA_ARGS__)
#define SVC_LOGI(...) ESP_LOGI("med", __VA_ARGS__)
#else
#define MED_EXT_RAM
#define SVC_LOGW(...) ((void)0)
#define SVC_LOGI(...) ((void)0)
#endif

#define MED_DEFER_MAX 10u
#define MED_TIME_SUSPECT_JUMP_MS (10LL * 60LL * 1000LL)
#define MED_TRUSTED_PERSIST_INTERVAL_MS (60LL * 60LL * 1000LL)

typedef struct {
    char key[12];
    uint32_t len; // 0 = 待删除（墓碑）
    uint8_t data[MED_STORE_BLOB_MAX];
} med_defer_blob_t;

typedef struct {
    bool used;
    uint8_t slot_index;
    uint8_t slot_id[MED_ID_BYTES];
    uint8_t item_count;
    uint8_t item_id[MED_ITEMS_PER_SLOT_MAX][MED_ID_BYTES];
    char date[MED_DATE_LEN + 1];
    int64_t due_ms;
    med_rem_state_t rem;
} med_carry_t;

typedef struct {
    bool inited;
    const med_store_io_t *io;
    void *io_ctx;
    med_service_hooks_t hooks;

    bool time_valid;
    bool time_suspect;
    bool first_sample_done;
    int64_t prev_utc_ms;
    int64_t prev_uptime_ms;
    int16_t utc_offset_min;
    int64_t now_ms;
    int64_t uptime_ms;
    int64_t plan_updated_until_up;
    int64_t time_changed_until_up;
    char local_date[MED_DATE_LEN + 1];
    char local_time[6];
    int64_t last_trusted_ms;

    bool saw_busy;
    bool alert_pending;

    char rem_date[MED_DATE_LEN + 1];
    med_carry_t carry[MED_SLOTS_MAX];
    uint8_t carry_count;

    uint32_t unsaved_count;
    bool defer_mode;
    bool deferred_wrote;
    uint8_t pending_count;
    med_defer_blob_t pending[MED_DEFER_MAX];

    uint32_t id_counter;
} med_service_state_t;

static MED_EXT_RAM med_service_state_t s_svc;
static MED_EXT_RAM med_store_t s_store;
static MED_EXT_RAM med_snapshot_t s_pub;

#ifdef ESP_PLATFORM
static SemaphoreHandle_t s_mutex;
static QueueHandle_t s_action_q;
static TaskHandle_t s_task;
#define MED_ACTION_Q_LEN 8u
#define MED_TASK_PRIO 2u
#define MED_TASK_STACK 6144u

static void svc_lock(void)
{
    if (s_mutex != NULL) {
        xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

static void svc_unlock(void)
{
    if (s_mutex != NULL) {
        xSemaphoreGive(s_mutex);
    }
}
#else
static void svc_lock(void) {}
static void svc_unlock(void) {}
#endif

// ---------- 延迟落盘 IO 包装 ----------

static bool defer_available_locked(void)
{
    return s_svc.io != NULL && s_svc.io->save != NULL;
}

static med_defer_blob_t *pending_find(const char *key)
{
    for (uint8_t i = 0; i < s_svc.pending_count; i++) {
        if (strcmp(s_svc.pending[i].key, key) == 0) {
            return &s_svc.pending[i];
        }
    }
    return NULL;
}

static void pending_put(const char *key, const uint8_t *data, uint32_t len)
{
    med_defer_blob_t *b = pending_find(key);
    if (b == NULL) {
        if (s_svc.pending_count >= MED_DEFER_MAX) {
            SVC_LOGW("deferred pending full, dropping key=%s", key);
            return;
        }
        b = &s_svc.pending[s_svc.pending_count++];
        memset(b, 0, sizeof(*b));
        snprintf(b->key, sizeof(b->key), "%s", key);
    }
    b->len = len;
    if (len > 0u && data != NULL) {
        if (len > sizeof(b->data)) {
            len = (uint32_t)sizeof(b->data);
        }
        memcpy(b->data, data, len);
        b->len = len;
    }
}

static int svc_load(void *ctx, const char *key, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    if (s_svc.io == NULL || s_svc.io->load == NULL) {
        return -1;
    }
    return s_svc.io->load(s_svc.io_ctx, key, buf, cap);
}

static int svc_save(void *ctx, const char *key, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (s_svc.defer_mode && defer_available_locked()) {
        pending_put(key, buf, len);
        s_svc.deferred_wrote = true;
        return 0;
    }
    if (s_svc.io == NULL || s_svc.io->save == NULL) {
        return 0;
    }
    return s_svc.io->save(s_svc.io_ctx, key, buf, len);
}

static int svc_erase(void *ctx, const char *key)
{
    (void)ctx;
    if (s_svc.defer_mode && defer_available_locked()) {
        pending_put(key, NULL, 0u);
        s_svc.deferred_wrote = true;
        return 0;
    }
    if (s_svc.io == NULL || s_svc.io->erase == NULL) {
        return 0;
    }
    return s_svc.io->erase(s_svc.io_ctx, key);
}

static const med_store_io_t s_wrap_io = {
    .load = svc_load,
    .save = svc_save,
    .erase = svc_erase,
};

static bool flush_deferred_locked(void)
{
    if (s_svc.pending_count == 0u) {
        s_svc.unsaved_count = 0u;
        s_svc.deferred_wrote = false;
        return true;
    }
    if (s_svc.io == NULL || s_svc.io->save == NULL) {
        s_svc.pending_count = 0u;
        s_svc.unsaved_count = 0u;
        s_svc.deferred_wrote = false;
        return true;
    }
    // 顺序：日分片 → plan/rem/meta → 淘汰键删除；任一失败保留 pending 供下次重试
    // （已写入的 blob 幂等，重试安全）。
    for (uint8_t i = 0; i < s_svc.pending_count; i++) {
        const med_defer_blob_t *b = &s_svc.pending[i];
        if (b->key[0] == 'd' && b->len > 0u) {
            if (s_svc.io->save(s_svc.io_ctx, b->key, b->data, b->len) != 0) {
                return false;
            }
        }
    }
    static const char *const order[] = {"plan", "rem", "meta"};
    for (size_t k = 0; k < sizeof(order) / sizeof(order[0]); k++) {
        const med_defer_blob_t *b = pending_find(order[k]);
        if (b != NULL && b->len > 0u) {
            if (s_svc.io->save(s_svc.io_ctx, b->key, b->data, b->len) != 0) {
                return false;
            }
        }
    }
    for (uint8_t i = 0; i < s_svc.pending_count; i++) {
        const med_defer_blob_t *b = &s_svc.pending[i];
        if (b->len == 0u) {
            if (s_svc.io->erase != NULL &&
                s_svc.io->erase(s_svc.io_ctx, b->key) != 0) {
                return false;
            }
        }
    }
    s_svc.pending_count = 0u;
    s_svc.unsaved_count = 0u;
    s_svc.deferred_wrote = false;
    return true;
}

static void maybe_flush_if_idle_locked(void)
{
    if (s_svc.defer_mode) {
        return;
    }
    if (s_svc.pending_count > 0u) {
        const bool busy = s_svc.hooks.recorder_busy != NULL &&
                          s_svc.hooks.recorder_busy(s_svc.hooks.ctx);
        if (!busy && !flush_deferred_locked()) {
            SVC_LOGW("med deferred flush failed (pending=%u)", (unsigned)s_svc.pending_count);
        }
    }
}

static bool recorder_busy_locked(void)
{
    return s_svc.hooks.recorder_busy != NULL &&
           s_svc.hooks.recorder_busy(s_svc.hooks.ctx);
}

// ---------- 时间护栏与时钟缓存 ----------

static bool format_local_dt(const rtc_datetime_t *dt, char date[MED_DATE_LEN + 1],
                            char time[6])
{
    if (dt == NULL || !rtc_datetime_valid(dt) || dt->year < 2024u || dt->year > 2099u) {
        return false;
    }
    // 先写宽缓冲并校验长度，避免编译器对 uint8/uint16 宽度做截断告警
    char dbuf[24];
    char tbuf[16];
    const int dn = snprintf(dbuf, sizeof(dbuf), "%04u-%02u-%02u", (unsigned)dt->year,
                            (unsigned)dt->month, (unsigned)dt->day);
    const int tn = snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)dt->hour,
                            (unsigned)dt->minute);
    if (dn != (int)MED_DATE_LEN || tn != 5) {
        return false;
    }
    memcpy(date, dbuf, MED_DATE_LEN + 1);
    memcpy(time, tbuf, 6);
    return med_date_valid(date);
}

static void clear_cached_time_locked(void)
{
    s_svc.time_valid = false;
    s_svc.now_ms = 0;
    s_svc.local_date[0] = '\0';
    s_svc.local_time[0] = '\0';
}

static void refresh_time_locked(void)
{
    med_service_clock_t c;
    memset(&c, 0, sizeof(c));
    if (s_svc.hooks.read_clock != NULL) {
        s_svc.hooks.read_clock(s_svc.hooks.ctx, &c);
    }
    s_svc.uptime_ms = c.uptime_ms;
    char date[MED_DATE_LEN + 1];
    char time[6];
    const bool fields_ok = c.rtc_valid && c.time_synced &&
                           c.utc_offset_min >= MED_OFFSET_MIN &&
                           c.utc_offset_min <= MED_OFFSET_MAX &&
                           format_local_dt(&c.local, date, time);
    if (!fields_ok) {
        clear_cached_time_locked();
        return;
    }
    const int64_t local_s = rtc_datetime_to_epoch(&c.local);
    const int64_t now_ms = (local_s - (int64_t)c.utc_offset_min * 60LL) * 1000LL;
    if (now_ms < MED_EPOCH_MIN_MS) { // 过早（<2024）视为未对时
        clear_cached_time_locked();
        return;
    }
    if (!s_svc.first_sample_done) {
        s_svc.first_sample_done = true;
        if (s_svc.last_trusted_ms > 0 && now_ms < s_svc.last_trusted_ms) {
            s_svc.time_suspect = true; // 启动时 RTC 早于持久化可信时刻：回退可疑
        }
    } else {
        int64_t d_rtc = now_ms - s_svc.prev_utc_ms;
        int64_t d_up = c.uptime_ms - s_svc.prev_uptime_ms;
        int64_t diff = d_rtc - d_up;
        if (diff < 0) {
            diff = -diff;
        }
        if (diff > MED_TIME_SUSPECT_JUMP_MS) {
            if (!s_svc.time_suspect) {
                SVC_LOGW("med time suspect: rtc delta=%lld ms uptime delta=%lld ms",
                         (long long)d_rtc, (long long)d_up);
            }
            s_svc.time_suspect = true;
        }
    }
    s_svc.prev_utc_ms = now_ms;
    s_svc.prev_uptime_ms = c.uptime_ms;
    s_svc.time_valid = true;
    s_svc.utc_offset_min = c.utc_offset_min;
    s_svc.now_ms = now_ms;
    memcpy(s_svc.local_date, date, sizeof(date));
    memcpy(s_svc.local_time, time, sizeof(time));
}

static bool time_ok_locked(void)
{
    return s_svc.time_valid && !s_svc.time_suspect && s_svc.local_date[0] != '\0';
}

static void update_trusted_locked(void)
{
    if (!s_svc.time_valid || s_svc.time_suspect || s_svc.now_ms <= 0) {
        return;
    }
    if (s_svc.last_trusted_ms > 0 &&
        s_svc.now_ms - s_svc.last_trusted_ms < MED_TRUSTED_PERSIST_INTERVAL_MS) {
        return;
    }
    if (s_svc.now_ms <= s_svc.last_trusted_ms) {
        return;
    }
    s_svc.last_trusted_ms = s_svc.now_ms;
    if (s_svc.hooks.set_last_trusted_ms != NULL) {
        s_svc.hooks.set_last_trusted_ms(s_svc.hooks.ctx, s_svc.now_ms);
    }
}

// ---------- 事件/提醒辅助 ----------

static bool slot_active_on(const med_slot_t *slot, const char *date)
{
    if (slot == NULL || !slot->enabled) {
        return false;
    }
    const uint8_t bit = med_days_mask_for_date(date);
    return bit != 0u && (slot->days_mask & bit) != 0u;
}

static uint8_t collect_unfinal_locked(const med_slot_t *slot, const char *date,
                                      uint8_t out_idx[MED_ITEMS_PER_SLOT_MAX])
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < slot->item_count && i < MED_ITEMS_PER_SLOT_MAX; i++) {
        if (med_store_find_event(&s_store, slot->id, slot->items[i].id, date) == NULL) {
            out_idx[n++] = i;
        }
    }
    return n;
}

static uint32_t count_unfinal_ids_locked(const uint8_t slot_id[MED_ID_BYTES],
                                         const uint8_t item_ids[][MED_ID_BYTES],
                                         uint8_t item_count, const char *date)
{
    uint32_t n = 0;
    for (uint8_t i = 0; i < item_count; i++) {
        if (med_store_find_event(&s_store, slot_id, item_ids[i], date) == NULL) {
            n++;
        }
    }
    return n;
}

static void gen_event_id_locked(uint8_t out[MED_ID_BYTES],
                                const uint8_t slot_id[MED_ID_BYTES],
                                const uint8_t item_id[MED_ID_BYTES], const char *date,
                                int64_t now_ms, uint32_t revision)
{
    uint8_t buf[16u + 16u + MED_DATE_LEN + 8u + 4u];
    size_t off = 0;
    memcpy(buf + off, slot_id, MED_ID_BYTES);
    off += MED_ID_BYTES;
    memcpy(buf + off, item_id, MED_ID_BYTES);
    off += MED_ID_BYTES;
    memcpy(buf + off, date, MED_DATE_LEN);
    off += MED_DATE_LEN;
    uint64_t ts = (uint64_t)now_ms;
    for (int i = 0; i < 8; i++) {
        buf[off++] = (uint8_t)(ts >> (8 * i));
    }
    for (int i = 0; i < 4; i++) {
        buf[off++] = (uint8_t)(revision >> (8 * i));
    }
    uint64_t x = ((uint64_t)med_fnv1a32(buf, off) << 32) ^
                 ((uint64_t)s_svc.id_counter++ << 16) ^ 0x9E3779B97F4A7C15ULL;
    bool all_zero = true;
    for (uint8_t i = 0; i < MED_ID_BYTES; i++) {
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        out[i] = (uint8_t)((x * 2685821657736338717ULL) >> 56);
        if (out[i] != 0u) {
            all_zero = false;
        }
    }
    if (all_zero) {
        out[0] = 1u;
    }
}

// 为某 occurrence 的未终态 item 写自动 missed（updatedAt = due+60min）。
// 返回 med_store_merge_events 结果；deferred 模式下累加 unsavedCount。
static int missed_occurrence_locked(const char *date, const uint8_t slot_id[MED_ID_BYTES],
                                    const uint8_t item_ids[][MED_ID_BYTES],
                                    uint8_t item_count, int64_t due_ms, const char *today)
{
    med_event_t evs[MED_ITEMS_PER_SLOT_MAX];
    uint8_t n = 0;
    const int64_t missed_ms = med_missed_timestamp_ms(due_ms);
    for (uint8_t i = 0; i < item_count; i++) {
        if (med_store_find_event(&s_store, slot_id, item_ids[i], date) != NULL) {
            continue;
        }
        med_event_t *e = &evs[n];
        memset(e, 0, sizeof(*e));
        gen_event_id_locked(e->event_id, slot_id, item_ids[i], date, missed_ms, 1u);
        memcpy(e->slot_id, slot_id, MED_ID_BYTES);
        memcpy(e->item_id, item_ids[i], MED_ID_BYTES);
        memcpy(e->local_date, date, MED_DATE_LEN + 1);
        e->status = MED_STATUS_MISSED;
        e->auto_flag = 1u;
        e->revision = 1u;
        e->updated_at_ms = missed_ms;
        e->updated_offset_min = s_svc.utc_offset_min;
        e->origin = MED_ORIGIN_DEVICE;
        n++;
    }
    if (n == 0u) {
        return MED_STORE_OK;
    }
    const uint32_t seq_before = med_store_max_seq(&s_store);
    med_event_t winners[MED_ITEMS_PER_SLOT_MAX];
    const int rc = med_store_merge_events(&s_store, evs, n, today, winners);
    if (rc == MED_STORE_OK && s_svc.defer_mode && s_svc.deferred_wrote) {
        const uint32_t delta = med_store_max_seq(&s_store) - seq_before;
        s_svc.unsaved_count += delta;
    }
    return rc;
}

static med_rem_state_t rem_state_from_entry(const med_rem_entry_t *re)
{
    med_rem_state_t st;
    med_rem_reset(&st);
    if (re != NULL) {
        st.prompt_count = re->prompt_count;
        st.finished = re->finished;
        st.next_prompt_at_ms = re->next_prompt_at_ms;
        st.snooze_until_ms = re->snooze_until_ms;
        st.snoozed = re->snooze_until_ms > 0 ? 1u : 0u;
        st.last_prompt_at_ms = re->last_prompt_at_ms;
    }
    return st;
}

static bool rem_entry_eq(const med_rem_entry_t *a, const med_rem_entry_t *b)
{
    return memcmp(a->slot_id, b->slot_id, MED_ID_BYTES) == 0 &&
           a->prompt_count == b->prompt_count && a->finished == b->finished &&
           a->next_prompt_at_ms == b->next_prompt_at_ms &&
           a->snooze_until_ms == b->snooze_until_ms &&
           a->last_prompt_at_ms == b->last_prompt_at_ms;
}

static bool rem_entries_same_locked(const med_rem_entry_t *entries, uint8_t count)
{
    if (med_store_rem_count(&s_store) != count) {
        return false;
    }
    for (uint8_t i = 0; i < count; i++) {
        const med_rem_entry_t *old = med_store_rem_find(&s_store, entries[i].slot_id);
        if (old == NULL || !rem_entry_eq(old, &entries[i])) {
            return false;
        }
    }
    return true;
}

static void save_rem_entries_locked(const med_rem_entry_t *entries, uint8_t count)
{
    if (rem_entries_same_locked(entries, count)) {
        return;
    }
    if (med_store_rem_set(&s_store, entries, count) != MED_STORE_OK) {
        SVC_LOGW("med rem persist failed");
    }
}

static void process_rem_action_prompt(med_rem_action_t act, int64_t due_ms,
                                      bool *prompt_fired, int64_t *prompt_due,
                                      uint8_t *prompt_slot, uint8_t slot_index)
{
    (void)act;
    if (!*prompt_fired || due_ms < *prompt_due) {
        *prompt_fired = true;
        *prompt_due = due_ms;
        *prompt_slot = slot_index;
    }
}

// 处理跨午夜/跳日后仍处于宽限期的前一日 occurrence（内存 carry，不持久化）。
static void process_carry_locked(int64_t now_ms, const char *today,
                                 bool *prompt_fired, int64_t *prompt_due,
                                 uint8_t *prompt_slot)
{
    for (uint8_t i = 0; i < MED_SLOTS_MAX; i++) {
        med_carry_t *c = &s_svc.carry[i];
        if (!c->used) {
            continue;
        }
        if (count_unfinal_ids_locked(c->slot_id, c->item_id, c->item_count, c->date) == 0u) {
            c->used = false;
            continue;
        }
        med_rem_state_t prev = c->rem;
        const med_rem_action_t act = med_rem_step(&c->rem, now_ms, c->due_ms, true);
        if (act == MED_REM_ACTION_MISS) {
            const int rc = missed_occurrence_locked(c->date, c->slot_id, c->item_id,
                                                    c->item_count, c->due_ms, today);
            if (rc == MED_STORE_OK) {
                c->used = false;
            } else {
                c->rem = prev; // 存储失败：下拍重试
            }
        } else if (act == MED_REM_ACTION_PROMPT) {
            process_rem_action_prompt(act, c->due_ms, prompt_fired, prompt_due, prompt_slot,
                                      c->slot_index);
        }
    }
}

static void process_today_locked(const char *today, int64_t now_ms,
                                 bool *prompt_fired, int64_t *prompt_due,
                                 uint8_t *prompt_slot)
{
    uint8_t active[MED_SLOTS_MAX];
    const uint8_t active_n = med_plan_slots_for_date(&s_store.plan, today, active,
                                                     MED_SLOTS_MAX);
    med_rem_entry_t entries[MED_SLOTS_MAX];
    memset(entries, 0, sizeof(entries));
    uint8_t new_count = 0;

    for (uint8_t a = 0; a < active_n; a++) {
        const uint8_t si = active[a];
        const med_slot_t *slot = &s_store.plan.slots[si];
        int64_t due_ms = 0;
        if (!med_local_to_epoch_ms(today, slot->local_min, s_svc.utc_offset_min, &due_ms)) {
            continue;
        }
        uint8_t unfinal_idx[MED_ITEMS_PER_SLOT_MAX];
        const uint8_t unfinal_n = collect_unfinal_locked(slot, today, unfinal_idx);
        if (unfinal_n == 0u) {
            continue;
        }
        med_rem_state_t rem = rem_state_from_entry(med_store_rem_find(&s_store, slot->id));
        const med_rem_state_t prev = rem;
        const med_rem_action_t act = med_rem_step(&rem, now_ms, due_ms, true);
        if (act == MED_REM_ACTION_MISS) {
            uint8_t item_ids[MED_ITEMS_PER_SLOT_MAX][MED_ID_BYTES];
            for (uint8_t k = 0; k < unfinal_n; k++) {
                memcpy(item_ids[k], slot->items[unfinal_idx[k]].id, MED_ID_BYTES);
            }
            const int rc = missed_occurrence_locked(today, slot->id, item_ids, unfinal_n,
                                                    due_ms, today);
            if (rc == MED_STORE_OK) {
                continue; // 已写 missed：全部终态，不保留 rem 条目
            }
            rem = prev; // 存储失败：下拍重试
        } else if (act == MED_REM_ACTION_PROMPT) {
            process_rem_action_prompt(act, due_ms, prompt_fired, prompt_due, prompt_slot, si);
        }
        if (rem.finished) {
            continue;
        }
        med_rem_entry_t *e = &entries[new_count++];
        memcpy(e->slot_id, slot->id, MED_ID_BYTES);
        e->prompt_count = rem.prompt_count;
        e->finished = rem.finished;
        e->next_prompt_at_ms = rem.next_prompt_at_ms;
        e->snooze_until_ms = rem.snooze_until_ms;
        e->last_prompt_at_ms = rem.last_prompt_at_ms;
    }
    save_rem_entries_locked(entries, new_count);
}

// 跨日：前一日宽限内 occurrence 提取为 carry；已过期写 missed；清空旧日 rem。
static void handle_date_change_locked(const char *today)
{
    const char *prev_date = s_svc.rem_date;
    uint8_t active[MED_SLOTS_MAX];
    const uint8_t active_n = med_plan_slots_for_date(&s_store.plan, prev_date, active,
                                                     MED_SLOTS_MAX);
    memset(s_svc.carry, 0, sizeof(s_svc.carry));
    s_svc.carry_count = 0;
    for (uint8_t a = 0; a < active_n; a++) {
        const uint8_t si = active[a];
        const med_slot_t *slot = &s_store.plan.slots[si];
        int64_t due_ms = 0;
        if (!med_local_to_epoch_ms(prev_date, slot->local_min, s_svc.utc_offset_min, &due_ms)) {
            continue;
        }
        uint8_t unfinal_idx[MED_ITEMS_PER_SLOT_MAX];
        const uint8_t unfinal_n = collect_unfinal_locked(slot, prev_date, unfinal_idx);
        if (unfinal_n == 0u) {
            continue;
        }
        if (s_svc.now_ms >= due_ms + MED_MISS_AFTER_MS) {
            uint8_t item_ids[MED_ITEMS_PER_SLOT_MAX][MED_ID_BYTES];
            for (uint8_t k = 0; k < unfinal_n; k++) {
                memcpy(item_ids[k], slot->items[unfinal_idx[k]].id, MED_ID_BYTES);
            }
            (void)missed_occurrence_locked(prev_date, slot->id, item_ids, unfinal_n, due_ms,
                                           today);
            continue;
        }
        if (s_svc.carry_count < MED_SLOTS_MAX) {
            med_carry_t *c = &s_svc.carry[s_svc.carry_count++];
            c->used = true;
            c->slot_index = si;
            memcpy(c->slot_id, slot->id, MED_ID_BYTES);
            c->item_count = unfinal_n;
            for (uint8_t k = 0; k < unfinal_n; k++) {
                memcpy(c->item_id[k], slot->items[unfinal_idx[k]].id, MED_ID_BYTES);
            }
            memcpy(c->date, prev_date, MED_DATE_LEN + 1);
            c->due_ms = due_ms;
            c->rem = rem_state_from_entry(med_store_rem_find(&s_store, slot->id));
        }
    }
    if (med_store_rem_count(&s_store) > 0u) {
        if (med_store_rem_set(&s_store, NULL, 0u) != MED_STORE_OK) {
            SVC_LOGW("med rem reset failed at date change");
        }
    }
    memcpy(s_svc.rem_date, today, MED_DATE_LEN + 1);
    s_svc.time_changed_until_up = s_svc.uptime_ms + 10000LL;
}

// 当前是否存在到点未处理提醒（宽限期内）；若有取最早到点对应 slot。
static bool find_prompt_locked(int8_t *slot_out, uint8_t *extra_out)
{
    if (extra_out != NULL) {
        *extra_out = 0u;
    }
    if (!time_ok_locked()) {
        return false;
    }
    bool found = false;
    uint8_t due_count = 0;
    int64_t best_due = 0;
    uint8_t best_slot = 0;
    const char *today = s_svc.local_date;
    uint8_t active[MED_SLOTS_MAX];
    const uint8_t active_n = med_plan_slots_for_date(&s_store.plan, today, active,
                                                     MED_SLOTS_MAX);
    for (uint8_t a = 0; a < active_n; a++) {
        const uint8_t si = active[a];
        const med_slot_t *slot = &s_store.plan.slots[si];
        int64_t due_ms = 0;
        if (!med_local_to_epoch_ms(today, slot->local_min, s_svc.utc_offset_min, &due_ms)) {
            continue;
        }
        if (s_svc.now_ms < due_ms || s_svc.now_ms >= due_ms + MED_MISS_AFTER_MS) {
            continue;
        }
        const med_rem_entry_t *rem = med_store_rem_find(&s_store, slot->id);
        if (rem != NULL && rem->snooze_until_ms > 0) {
            continue; // 稍后中：隐藏提醒层，待稍后到点再显示
        }
        uint8_t idx[MED_ITEMS_PER_SLOT_MAX];
        if (collect_unfinal_locked(slot, today, idx) == 0u) {
            continue;
        }
        due_count++;
        if (!found || due_ms < best_due) {
            found = true;
            best_due = due_ms;
            best_slot = si;
        }
    }
    for (uint8_t i = 0; i < MED_SLOTS_MAX; i++) {
        const med_carry_t *c = &s_svc.carry[i];
        if (!c->used) {
            continue;
        }
        if (s_svc.now_ms < c->due_ms || s_svc.now_ms >= c->due_ms + MED_MISS_AFTER_MS) {
            continue;
        }
        if (c->rem.snooze_until_ms > 0) {
            continue;
        }
        if (count_unfinal_ids_locked(c->slot_id, c->item_id, c->item_count, c->date) == 0u) {
            continue;
        }
        due_count++;
        if (!found || c->due_ms < best_due) {
            found = true;
            best_due = c->due_ms;
            best_slot = c->slot_index;
        }
    }
    if (slot_out != NULL) {
        *slot_out = found ? (int8_t)best_slot : -1;
    }
    if (extra_out != NULL) {
        *extra_out = found && due_count > 1u ? (uint8_t)(due_count - 1u) : 0u;
    }
    return found;
}

// ---------- 快照 ----------

static uint8_t weekday_mon0_from_date(const char *date)
{
    const uint8_t bit = med_days_mask_for_date(date);
    for (uint8_t i = 0; i < 7u; i++) {
        if (bit == (uint8_t)(1u << i)) {
            return i;
        }
    }
    return 0u;
}

static uint32_t count_unsynced_locked(void)
{
    const uint32_t acked = med_store_acked_seq(&s_store);
    uint32_t n = 0;
    for (uint8_t sh = 0; sh < s_store.shard_count; sh++) {
        for (uint8_t i = 0; i < s_store.shard_event_count[sh]; i++) {
            if (s_store.events[sh][i].seq > acked) {
                n++;
            }
        }
    }
    return n;
}

static bool event_key_in_plan_locked(const med_event_t *ev)
{
    for (uint8_t si = 0; si < s_store.plan.slot_count; si++) {
        const med_slot_t *slot = &s_store.plan.slots[si];
        if (memcmp(slot->id, ev->slot_id, MED_ID_BYTES) != 0) {
            continue;
        }
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            if (memcmp(slot->items[ii].id, ev->item_id, MED_ID_BYTES) == 0) {
                return true;
            }
        }
    }
    return false;
}

static const med_carry_t *carry_for_slot_locked(uint8_t slot_index)
{
    for (uint8_t i = 0; i < MED_SLOTS_MAX; i++) {
        if (s_svc.carry[i].used && s_svc.carry[i].slot_index == slot_index) {
            return &s_svc.carry[i];
        }
    }
    return NULL;
}

static void publish_locked(void)
{
    memset(&s_pub, 0, sizeof(s_pub));
    s_pub.store_epoch = med_store_store_epoch(&s_store);
    s_pub.plan_version = med_store_plan_version(&s_store);
    s_pub.utc_offset_min = s_svc.utc_offset_min;
    snprintf(s_pub.plan_digest, sizeof(s_pub.plan_digest), "%08x",
             (unsigned)med_store_plan_digest(&s_store));
    s_pub.time_valid = s_svc.time_valid ? 1u : 0u;
    s_pub.time_suspect = s_svc.time_suspect ? 1u : 0u;
    if (s_svc.time_valid) {
        memcpy(s_pub.local_date, s_svc.local_date, sizeof(s_pub.local_date));
        memcpy(s_pub.local_time, s_svc.local_time, sizeof(s_pub.local_time));
        s_pub.weekday = weekday_mon0_from_date(s_svc.local_date);
    }
    s_pub.has_plan = s_store.plan.plan_version != 0u ? 1u : 0u;
    s_pub.slot_count = s_store.plan.plan_version != 0u ? s_store.plan.slot_count : 0u;
    s_pub.buffered_count = med_store_event_count(&s_store);
    s_pub.today_count = (s_svc.time_valid && s_svc.local_date[0] != '\0')
                            ? med_store_today_count(&s_store, s_svc.local_date)
                            : 0u;
    s_pub.unsaved_count = s_svc.unsaved_count;
    s_pub.pending_sync_count = count_unsynced_locked();
    s_pub.max_seq = med_store_max_seq(&s_store);
    s_pub.acked_seq = med_store_acked_seq(&s_store);
    s_pub.oldest_seq = med_store_oldest_seq(&s_store);
    s_pub.dropped = med_store_dropped(&s_store);
    s_pub.recording = recorder_busy_locked() ? 1u : 0u;
    s_pub.alert_pending = s_svc.alert_pending ? 1u : 0u;
    if (s_svc.uptime_ms < s_svc.plan_updated_until_up) {
        s_pub.flags |= MED_SNAP_FLAG_PLAN_UPDATED;
    }
    if (s_svc.uptime_ms < s_svc.time_changed_until_up) {
        s_pub.flags |= MED_SNAP_FLAG_TIME_CHANGED;
    }
    int8_t prompt_slot = -1;
    uint8_t prompt_extra = 0;
    s_pub.prompt_active = find_prompt_locked(&prompt_slot, &prompt_extra) ? 1u : 0u;
    s_pub.prompt_slot = prompt_slot;
    s_pub.prompt_extra_count = prompt_extra;

    for (uint8_t si = 0; si < s_store.plan.slot_count && si < MED_SNAPSHOT_SLOTS; si++) {
        const med_slot_t *slot = &s_store.plan.slots[si];
        med_snapshot_slot_t *dst = &s_pub.slots[si];
        const uint8_t label_len = slot->label_len <= MED_LABEL_MAX ? slot->label_len
                                                                    : MED_LABEL_MAX;
        memcpy(dst->label, slot->label, label_len);
        dst->label[label_len] = '\0';
        med_hhmm_format(slot->local_min, dst->local_time);
        dst->days_mask = slot->days_mask;
        dst->enabled = slot->enabled;
        dst->flags = slot->enabled ? 0u : MED_SNAP_SLOT_DISABLED;
        dst->item_count = slot->item_count <= MED_SNAPSHOT_ITEMS ? slot->item_count
                                                                 : MED_SNAPSHOT_ITEMS;
        dst->snooze_at_min = MED_SNAPSHOT_SNOOZE_NONE;

        const med_carry_t *carry = carry_for_slot_locked(si);
        const bool active_today =
            s_svc.time_valid && (carry != NULL || slot_active_on(slot, s_svc.local_date));
        dst->active_today = active_today ? 1u : 0u;
        const char *status_date = s_svc.local_date;
        int64_t due_ms = 0;
        bool have_due = false;
        if (carry != NULL) {
            status_date = carry->date;
            due_ms = carry->due_ms;
            have_due = s_svc.time_valid;
            dst->flags |= MED_SNAP_SLOT_CROSS_DAY;
            if (strlen(carry->date) >= MED_DATE_LEN) {
                memcpy(dst->date_label, carry->date + 5, 5);
                dst->date_label[5] = '\0';
            }
            dst->prompt_count = carry->rem.prompt_count;
            dst->finished = carry->rem.finished;
            dst->snoozed = carry->rem.snoozed ? 1u : 0u;
            if (carry->rem.snooze_until_ms > 0) {
                int64_t lmin = (carry->rem.snooze_until_ms +
                                (int64_t)s_svc.utc_offset_min * 60000LL) / 60000LL;
                lmin %= 1440LL;
                if (lmin < 0) {
                    lmin += 1440LL;
                }
                dst->snooze_at_min = (uint16_t)lmin;
            }
        } else {
            if (s_svc.time_valid) {
                have_due = med_local_to_epoch_ms(s_svc.local_date, slot->local_min,
                                                 s_svc.utc_offset_min, &due_ms);
            }
            const med_rem_entry_t *re = med_store_rem_find(&s_store, slot->id);
            dst->prompt_count = re != NULL ? re->prompt_count : 0u;
            const bool snoozed = re != NULL && re->snooze_until_ms > 0;
            dst->snoozed = snoozed ? 1u : 0u;
            if (snoozed) {
                int64_t lmin = (re->snooze_until_ms +
                                (int64_t)s_svc.utc_offset_min * 60000LL) / 60000LL;
                lmin %= 1440LL;
                if (lmin < 0) {
                    lmin += 1440LL;
                }
                dst->snooze_at_min = (uint16_t)lmin;
            }
        }

        uint8_t statuses[MED_SNAPSHOT_ITEMS];
        uint8_t unfinal = 0;
        for (uint8_t ii = 0; ii < dst->item_count; ii++) {
            const med_item_t *item = &slot->items[ii];
            med_snapshot_item_t *di = &dst->items[ii];
            const uint8_t nlen = item->name_len <= MED_NAME_MAX ? item->name_len : MED_NAME_MAX;
            const uint8_t dlen = item->dose_len <= MED_DOSE_MAX ? item->dose_len : MED_DOSE_MAX;
            memcpy(di->name, item->name, nlen);
            di->name[nlen] = '\0';
            memcpy(di->dose, item->dose, dlen);
            di->dose[dlen] = '\0';
            di->status = MED_SNAPSHOT_STATUS_NONE;
            const med_event_t *ev = NULL;
            if (s_svc.time_valid && status_date[0] != '\0') {
                ev = med_store_find_event(&s_store, slot->id, item->id, status_date);
            }
            if (ev != NULL) {
                di->status = ev->status;
                di->updated_at_s = (uint32_t)(ev->updated_at_ms / 1000LL);
                if (ev->auto_flag != 0u) {
                    di->flags |= MED_SNAP_ITEM_AUTO;
                }
            } else {
                unfinal++;
            }
            statuses[ii] = ev != NULL ? ev->status : MED_STATUS_NONE;
        }
        const bool due_passed = have_due && s_svc.time_valid && !s_svc.time_suspect &&
                                s_svc.now_ms >= due_ms && active_today;
        uint8_t final_count = 0;
        dst->agg = (uint8_t)med_slot_aggregate(statuses, dst->item_count, due_passed,
                                               dst->snoozed != 0u, &final_count);
        dst->final_count = final_count;
        dst->finished = dst->item_count > 0u && final_count == dst->item_count ? 1u : 0u;
        if (active_today && due_passed && unfinal > 0u && dst->final_count < dst->item_count &&
            s_svc.time_valid && !s_svc.time_suspect) {
            if (dst->prompt_count >= MED_PROMPT_MAX) {
                dst->flags |= MED_SNAP_SLOT_SNOOZE_LIMIT;
            } else if (s_svc.now_ms + MED_SNOOZE_MS > due_ms + MED_MISS_AFTER_MS) {
                dst->flags |= MED_SNAP_SLOT_SNOOZE_WINDOW;
            }
        }
    }

    // 已移除的时段/药品事件补充行（仅有 ID 与状态，无名称）
    if (s_svc.time_valid && s_svc.local_date[0] != '\0') {
        for (uint8_t sh = 0; sh < s_store.shard_count; sh++) {
            if (strcmp(s_store.shard_dates[sh], s_svc.local_date) != 0) {
                continue;
            }
            for (uint8_t i = 0; i < s_store.shard_event_count[sh]; i++) {
                const med_event_t *ev = &s_store.events[sh][i];
                if (event_key_in_plan_locked(ev)) {
                    continue;
                }
                if (s_pub.removed_count >= MED_SNAPSHOT_REMOVED_MAX) {
                    break;
                }
                med_snapshot_removed_t *r = &s_pub.removed[s_pub.removed_count++];
                memcpy(r->slot_id, ev->slot_id, MED_ID_BYTES);
                memcpy(r->item_id, ev->item_id, MED_ID_BYTES);
                r->updated_at_s = (uint32_t)(ev->updated_at_ms / 1000LL);
                r->status = ev->status;
                r->flags = ev->auto_flag != 0u ? MED_SNAP_ITEM_AUTO : 0u;
            }
        }
    }

    if (s_svc.hooks.publish != NULL) {
        s_svc.hooks.publish(s_svc.hooks.ctx, &s_pub);
    }
}

// 首次进入某本地日（重启后无 rem_date）：丢弃属于前一日的 rem 条目（lastPrompt 早于
// 当日零点），避免昨日 promptCount 污染今日同一 slot 的提示节奏。
static void prune_stale_rem_on_day_start_locked(const char *today)
{
    int64_t midnight_ms = 0;
    if (!med_local_to_epoch_ms(today, 0, s_svc.utc_offset_min, &midnight_ms)) {
        return;
    }
    med_rem_entry_t entries[MED_SLOTS_MAX];
    memset(entries, 0, sizeof(entries));
    uint8_t n = 0;
    bool dropped = false;
    const uint8_t old_n = med_store_rem_count(&s_store);
    for (uint8_t i = 0; i < old_n && i < MED_SLOTS_MAX; i++) {
        const med_rem_entry_t *re = med_store_rem_at(&s_store, i);
        if (re == NULL) {
            continue;
        }
        if (re->last_prompt_at_ms > 0 && re->last_prompt_at_ms < midnight_ms) {
            dropped = true;
            continue;
        }
        entries[n++] = *re;
    }
    if (dropped && n != old_n) {
        if (med_store_rem_set(&s_store, entries, n) != MED_STORE_OK) {
            SVC_LOGW("med stale rem prune failed");
        }
    }
}

// ---------- 初始化 / 时间钩子 / tick ----------

void med_service_init(const med_store_io_t *io, void *io_ctx, const med_service_hooks_t *hooks)
{
    memset(&s_svc, 0, sizeof(s_svc));
    s_svc.io = io;
    s_svc.io_ctx = io_ctx;
    if (hooks != NULL) {
        s_svc.hooks = *hooks;
    }
    med_store_init(&s_store, &s_wrap_io, NULL);
    if (s_svc.hooks.get_last_trusted_ms != NULL) {
        s_svc.last_trusted_ms = s_svc.hooks.get_last_trusted_ms(s_svc.hooks.ctx);
    }
    s_svc.inited = true;
    refresh_time_locked();
    publish_locked();
}

void med_service_notify_time_set(int64_t epoch_ms, const rtc_datetime_t *local,
                                 int utc_offset_min)
{
    if (!s_svc.inited) {
        return;
    }
    svc_lock();
    s_svc.time_suspect = false;
    s_svc.last_trusted_ms = epoch_ms;
    if (s_svc.hooks.set_last_trusted_ms != NULL) {
        s_svc.hooks.set_last_trusted_ms(s_svc.hooks.ctx, epoch_ms);
    }
    med_service_clock_t c;
    memset(&c, 0, sizeof(c));
    if (s_svc.hooks.read_clock != NULL) {
        s_svc.hooks.read_clock(s_svc.hooks.ctx, &c);
    }
    s_svc.uptime_ms = c.uptime_ms;
    s_svc.time_changed_until_up = s_svc.uptime_ms + 10000LL;
    s_svc.first_sample_done = true;
    s_svc.prev_utc_ms = epoch_ms;
    s_svc.prev_uptime_ms = c.uptime_ms;
    char date[MED_DATE_LEN + 1];
    char time[6];
    if (local != NULL && utc_offset_min >= MED_OFFSET_MIN && utc_offset_min <= MED_OFFSET_MAX &&
        epoch_ms >= MED_EPOCH_MIN_MS && format_local_dt(local, date, time)) {
        s_svc.time_valid = true;
        s_svc.utc_offset_min = (int16_t)utc_offset_min;
        s_svc.now_ms = epoch_ms;
        memcpy(s_svc.local_date, date, sizeof(date));
        memcpy(s_svc.local_time, time, sizeof(time));
    } else {
        refresh_time_locked();
    }
    const bool busy = recorder_busy_locked();
    if (busy) {
        s_svc.saw_busy = true;
    }
    if (time_ok_locked()) {
        if (s_svc.rem_date[0] == '\0') {
            prune_stale_rem_on_day_start_locked(s_svc.local_date);
            memcpy(s_svc.rem_date, s_svc.local_date, MED_DATE_LEN + 1);
        } else if (strcmp(s_svc.rem_date, s_svc.local_date) != 0) {
            handle_date_change_locked(s_svc.local_date);
        }
        s_svc.defer_mode = busy && defer_available_locked();
        s_svc.deferred_wrote = false;
        bool prompt_fired = false;
        int64_t prompt_due = 0;
        uint8_t prompt_slot = 0;
        process_carry_locked(s_svc.now_ms, s_svc.local_date, &prompt_fired, &prompt_due,
                             &prompt_slot);
        process_today_locked(s_svc.local_date, s_svc.now_ms, &prompt_fired, &prompt_due,
                             &prompt_slot);
        if (prompt_fired && !busy && s_svc.hooks.play_medication_beep != NULL) {
            s_svc.hooks.play_medication_beep(s_svc.hooks.ctx);
        }
        s_svc.defer_mode = false;
        s_svc.deferred_wrote = false;
    }
    publish_locked();
    svc_unlock();
}

void med_service_tick(void)
{
    if (!s_svc.inited) {
        return;
    }
    svc_lock();
    refresh_time_locked();
    const bool busy = recorder_busy_locked();
    bool transition_idle = false;
    if (busy) {
        s_svc.saw_busy = true;
    } else if (s_svc.saw_busy) {
        s_svc.saw_busy = false;
        transition_idle = true;
    }
    if (!busy) {
        maybe_flush_if_idle_locked();
    }
    if (time_ok_locked()) {
        if (s_svc.rem_date[0] == '\0') {
            prune_stale_rem_on_day_start_locked(s_svc.local_date);
            memcpy(s_svc.rem_date, s_svc.local_date, MED_DATE_LEN + 1);
        } else if (strcmp(s_svc.rem_date, s_svc.local_date) != 0) {
            handle_date_change_locked(s_svc.local_date);
        }
        s_svc.defer_mode = busy && defer_available_locked();
        s_svc.deferred_wrote = false;
        bool prompt_fired = false;
        int64_t prompt_due = 0;
        uint8_t prompt_slot = 0;
        process_carry_locked(s_svc.now_ms, s_svc.local_date, &prompt_fired, &prompt_due,
                             &prompt_slot);
        process_today_locked(s_svc.local_date, s_svc.now_ms, &prompt_fired, &prompt_due,
                             &prompt_slot);
        if (prompt_fired && !busy && s_svc.hooks.play_medication_beep != NULL) {
            s_svc.hooks.play_medication_beep(s_svc.hooks.ctx);
        }
        s_svc.defer_mode = false;
        s_svc.deferred_wrote = false;
        if (!busy) {
            update_trusted_locked();
        }
        if (transition_idle) {
            int8_t ps = -1;
            if (find_prompt_locked(&ps, NULL)) {
                s_svc.alert_pending = true;
            }
        }
    }
    publish_locked();
    svc_unlock();
}

// ---------- 动作 ----------

static int apply_taken_or_skipped_locked(const med_action_t *action)
{
    if (s_store.plan.plan_version == 0u || action->slot_index >= s_store.plan.slot_count) {
        return -1;
    }
    const med_slot_t *slot = &s_store.plan.slots[action->slot_index];
    const uint8_t status =
        action->kind == (uint8_t)MED_ACTION_TAKEN ? MED_STATUS_TAKEN : MED_STATUS_SKIPPED;
    const char *today = s_svc.local_date;
    const uint8_t day_bit = med_days_mask_for_date(today);
    const bool active_today = slot->enabled && (slot->days_mask & day_bit) != 0u;
    int64_t due_ms = 0;
    const bool have_due = med_local_to_epoch_ms(today, slot->local_min,
                                                s_svc.utc_offset_min, &due_ms);

    med_event_t evs[MED_ITEMS_PER_SLOT_MAX];
    uint8_t n = 0;
    memset(evs, 0, sizeof(evs));
    if (action->item_index == MED_ACTION_ITEM_ALL) {
        // 整时段：只作用于尚无最终事件的 item；已全部终态则无操作
        if (!active_today || !have_due || s_svc.now_ms < due_ms) {
            return -1;
        }
        for (uint8_t i = 0; i < slot->item_count; i++) {
            if (med_store_find_event(&s_store, slot->id, slot->items[i].id, today) != NULL) {
                continue;
            }
            med_event_t *e = &evs[n];
            gen_event_id_locked(e->event_id, slot->id, slot->items[i].id, today,
                                s_svc.now_ms, 1u);
            memcpy(e->slot_id, slot->id, MED_ID_BYTES);
            memcpy(e->item_id, slot->items[i].id, MED_ID_BYTES);
            memcpy(e->local_date, today, MED_DATE_LEN + 1);
            e->status = status;
            e->auto_flag = 0u;
            e->revision = 1u;
            e->updated_at_ms = s_svc.now_ms;
            e->updated_offset_min = s_svc.utc_offset_min;
            e->origin = MED_ORIGIN_DEVICE;
            n++;
        }
    } else {
        if (action->item_index >= slot->item_count) {
            return -1;
        }
        const med_item_t *item = &slot->items[action->item_index];
        const med_event_t *exist = med_store_find_event(&s_store, slot->id, item->id, today);
        if (exist != NULL) {
            // 回改：重复点击同一终态不产生新 revision
            if (exist->status == status && exist->auto_flag == 0u) {
                return 0;
            }
            med_event_t *e = &evs[0];
            *e = *exist;
            e->status = status;
            e->auto_flag = 0u;
            e->origin = MED_ORIGIN_DEVICE;
            e->revision = exist->revision + 1u;
            e->updated_at_ms = s_svc.now_ms;
            e->updated_offset_min = s_svc.utc_offset_min;
            e->seq = 0u;
            n = 1;
        } else {
            // 补登/新打卡：未到时间、停用或非今日时段拒绝
            if (!active_today || !have_due || s_svc.now_ms < due_ms) {
                return -1;
            }
            med_event_t *e = &evs[0];
            gen_event_id_locked(e->event_id, slot->id, item->id, today, s_svc.now_ms, 1u);
            memcpy(e->slot_id, slot->id, MED_ID_BYTES);
            memcpy(e->item_id, item->id, MED_ID_BYTES);
            memcpy(e->local_date, today, MED_DATE_LEN + 1);
            e->status = status;
            e->auto_flag = 0u;
            e->revision = 1u;
            e->updated_at_ms = s_svc.now_ms;
            e->updated_offset_min = s_svc.utc_offset_min;
            e->origin = MED_ORIGIN_DEVICE;
            n = 1;
        }
    }
    if (n == 0u) {
        return 0;
    }
    const bool busy = recorder_busy_locked();
    s_svc.defer_mode = busy && defer_available_locked();
    s_svc.deferred_wrote = false;
    const uint32_t seq_before = med_store_max_seq(&s_store);
    med_event_t winners[MED_ITEMS_PER_SLOT_MAX];
    const int rc = med_store_merge_events(&s_store, evs, n, today, winners);
    if (rc == MED_STORE_OK && s_svc.defer_mode && s_svc.deferred_wrote) {
        const uint32_t delta = med_store_max_seq(&s_store) - seq_before;
        s_svc.unsaved_count += delta > 0u ? delta : 1u;
    }
    s_svc.defer_mode = false;
    s_svc.deferred_wrote = false;
    if (rc != MED_STORE_OK) {
        return -3;
    }
    return 0;
}

static int apply_snooze_locked(const med_action_t *action)
{
    if (s_store.plan.plan_version == 0u || action->slot_index >= s_store.plan.slot_count) {
        return -1;
    }
    const med_slot_t *slot = &s_store.plan.slots[action->slot_index];
    const char *today = s_svc.local_date;
    if (!slot_active_on(slot, today)) {
        return -1;
    }
    int64_t due_ms = 0;
    if (!med_local_to_epoch_ms(today, slot->local_min, s_svc.utc_offset_min, &due_ms)) {
        return -1;
    }
    uint8_t idx[MED_ITEMS_PER_SLOT_MAX];
    if (collect_unfinal_locked(slot, today, idx) == 0u) {
        return -1;
    }
    med_rem_state_t rem = rem_state_from_entry(med_store_rem_find(&s_store, slot->id));
    if (!med_rem_snooze(&rem, s_svc.now_ms, due_ms)) {
        return -1;
    }
    med_rem_entry_t entries[MED_SLOTS_MAX];
    memset(entries, 0, sizeof(entries));
    uint8_t count = 0;
    for (uint8_t i = 0; i < med_store_rem_count(&s_store) && count < MED_SLOTS_MAX; i++) {
        const med_rem_entry_t *old = med_store_rem_at(&s_store, i);
        if (old != NULL && memcmp(old->slot_id, slot->id, MED_ID_BYTES) != 0) {
            entries[count++] = *old;
        }
    }
    if (count >= MED_SLOTS_MAX) {
        return -1;
    }
    med_rem_entry_t *e = &entries[count++];
    memcpy(e->slot_id, slot->id, MED_ID_BYTES);
    e->prompt_count = rem.prompt_count;
    e->finished = rem.finished;
    e->next_prompt_at_ms = rem.next_prompt_at_ms;
    e->snooze_until_ms = rem.snooze_until_ms;
    e->last_prompt_at_ms = rem.last_prompt_at_ms;

    const bool busy = recorder_busy_locked();
    s_svc.defer_mode = busy && defer_available_locked();
    s_svc.deferred_wrote = false;
    const int rc = med_store_rem_set(&s_store, entries, count);
    if (rc == MED_STORE_OK && s_svc.defer_mode && s_svc.deferred_wrote) {
        s_svc.unsaved_count += 1u;
    }
    s_svc.defer_mode = false;
    s_svc.deferred_wrote = false;
    if (rc != MED_STORE_OK) {
        return -3;
    }
    return 0;
}

// 已移除时段/药品：仅允许对今日已有事件回改（FLAG_IDS 定位，无计划下标）
static int apply_ids_action_locked(const med_action_t *action)
{
    if (action->kind == (uint8_t)MED_ACTION_SNOOZE) {
        return -1;
    }
    const char *today = s_svc.local_date;
    const med_event_t *exist = med_store_find_event(&s_store, action->slot_id,
                                                     action->item_id, today);
    if (exist == NULL) {
        return -1; // 已移除项不可新打卡
    }
    const uint8_t status =
        action->kind == (uint8_t)MED_ACTION_TAKEN ? MED_STATUS_TAKEN : MED_STATUS_SKIPPED;
    if (exist->status == status && exist->auto_flag == 0u) {
        return 0;
    }
    med_event_t ev = *exist;
    ev.status = status;
    ev.auto_flag = 0u;
    ev.origin = MED_ORIGIN_DEVICE;
    ev.revision = exist->revision + 1u;
    ev.updated_at_ms = s_svc.now_ms;
    ev.updated_offset_min = s_svc.utc_offset_min;
    ev.seq = 0u;
    const bool busy = recorder_busy_locked();
    s_svc.defer_mode = busy && defer_available_locked();
    s_svc.deferred_wrote = false;
    const uint32_t seq_before = med_store_max_seq(&s_store);
    med_event_t winner;
    const int rc = med_store_merge_events(&s_store, &ev, 1, today, &winner);
    if (rc == MED_STORE_OK && s_svc.defer_mode && s_svc.deferred_wrote) {
        const uint32_t delta = med_store_max_seq(&s_store) - seq_before;
        s_svc.unsaved_count += delta > 0u ? delta : 1u;
    }
    s_svc.defer_mode = false;
    s_svc.deferred_wrote = false;
    return rc == MED_STORE_OK ? 0 : -3;
}

int med_service_apply_action(const med_action_t *action)
{
    if (!s_svc.inited || action == NULL) {
        return -1;
    }
    if (action->kind != (uint8_t)MED_ACTION_TAKEN &&
        action->kind != (uint8_t)MED_ACTION_SKIPPED &&
        action->kind != (uint8_t)MED_ACTION_SNOOZE) {
        return -1;
    }
    svc_lock();
    refresh_time_locked();
    if (recorder_busy_locked()) {
        s_svc.saw_busy = true;
    }
    maybe_flush_if_idle_locked();
    if (!time_ok_locked()) {
        publish_locked();
        svc_unlock();
        return -2;
    }
    int rc;
    if ((action->flags & MED_ACTION_FLAG_IDS) != 0u) {
        rc = apply_ids_action_locked(action);
    } else if (action->kind == (uint8_t)MED_ACTION_SNOOZE) {
        rc = apply_snooze_locked(action);
    } else {
        rc = apply_taken_or_skipped_locked(action);
    }
    publish_locked();
    svc_unlock();
    return rc;
}

int med_service_post_action(const med_action_t *action)
{
    if (action == NULL) {
        return -1;
    }
#ifdef ESP_PLATFORM
    if (!s_svc.inited || s_action_q == NULL) {
        return -1;
    }
    if (xQueueSend(s_action_q, action, 0) != pdPASS) {
        return -1;
    }
    return 0;
#else
    return med_service_apply_action(action);
#endif
}

// ---------- BLE 命令入口 ----------

int med_service_handle_command(uint8_t req_type, const uint8_t *payload, uint32_t length,
                               uint8_t *resp, size_t resp_cap)
{
    if (!s_svc.inited || resp == NULL) {
        return -1;
    }
    svc_lock();
    refresh_time_locked();
    const bool busy_rec = recorder_busy_locked();
    if (busy_rec) {
        s_svc.saw_busy = true;
    }
    maybe_flush_if_idle_locked();

    med_proto_env_t env;
    memset(&env, 0, sizeof(env));
    env.time_valid = s_svc.time_valid;
    env.time_suspect = s_svc.time_suspect;
    memcpy(env.local_date, s_svc.local_date, sizeof(env.local_date));
    memcpy(env.local_time, s_svc.local_time, sizeof(env.local_time));
    env.write_busy = s_svc.hooks.fw_busy != NULL && s_svc.hooks.fw_busy(s_svc.hooks.ctx);
    env.unsaved_count = s_svc.unsaved_count;

    const bool write_cmd = req_type == (uint8_t)BUZZ_TYPE_MED_PLAN_SET_REQ ||
                           req_type == (uint8_t)BUZZ_TYPE_MED_EVENTS_ACK_REQ ||
                           req_type == (uint8_t)BUZZ_TYPE_MED_EVENT_PUT_REQ;
    const uint32_t seq_before = med_store_max_seq(&s_store);
    const uint32_t plan_before = med_store_plan_version(&s_store);
    if (write_cmd) {
        s_svc.defer_mode = busy_rec && defer_available_locked();
        s_svc.deferred_wrote = false;
    }
    const int n = med_proto_dispatch(&s_store, &env, req_type, payload, length, resp,
                                     resp_cap);
    if (med_store_plan_version(&s_store) != plan_before) {
        s_svc.plan_updated_until_up = s_svc.uptime_ms + 10000LL;
    }
    if (write_cmd) {
        if (s_svc.defer_mode && s_svc.deferred_wrote) {
            if (req_type == (uint8_t)BUZZ_TYPE_MED_EVENT_PUT_REQ) {
                const uint32_t delta = med_store_max_seq(&s_store) - seq_before;
                if (delta > 0u) {
                    s_svc.unsaved_count += delta;
                }
            } else {
                s_svc.unsaved_count += 1u;
            }
        }
        s_svc.defer_mode = false;
        s_svc.deferred_wrote = false;
    }
    publish_locked();
    svc_unlock();
    return n;
}

static volatile bool s_diag_suppress;

void med_service_diag_set_suppress(bool suppress)
{
    s_diag_suppress = suppress;
}

bool med_service_diag_suppressed(void)
{
    return s_diag_suppress;
}

void med_service_get_status(med_service_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!s_svc.inited) {
        return;
    }
    svc_lock();
    refresh_time_locked();
    out->store_epoch = med_store_store_epoch(&s_store);
    out->plan_version = med_store_plan_version(&s_store);
    out->buffered_count = med_store_event_count(&s_store);
    out->today_count = (s_svc.time_valid && s_svc.local_date[0] != '\0')
                           ? med_store_today_count(&s_store, s_svc.local_date)
                           : 0u;
    out->unsaved_count = s_svc.unsaved_count;
    out->max_seq = med_store_max_seq(&s_store);
    out->acked_seq = med_store_acked_seq(&s_store);
    out->oldest_seq = med_store_oldest_seq(&s_store);
    out->dropped = med_store_dropped(&s_store);
    out->time_valid = s_svc.time_valid;
    out->time_suspect = s_svc.time_suspect;
    out->has_plan = s_store.plan.plan_version != 0u;
    out->rem_count = med_store_rem_count(&s_store);
    for (uint8_t i = 0; i < med_store_rem_count(&s_store) && i < MED_STORE_REM_MAX; i++) {
        const med_rem_entry_t *re = med_store_rem_at(&s_store, i);
        if (re == NULL) {
            continue;
        }
        memcpy(out->rem[i].slot_id, re->slot_id, MED_ID_BYTES);
        out->rem[i].prompt_count = re->prompt_count;
        out->rem[i].finished = re->finished;
        out->rem[i].snoozed = re->snooze_until_ms > 0 ? 1u : 0u;
    }
    svc_unlock();
}

#ifdef BEECORD_HAS_PWR_WIDGET
void med_service_diag_copy_rem_prompts(med_diag_rem_prompts_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    svc_lock();
    if (!s_svc.inited) {
        svc_unlock();
        return;
    }
    const uint8_t n = med_store_rem_count(&s_store);
    out->count = n <= MED_STORE_REM_MAX ? n : (uint8_t)MED_STORE_REM_MAX;
    for (uint8_t i = 0; i < out->count; ++i) {
        const med_rem_entry_t *re = med_store_rem_at(&s_store, i);
        if (re != NULL) {
            memcpy(out->items[i].slot_id, re->slot_id, MED_ID_BYTES);
            out->items[i].prompt_count = re->prompt_count;
        }
    }
    svc_unlock();
}
#endif

void med_service_diag_copy_snapshot(med_service_diag_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    svc_lock();
    out->inited = s_svc.inited;
    if (!s_svc.inited) {
        svc_unlock();
        return;
    }
    memcpy(out->local_date, s_svc.local_date, sizeof(out->local_date) - 1u);
    out->local_date[sizeof(out->local_date) - 1u] = '\0';
    out->time_valid = s_svc.time_valid;
    out->time_suspect = s_svc.time_suspect;
    out->last_save_ok = s_store.last_save_ok;
    out->unsaved_count = s_svc.unsaved_count;
    out->today_count = (s_svc.time_valid && s_svc.local_date[0] != '\0')
                           ? med_store_today_count(&s_store, s_svc.local_date)
                           : 0u;
    out->plan = s_store.plan;
    out->meta = s_store.meta;
    const uint8_t rem_n = med_store_rem_count(&s_store);
    out->rem_count = rem_n <= MED_STORE_REM_MAX ? rem_n : (uint8_t)MED_STORE_REM_MAX;
    for (uint8_t i = 0; i < out->rem_count; ++i) {
        const med_rem_entry_t *re = med_store_rem_at(&s_store, i);
        if (re != NULL) {
            out->rem[i] = *re;
        }
    }
    uint32_t n_ev = 0u;
    for (uint8_t sh = 0; sh < s_store.shard_count && n_ev < MED_STORE_MAX_EVENTS; ++sh) {
        for (uint8_t i = 0; i < s_store.shard_event_count[sh] && n_ev < MED_STORE_MAX_EVENTS; ++i) {
            out->events[n_ev++] = s_store.events[sh][i];
        }
    }
    out->event_count = n_ev;
    svc_unlock();
}

void med_service_clear_alert_pending(void)
{
    if (!s_svc.inited) {
        return;
    }
    svc_lock();
    if (s_svc.alert_pending) {
        s_svc.alert_pending = false;
        publish_locked();
    }
    svc_unlock();
}

// ---------- ESP 目标端适配（FreeRTOS 任务/队列/互斥锁 + 真实钩子） ----------

#ifdef ESP_PLATFORM

static void target_read_clock(void *ctx, med_service_clock_t *out)
{
    (void)ctx;
    bool rtc_valid = false;
    rtc_datetime_t local;
    memset(&local, 0, sizeof(local));
    rtc_pcf_clock_snapshot(&local, &rtc_valid);
    const settings_time_context_t tc = settings_get_time_context();
    out->rtc_valid = rtc_valid;
    out->time_synced = tc.synced != 0u;
    out->utc_offset_min = tc.utc_offset_min;
    out->local = local;
    out->uptime_ms = esp_timer_get_time() / 1000LL;
}

static bool target_recorder_busy(void *ctx)
{
    (void)ctx;
    return buzz_recorder_state() != BUZZ_REC_STATE_IDLE;
}

static bool target_fw_busy(void *ctx)
{
    (void)ctx;
    return buzz_fw_busy();
}

static int64_t target_get_last_trusted(void *ctx)
{
    (void)ctx;
    return settings_get_last_trusted_epoch_ms();
}

static void target_set_last_trusted(void *ctx, int64_t epoch_ms)
{
    (void)ctx;
    settings_set_last_trusted_epoch_ms(epoch_ms);
}

static void target_publish(void *ctx, const med_snapshot_t *snap)
{
    (void)ctx;
    device_model_med_publish(snap);
}

static void target_play_beep(void *ctx)
{
    (void)ctx;
    if (!med_service_diag_suppressed()) {
        (void)beep_play(BEEP_EVT_MEDICATION);
    }
}

static const med_service_hooks_t s_target_hooks = {
    .ctx = NULL,
    .read_clock = target_read_clock,
    .recorder_busy = target_recorder_busy,
    .fw_busy = target_fw_busy,
    .get_last_trusted_ms = target_get_last_trusted,
    .set_last_trusted_ms = target_set_last_trusted,
    .publish = target_publish,
    .play_medication_beep = target_play_beep,
};

static void med_task(void *arg)
{
    (void)arg;
    const TickType_t period = pdMS_TO_TICKS(1000);
    TickType_t last_tick = xTaskGetTickCount();
    med_action_t action;
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        if ((now - last_tick) >= period) {
            last_tick = now;
            med_service_tick();
        }
        now = xTaskGetTickCount();
        const TickType_t elapsed = now - last_tick;
        const TickType_t wait = elapsed >= period ? period : period - elapsed;
        if (xQueueReceive(s_action_q, &action, wait) == pdPASS) {
            (void)med_service_apply_action(&action);
        }
    }
}

int med_service_start(void)
{
    if (s_task != NULL) {
        return 0;
    }
    const esp_err_t nvs_rc = med_store_esp_init();
    if (nvs_rc != ESP_OK) {
        SVC_LOGW("med NVS unavailable, runtime-only");
    }
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) {
        return -1;
    }
    med_service_init(med_store_esp_io(), NULL, &s_target_hooks);
    s_action_q = xQueueCreate(MED_ACTION_Q_LEN, sizeof(med_action_t));
    if (s_action_q == NULL) {
        return -1;
    }
    if (xTaskCreate(med_task, "med", MED_TASK_STACK, NULL, MED_TASK_PRIO, &s_task) != pdPASS) {
        s_task = NULL;
        return -1;
    }
    SVC_LOGI("med service up (task prio %u, stack %u)", (unsigned)MED_TASK_PRIO,
             (unsigned)MED_TASK_STACK);
    return 0;
}

#else

int med_service_start(void)
{
    return -1;
}

#endif
