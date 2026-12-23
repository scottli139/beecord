// 用药提醒硬件无关存储实现（med_store.c，W1 T1.4，BUZZLINK.md §8.8）。
#include "med_store.h"

#include <stdio.h>
#include <string.h>

#include "crc16.h"

#define BLOB_HDR 6u
#define BLOB_OVERHEAD 8u // 6 B 头 + 2 B CRC
#define META_PAYLOAD_LEN 37u
#define REM_ENTRY_LEN 41u
#define DAY_RECORD_LEN 68u
#define MED_STORE_KEY_MAX 12u // "dYYYYMMDD" + NUL

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_le64(const uint8_t *p)
{
    return (uint64_t)get_le32(p) | ((uint64_t)get_le32(p + 4) << 32);
}

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}

static void put_le64(uint8_t *p, uint64_t v)
{
    put_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
    put_le32(p + 4, (uint32_t)(v >> 32));
}

// ---------- blob 通用头/CRC ----------

static uint8_t *blob_begin(uint8_t *buf, uint8_t m0, uint8_t m1, uint8_t b3, uint16_t payload_len)
{
    buf[0] = m0;
    buf[1] = m1;
    buf[2] = 1u; // format
    buf[3] = b3;
    put_le16(buf + 4, payload_len);
    return buf + BLOB_HDR;
}

static uint32_t blob_finish(uint8_t *buf, uint16_t payload_len)
{
    const uint16_t crc = buzz_crc16_update(BUZZ_CRC16_INIT, buf, BLOB_HDR + (size_t)payload_len);
    put_le16(buf + BLOB_HDR + payload_len, crc);
    return (uint32_t)BLOB_HDR + payload_len + 2u;
}

static bool blob_check(const uint8_t *buf, uint32_t len, uint8_t m0, uint8_t m1,
                       uint16_t *payload_len, uint8_t *b3)
{
    if (buf == NULL || len < BLOB_OVERHEAD) {
        return false;
    }
    if (buf[0] != m0 || buf[1] != m1 || buf[2] != 1u) {
        return false;
    }
    const uint16_t plen = get_le16(buf + 4);
    if ((uint32_t)plen + BLOB_OVERHEAD != len) {
        return false;
    }
    const uint16_t crc = get_le16(buf + BLOB_HDR + plen);
    const uint16_t calc = buzz_crc16_update(BUZZ_CRC16_INIT, buf, BLOB_HDR + (size_t)plen);
    if (crc != calc) {
        return false;
    }
    if (payload_len != NULL) {
        *payload_len = plen;
    }
    if (b3 != NULL) {
        *b3 = buf[3];
    }
    return true;
}

// ---------- IO 包装 ----------

static bool load_blob(med_store_t *st, const char *key, uint32_t *out_len)
{
    if (st->io == NULL || st->io->load == NULL) {
        return false;
    }
    const int n = st->io->load(st->ctx, key, st->scratch, (uint32_t)sizeof(st->scratch));
    if (n < 0 || (uint32_t)n > sizeof(st->scratch)) {
        return false;
    }
    *out_len = (uint32_t)n;
    return true;
}

static bool io_save(med_store_t *st, const char *key, const uint8_t *buf, uint32_t len)
{
    st->last_save_ok = true;
    if (st->io == NULL || st->io->save == NULL) {
        return true;
    }
    if (st->io->save(st->ctx, key, buf, len) != 0) {
        st->last_save_ok = false;
        return false;
    }
    return true;
}

static void day_key_from_date(const char *date, char key[MED_STORE_KEY_MAX])
{
    uint32_t compact = 0;
    (void)med_date_to_compact(date, &compact);
    snprintf(key, MED_STORE_KEY_MAX, "d%08lu", (unsigned long)compact);
}

// ---------- 分片记录编解码（68 B/条，localDate 由分片键隐含） ----------

static void encode_event_record(uint8_t *p, const med_event_t *e)
{
    memcpy(p, e->event_id, MED_ID_BYTES);
    memcpy(p + 16, e->slot_id, MED_ID_BYTES);
    memcpy(p + 32, e->item_id, MED_ID_BYTES);
    p[48] = e->status;
    p[49] = (uint8_t)((e->auto_flag ? 1u : 0u) |
                      ((e->origin == (uint8_t)MED_ORIGIN_STUDIO ? 1u : 0u) << 1));
    put_le32(p + 50, e->revision);
    put_le64(p + 54, (uint64_t)e->updated_at_ms);
    put_le16(p + 62, (uint16_t)(int16_t)e->updated_offset_min);
    put_le32(p + 64, e->seq);
}

static bool decode_event_record(const uint8_t *p, const char *local_date, med_event_t *e)
{
    memset(e, 0, sizeof(*e));
    memcpy(e->event_id, p, MED_ID_BYTES);
    memcpy(e->slot_id, p + 16, MED_ID_BYTES);
    memcpy(e->item_id, p + 32, MED_ID_BYTES);
    memcpy(e->local_date, local_date, MED_DATE_LEN);
    e->local_date[MED_DATE_LEN] = '\0';
    e->status = p[48];
    const uint8_t flags = p[49];
    if ((flags & (uint8_t)~0x03u) != 0u) {
        return false;
    }
    e->auto_flag = (uint8_t)(flags & 0x01u);
    e->origin = (flags & 0x02u) != 0u ? (uint8_t)MED_ORIGIN_STUDIO : (uint8_t)MED_ORIGIN_DEVICE;
    e->revision = get_le32(p + 50);
    e->updated_at_ms = (int64_t)get_le64(p + 54);
    e->updated_offset_min = (int16_t)get_le16(p + 62);
    e->seq = get_le32(p + 64);
    if (e->seq == 0u) {
        return false;
    }
    return med_event_valid(e);
}

static uint32_t build_day_blob(uint8_t *out, const med_event_t *events, uint8_t count)
{
    if (count > MED_STORE_EVENTS_PER_DAY) {
        return 0u;
    }
    const uint16_t plen = (uint16_t)(count * DAY_RECORD_LEN);
    uint8_t *p = blob_begin(out, 'M', 'D', count, plen);
    for (uint8_t i = 0; i < count; i++) {
        encode_event_record(p, &events[i]);
        p += DAY_RECORD_LEN;
    }
    return blob_finish(out, plen);
}

// ---------- plan blob ----------

static uint32_t build_plan_blob(uint8_t *out, const med_plan_t *plan, uint32_t mirror_epoch)
{
    uint8_t *p = out + BLOB_HDR;
    put_le32(p, plan->plan_version);
    put_le32(p + 4, mirror_epoch);
    const size_t cap = MED_STORE_BLOB_MAX - BLOB_OVERHEAD - 8u;
    const size_t clen = med_plan_canonical(plan, p + 8, cap);
    if (clen == 0u) {
        return 0u;
    }
    const uint16_t plen = (uint16_t)(8u + clen);
    blob_begin(out, 'M', 'P', 0u, plen);
    return blob_finish(out, plen);
}

static bool decode_plan_payload(med_store_t *st, const uint8_t *p, uint32_t len, uint32_t *mirror_out)
{
#define NEED(n)                               \
    do {                                      \
        if (len < (uint32_t)(n)) {            \
            return false;                     \
        }                                     \
    } while (0)
    NEED(8u + 1u);
    const uint32_t version = get_le32(p);
    const uint32_t mirror = get_le32(p + 4);
    p += 8;
    len -= 8u;
    if (version == 0u) {
        return false;
    }
    memset(&st->plan, 0, sizeof(st->plan));
    st->plan.plan_version = version;
    const uint8_t slot_count = *p++;
    len--;
    if (slot_count < 1u || slot_count > MED_SLOTS_MAX) {
        return false;
    }
    st->plan.slot_count = slot_count;
    for (uint8_t si = 0; si < slot_count; si++) {
        med_slot_t *slot = &st->plan.slots[si];
        NEED(MED_ID_BYTES);
        memcpy(slot->id, p, MED_ID_BYTES);
        p += MED_ID_BYTES;
        len -= MED_ID_BYTES;
        NEED(1u);
        const uint8_t llen = *p++;
        len--;
        if (llen < 1u || llen > MED_LABEL_MAX) {
            return false;
        }
        NEED(llen);
        memcpy(slot->label, p, llen);
        slot->label[llen] = '\0';
        slot->label_len = llen;
        p += llen;
        len -= llen;
        NEED(5u);
        slot->local_min = get_le16(p);
        slot->days_mask = p[2];
        slot->enabled = p[3];
        slot->item_count = p[4];
        p += 5;
        len -= 5u;
        if (slot->item_count < 1u || slot->item_count > MED_ITEMS_PER_SLOT_MAX) {
            return false;
        }
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            med_item_t *item = &slot->items[ii];
            NEED(MED_ID_BYTES);
            memcpy(item->id, p, MED_ID_BYTES);
            p += MED_ID_BYTES;
            len -= MED_ID_BYTES;
            NEED(1u);
            const uint8_t nlen = *p++;
            len--;
            if (nlen < 1u || nlen > MED_NAME_MAX) {
                return false;
            }
            NEED(nlen);
            memcpy(item->name, p, nlen);
            item->name[nlen] = '\0';
            item->name_len = nlen;
            p += nlen;
            len -= nlen;
            NEED(1u);
            const uint8_t dlen = *p++;
            len--;
            if (dlen > MED_DOSE_MAX) {
                return false;
            }
            NEED(dlen);
            memcpy(item->dose, p, dlen);
            item->dose[dlen] = '\0';
            item->dose_len = dlen;
            p += dlen;
            len -= dlen;
        }
    }
    if (len != 0u) {
        return false; // 尾部多余字节
    }
    if (!med_plan_valid(&st->plan)) {
        return false;
    }
    if (mirror_out != NULL) {
        *mirror_out = mirror;
    }
    return true;
#undef NEED
}

// ---------- meta blob ----------

static uint32_t build_meta_blob(uint8_t *out, const med_store_meta_t *m,
                                const char (*dates)[MED_DATE_LEN + 1], uint8_t shard_count)
{
    uint32_t compacts[MED_STORE_DAYS_MAX] = {0u, 0u, 0u, 0u};
    for (uint8_t i = 0; i < shard_count && i < MED_STORE_DAYS_MAX; i++) {
        (void)med_date_to_compact(dates[i], &compacts[i]);
    }
    // 日期列表升序写入，保证 blob 字节确定性（与内存分片顺序无关）；未用槽位保持 0
    const uint8_t n = shard_count < MED_STORE_DAYS_MAX ? shard_count : (uint8_t)MED_STORE_DAYS_MAX;
    for (uint8_t i = 0; i < n; i++) {
        for (uint8_t j = (uint8_t)(i + 1u); j < n; j++) {
            if (compacts[j] < compacts[i]) {
                const uint32_t t = compacts[i];
                compacts[i] = compacts[j];
                compacts[j] = t;
            }
        }
    }
    uint8_t *p = blob_begin(out, 'M', 'M', 0u, (uint16_t)META_PAYLOAD_LEN);
    put_le32(p, m->store_epoch);
    put_le32(p + 4, m->next_seq);
    put_le32(p + 8, m->acked_seq);
    put_le32(p + 12, m->dropped);
    put_le32(p + 16, m->corrupt_count);
    p[20] = shard_count;
    p += 21;
    for (uint8_t i = 0; i < MED_STORE_DAYS_MAX; i++) {
        put_le32(p + (size_t)i * 4u, compacts[i]);
    }
    return blob_finish(out, (uint16_t)META_PAYLOAD_LEN);
}

static bool save_meta_now(med_store_t *st)
{
    const uint32_t blen = build_meta_blob(st->scratch, &st->meta, st->shard_dates, st->shard_count);
    return io_save(st, "meta", st->scratch, blen);
}

// ---------- rem blob ----------

static void encode_rem_entry(uint8_t *p, const med_rem_entry_t *e)
{
    memcpy(p, e->slot_id, MED_ID_BYTES);
    p[16] = (uint8_t)((e->prompt_count & 0x07u) | (e->finished ? 0x10u : 0u));
    put_le64(p + 17, (uint64_t)e->next_prompt_at_ms);
    put_le64(p + 25, (uint64_t)e->snooze_until_ms);
    put_le64(p + 33, (uint64_t)e->last_prompt_at_ms);
}

static bool decode_rem_entry(const uint8_t *p, med_rem_entry_t *e)
{
    memset(e, 0, sizeof(*e));
    memcpy(e->slot_id, p, MED_ID_BYTES);
    const uint8_t state = p[16];
    if ((state & (uint8_t)~0x17u) != 0u) {
        return false;
    }
    e->prompt_count = (uint8_t)(state & 0x07u);
    e->finished = (state & 0x10u) != 0u ? 1u : 0u;
    if (e->prompt_count > MED_PROMPT_MAX) {
        return false;
    }
    e->next_prompt_at_ms = (int64_t)get_le64(p + 17);
    e->snooze_until_ms = (int64_t)get_le64(p + 25);
    e->last_prompt_at_ms = (int64_t)get_le64(p + 33);
    if (e->next_prompt_at_ms < 0 || e->snooze_until_ms < 0 || e->last_prompt_at_ms < 0) {
        return false;
    }
    return true;
}

static uint32_t build_rem_blob(uint8_t *out, const med_rem_entry_t *entries, uint8_t count)
{
    const uint16_t plen = (uint16_t)(count * REM_ENTRY_LEN);
    uint8_t *p = blob_begin(out, 'M', 'R', count, plen);
    for (uint8_t i = 0; i < count; i++) {
        encode_rem_entry(p, &entries[i]);
        p += REM_ENTRY_LEN;
    }
    return blob_finish(out, plen);
}

// ---------- 初始化 ----------

void med_store_init(med_store_t *st, const med_store_io_t *io, void *ctx)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->io = io;
    st->ctx = ctx;
    st->last_save_ok = true;
    st->meta.next_seq = 1u;

    // 1) plan（其 payload 的 mirrorEpoch 是 meta 损坏时的 storeEpoch 恢复依据）
    uint32_t len = 0;
    bool plan_ok = false;
    uint32_t mirror_epoch = 0;
    if (load_blob(st, "plan", &len)) {
        uint16_t plen = 0;
        uint8_t b3 = 0;
        if (blob_check(st->scratch, len, 'M', 'P', &plen, &b3) && b3 == 0u &&
            decode_plan_payload(st, st->scratch + BLOB_HDR, plen, &mirror_epoch)) {
            st->plan_digest = med_plan_digest(&st->plan);
            plan_ok = true;
        } else {
            memset(&st->plan, 0, sizeof(st->plan));
            st->plan_digest = 0;
        }
    }

    // 2) meta
    bool meta_ok = false;
    med_store_meta_t parsed;
    memset(&parsed, 0, sizeof(parsed));
    uint32_t compacts[MED_STORE_DAYS_MAX] = {0u, 0u, 0u, 0u};
    uint8_t listed_days = 0;
    if (load_blob(st, "meta", &len)) {
        uint16_t plen = 0;
        uint8_t b3 = 0;
        if (blob_check(st->scratch, len, 'M', 'M', &plen, &b3) && b3 == 0u &&
            plen == META_PAYLOAD_LEN) {
            const uint8_t *p = st->scratch + BLOB_HDR;
            parsed.store_epoch = get_le32(p);
            parsed.next_seq = get_le32(p + 4);
            parsed.acked_seq = get_le32(p + 8);
            parsed.dropped = get_le32(p + 12);
            parsed.corrupt_count = get_le32(p + 16);
            listed_days = p[20];
            p += 21;
            for (uint8_t i = 0; i < MED_STORE_DAYS_MAX; i++) {
                compacts[i] = get_le32(p + (size_t)i * 4u);
            }
            bool ok = parsed.next_seq >= 1u && parsed.acked_seq <= parsed.next_seq - 1u &&
                      listed_days <= MED_STORE_DAYS_MAX;
            for (uint8_t i = 0; ok && i < MED_STORE_DAYS_MAX; i++) {
                if (i < listed_days) {
                    char date[MED_DATE_LEN + 1];
                    med_date_from_compact(compacts[i], date);
                    if (compacts[i] == 0u || !med_date_valid(date)) {
                        ok = false;
                        break;
                    }
                    for (uint8_t j = 0; j < i; j++) {
                        if (compacts[j] == compacts[i]) {
                            ok = false;
                            break;
                        }
                    }
                } else if (compacts[i] != 0u) {
                    ok = false;
                }
            }
            meta_ok = ok;
        }
    }

    if (meta_ok) {
        st->meta = parsed;
        uint32_t bad = 0;
        for (uint8_t i = 0; i < listed_days; i++) {
            char date[MED_DATE_LEN + 1];
            char key[MED_STORE_KEY_MAX];
            med_date_from_compact(compacts[i], date);
            day_key_from_date(date, key);
            bool ok = false;
            if (load_blob(st, key, &len)) {
                uint16_t plen = 0;
                uint8_t b3 = 0;
                if (blob_check(st->scratch, len, 'M', 'D', &plen, &b3) &&
                    b3 <= MED_STORE_EVENTS_PER_DAY &&
                    plen == (uint16_t)(b3 * DAY_RECORD_LEN)) {
                    ok = true;
                    const uint8_t wc = b3;
                    for (uint8_t j = 0; j < wc; j++) {
                        if (!decode_event_record(st->scratch + BLOB_HDR + (size_t)j * DAY_RECORD_LEN,
                                                 date, &st->work[j])) {
                            ok = false;
                            break;
                        }
                    }
                    for (uint8_t j = 0; ok && j < wc; j++) {
                        for (uint8_t k = (uint8_t)(j + 1u); k < wc; k++) {
                            if (med_event_same_key(&st->work[j], &st->work[k])) {
                                ok = false;
                                break;
                            }
                        }
                    }
                    if (ok && st->shard_count < MED_STORE_DAYS_MAX) {
                        const uint8_t idx = st->shard_count++;
                        memcpy(st->shard_dates[idx], date, MED_DATE_LEN + 1);
                        st->shard_event_count[idx] = wc;
                        if (wc > 0u) {
                            memcpy(st->events[idx], st->work, (size_t)wc * sizeof(med_event_t));
                        }
                    } else if (ok) {
                        ok = false;
                    }
                }
            }
            if (!ok) {
                bad++;
                if (st->io != NULL && st->io->erase != NULL) {
                    (void)st->io->erase(st->ctx, key);
                }
            }
        }
        if (bad > 0u) {
            st->meta.corrupt_count += bad;
            (void)save_meta_now(st);
        }
    } else {
        // meta 缺失/损坏：计数归零并递增 storeEpoch（镜像代数 + 1；镜像不可用则 1）
        memset(&st->meta, 0, sizeof(st->meta));
        st->meta.store_epoch = (plan_ok ? mirror_epoch : 0u) + 1u;
        st->meta.next_seq = 1u;
        st->shard_count = 0;
        (void)save_meta_now(st);
        // 同步有效 plan 的镜像代数，使下一次 meta 损坏仍能继续递增（best effort）
        if (plan_ok && mirror_epoch != st->meta.store_epoch) {
            const uint32_t plen = build_plan_blob(st->scratch, &st->plan, st->meta.store_epoch);
            if (plen > 0u) {
                (void)io_save(st, "plan", st->scratch, plen);
            }
        }
    }

    // 3) rem（损坏视为空，不阻断）
    if (load_blob(st, "rem", &len)) {
        uint16_t plen = 0;
        uint8_t b3 = 0;
        if (blob_check(st->scratch, len, 'M', 'R', &plen, &b3) && b3 <= MED_STORE_REM_MAX &&
            plen == (uint16_t)(b3 * REM_ENTRY_LEN)) {
            bool ok = true;
            for (uint8_t i = 0; i < b3; i++) {
                if (!decode_rem_entry(st->scratch + BLOB_HDR + (size_t)i * REM_ENTRY_LEN,
                                      &st->rem[i])) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                st->rem_count = b3;
            }
        }
    }
}

// ---------- 读取接口 ----------

uint32_t med_store_plan_version(const med_store_t *st)
{
    return st != NULL ? st->plan.plan_version : 0u;
}

uint32_t med_store_plan_digest(const med_store_t *st)
{
    return st != NULL ? st->plan_digest : 0u;
}

uint32_t med_store_store_epoch(const med_store_t *st)
{
    return st != NULL ? st->meta.store_epoch : 0u;
}

uint32_t med_store_max_seq(const med_store_t *st)
{
    return (st != NULL && st->meta.next_seq > 0u) ? st->meta.next_seq - 1u : 0u;
}

uint32_t med_store_acked_seq(const med_store_t *st)
{
    return st != NULL ? st->meta.acked_seq : 0u;
}

uint32_t med_store_dropped(const med_store_t *st)
{
    return st != NULL ? st->meta.dropped : 0u;
}

uint32_t med_store_event_count(const med_store_t *st)
{
    if (st == NULL) {
        return 0u;
    }
    uint32_t n = 0;
    for (uint8_t i = 0; i < st->shard_count; i++) {
        n += st->shard_event_count[i];
    }
    return n;
}

static int shard_index(const med_store_t *st, const char *date)
{
    for (uint8_t i = 0; i < st->shard_count; i++) {
        if (strcmp(st->shard_dates[i], date) == 0) {
            return (int)i;
        }
    }
    return -1;
}

uint32_t med_store_today_count(const med_store_t *st, const char *today)
{
    if (st == NULL || today == NULL || today[0] == '\0') {
        return 0u;
    }
    const int idx = shard_index(st, today);
    return idx >= 0 ? st->shard_event_count[idx] : 0u;
}

uint32_t med_store_oldest_seq(const med_store_t *st)
{
    if (st == NULL) {
        return 0u;
    }
    uint32_t oldest = 0u;
    for (uint8_t s = 0; s < st->shard_count; s++) {
        for (uint8_t i = 0; i < st->shard_event_count[s]; i++) {
            const uint32_t seq = st->events[s][i].seq;
            if (oldest == 0u || seq < oldest) {
                oldest = seq;
            }
        }
    }
    return oldest;
}

const med_event_t *med_store_find_event(const med_store_t *st, const uint8_t slot_id[MED_ID_BYTES],
                                        const uint8_t item_id[MED_ID_BYTES], const char *local_date)
{
    if (st == NULL || local_date == NULL) {
        return NULL;
    }
    const int idx = shard_index(st, local_date);
    if (idx < 0) {
        return NULL;
    }
    for (uint8_t i = 0; i < st->shard_event_count[idx]; i++) {
        const med_event_t *e = &st->events[idx][i];
        if (memcmp(e->slot_id, slot_id, MED_ID_BYTES) == 0 &&
            memcmp(e->item_id, item_id, MED_ID_BYTES) == 0) {
            return e;
        }
    }
    return NULL;
}

uint32_t med_store_events_since(const med_store_t *st, uint32_t since_seq, uint32_t limit,
                                const med_event_t **out)
{
    if (st == NULL || out == NULL || limit == 0u) {
        return 0u;
    }
    uint32_t count = 0;
    uint32_t cursor = since_seq;
    while (count < limit) {
        const med_event_t *best = NULL;
        for (uint8_t s = 0; s < st->shard_count; s++) {
            for (uint8_t i = 0; i < st->shard_event_count[s]; i++) {
                const med_event_t *e = &st->events[s][i];
                if (e->seq > cursor && (best == NULL || e->seq < best->seq)) {
                    best = e;
                }
            }
        }
        if (best == NULL) {
            break;
        }
        out[count++] = best;
        cursor = best->seq;
    }
    return count;
}

// ---------- 计划写入 ----------

int med_store_apply_plan(med_store_t *st, const med_plan_t *plan, uint32_t *digest_out)
{
    if (st == NULL || plan == NULL || !med_plan_valid(plan)) {
        return MED_STORE_ERR_INVALID;
    }
    const uint32_t digest = med_plan_digest(plan);
    const uint32_t current = st->plan.plan_version;
    if (plan->plan_version == current) {
        if (current != 0u && digest == st->plan_digest) {
            if (digest_out != NULL) {
                *digest_out = digest;
            }
            return MED_STORE_OK; // 幂等，不写存储
        }
        return MED_STORE_ERR_CONFLICT;
    }
    if (plan->plan_version < current) {
        return MED_STORE_ERR_CONFLICT;
    }
    const uint32_t blen = build_plan_blob(st->scratch, plan, st->meta.store_epoch);
    if (blen == 0u) {
        return MED_STORE_ERR_INVALID;
    }
    if (!io_save(st, "plan", st->scratch, blen)) {
        return MED_STORE_ERR_STORAGE;
    }
    st->plan = *plan;
    st->plan_digest = digest;
    if (digest_out != NULL) {
        *digest_out = digest;
    }
    return MED_STORE_OK;
}

// ---------- 事件写入 ----------

static bool date_in(const char dates[][MED_DATE_LEN + 1], uint8_t n, const char *date)
{
    for (uint8_t i = 0; i < n; i++) {
        if (strcmp(dates[i], date) == 0) {
            return true;
        }
    }
    return false;
}

static bool apply_event_to_row(med_event_t *row, uint8_t *count, const med_event_t *ev)
{
    for (uint8_t i = 0; i < *count; i++) {
        if (med_event_same_key(&row[i], ev)) {
            row[i] = *ev;
            return true;
        }
    }
    if (*count >= MED_STORE_EVENTS_PER_DAY) {
        return false;
    }
    row[*count] = *ev;
    (*count)++;
    return true;
}

static bool date_all_acked_final(const med_store_t *st, const char *date,
                                 const med_event_t *pend, uint8_t pend_n)
{
    for (uint8_t p = 0; p < pend_n; p++) {
        if (strcmp(pend[p].local_date, date) == 0) {
            return false; // 本批将修改该日，新 seq 必在 acked 之上
        }
    }
    const int idx = shard_index(st, date);
    if (idx < 0) {
        return false;
    }
    for (uint8_t i = 0; i < st->shard_event_count[idx]; i++) {
        if (st->events[idx][i].seq > st->meta.acked_seq) {
            return false;
        }
    }
    return true;
}

// 保存失败回滚：已写过的受影响分片恢复旧内容（运行态尚未变更，可重建旧 blob）；
// 本次新建的分片键尽力删除。最后把 last_save_ok 还原为失败态由调用方负责。
static void rollback_saved_shards(med_store_t *st, const char aff[][MED_DATE_LEN + 1], uint8_t saved_n)
{
    for (uint8_t i = 0; i < saved_n; i++) {
        char key[MED_STORE_KEY_MAX];
        day_key_from_date(aff[i], key);
        const int idx = shard_index(st, aff[i]);
        if (idx >= 0) {
            const uint32_t blen = build_day_blob(st->scratch, st->events[idx],
                                                 st->shard_event_count[idx]);
            if (blen > 0u && st->io != NULL && st->io->save != NULL) {
                (void)st->io->save(st->ctx, key, st->scratch, blen);
            }
        } else if (st->io != NULL && st->io->erase != NULL) {
            (void)st->io->erase(st->ctx, key);
        }
    }
}

static void remove_shard_row(med_store_t *st, int idx)
{
    const uint8_t last = (uint8_t)(st->shard_count - 1u);
    if ((uint8_t)idx != last) {
        memcpy(st->shard_dates[idx], st->shard_dates[last], MED_DATE_LEN + 1);
        st->shard_event_count[idx] = st->shard_event_count[last];
        memcpy(st->events[idx], st->events[last], sizeof(st->events[0]));
    }
    st->shard_event_count[last] = 0;
    st->shard_count--;
}

int med_store_merge_events(med_store_t *st, const med_event_t *in, uint8_t count,
                           const char *today, med_event_t *winners)
{
    if (st == NULL || in == NULL || winners == NULL || count == 0u ||
        count > MED_STORE_MERGE_MAX) {
        return MED_STORE_ERR_INVALID;
    }
    const char *today_s = (today != NULL) ? today : "";
    for (uint8_t i = 0; i < count; i++) {
        if (!med_event_valid(&in[i])) {
            return MED_STORE_ERR_INVALID;
        }
        if (today_s[0] != '\0' && med_date_compare(in[i].local_date, today_s) > 0) {
            return MED_STORE_ERR_INVALID;
        }
        for (uint8_t j = (uint8_t)(i + 1u); j < count; j++) {
            if (med_event_same_key(&in[i], &in[j])) {
                return MED_STORE_ERR_INVALID;
            }
        }
    }

    med_event_t pend[MED_STORE_MERGE_MAX];
    uint8_t pend_n = 0;
    uint32_t next_seq = st->meta.next_seq;

    // 1) 决策：逐条按合并全序决定胜者与新 seq（不修改运行态）
    for (uint8_t i = 0; i < count; i++) {
        const med_event_t *cur = NULL;
        for (uint8_t p = 0; p < pend_n; p++) {
            if (med_event_same_key(&pend[p], &in[i])) {
                cur = &pend[p];
                break;
            }
        }
        if (cur == NULL) {
            cur = med_store_find_event(st, in[i].slot_id, in[i].item_id, in[i].local_date);
        }
        if (cur != NULL) {
            if (med_event_compare(&in[i], cur) > 0) {
                med_event_t nr = in[i];
                nr.seq = next_seq++;
                bool replaced = false;
                for (uint8_t p = 0; p < pend_n; p++) {
                    if (med_event_same_key(&pend[p], &nr)) {
                        pend[p] = nr;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced) {
                    pend[pend_n++] = nr;
                }
                winners[i] = nr;
            } else {
                winners[i] = *cur;
            }
        } else {
            // 新逻辑键：单日分片容量 = 现有记录 + 本批将新增的逻辑键
            uint32_t logical = 0;
            const int idx = shard_index(st, in[i].local_date);
            if (idx >= 0) {
                logical = st->shard_event_count[idx];
            }
            for (uint8_t p = 0; p < pend_n; p++) {
                if (strcmp(pend[p].local_date, in[i].local_date) != 0) {
                    continue;
                }
                if (med_store_find_event(st, pend[p].slot_id, pend[p].item_id,
                                         pend[p].local_date) == NULL) {
                    logical++;
                }
            }
            if (logical >= MED_STORE_EVENTS_PER_DAY) {
                return MED_STORE_ERR_FULL;
            }
            med_event_t nr = in[i];
            nr.seq = next_seq++;
            pend[pend_n++] = nr;
            winners[i] = nr;
        }
    }
    if (pend_n == 0u) {
        return MED_STORE_OK; // 全部本地胜出/完全相等：不消耗 seq、不写存储
    }

    // 2) 受影响日期与分片保留规划（新建分片超 4 片时按 §8.8.6 淘汰）
    char aff[MED_STORE_MERGE_MAX][MED_DATE_LEN + 1];
    uint8_t aff_n = 0;
    for (uint8_t p = 0; p < pend_n; p++) {
        if (!date_in(aff, aff_n, pend[p].local_date)) {
            memcpy(aff[aff_n], pend[p].local_date, MED_DATE_LEN + 1);
            aff_n++;
        }
    }
    char new_dates[MED_STORE_DAYS_MAX][MED_DATE_LEN + 1];
    uint8_t new_count = st->shard_count;
    for (uint8_t i = 0; i < new_count; i++) {
        memcpy(new_dates[i], st->shard_dates[i], MED_DATE_LEN + 1);
    }
    char evicted[MED_STORE_DAYS_MAX][MED_DATE_LEN + 1];
    uint8_t evicted_n = 0;
    uint32_t dropped_add = 0;

    for (uint8_t a = 0; a < aff_n; a++) {
        if (date_in(new_dates, new_count, aff[a])) {
            continue;
        }
        if (new_count < MED_STORE_DAYS_MAX) {
            memcpy(new_dates[new_count++], aff[a], MED_DATE_LEN + 1);
            continue;
        }
        // 淘汰候选：排除今日分片与本批受影响日期；先已全确认里最早，再最早者
        int victim = -1;
        for (uint8_t d = 0; d < new_count; d++) {
            const char *date = new_dates[d];
            if (today_s[0] != '\0' && strcmp(date, today_s) == 0) {
                continue;
            }
            if (date_in(aff, aff_n, date)) {
                continue;
            }
            if (!date_all_acked_final(st, date, pend, pend_n)) {
                continue;
            }
            if (victim < 0 || med_date_compare(date, new_dates[victim]) < 0) {
                victim = (int)d;
            }
        }
        if (victim < 0) {
            for (uint8_t d = 0; d < new_count; d++) {
                const char *date = new_dates[d];
                if (today_s[0] != '\0' && strcmp(date, today_s) == 0) {
                    continue;
                }
                if (date_in(aff, aff_n, date)) {
                    continue;
                }
                if (victim < 0 || med_date_compare(date, new_dates[victim]) < 0) {
                    victim = (int)d;
                }
            }
        }
        if (victim < 0) {
            return MED_STORE_ERR_FULL;
        }
        const int si = shard_index(st, new_dates[victim]);
        if (si >= 0 && !date_all_acked_final(st, new_dates[victim], pend, pend_n)) {
            dropped_add += st->shard_event_count[si];
        }
        if (evicted_n < MED_STORE_DAYS_MAX) {
            memcpy(evicted[evicted_n++], new_dates[victim], MED_DATE_LEN + 1);
        }
        // 移除被淘汰日期并把新日期补入
        if ((uint8_t)victim != (uint8_t)(new_count - 1u)) {
            memcpy(new_dates[victim], new_dates[new_count - 1u], MED_DATE_LEN + 1);
        }
        new_count--;
        memcpy(new_dates[new_count++], aff[a], MED_DATE_LEN + 1);
    }

    // 3) 持久化：先受影响日分片，最后 meta（失败回滚已写分片，运行态不动）
    uint8_t saved_n = 0;
    for (uint8_t a = 0; a < aff_n; a++) {
        uint8_t wc = 0;
        const int idx = shard_index(st, aff[a]);
        if (idx >= 0) {
            wc = st->shard_event_count[idx];
            if (wc > 0u) {
                memcpy(st->work, st->events[idx], (size_t)wc * sizeof(med_event_t));
            }
        }
        for (uint8_t p = 0; p < pend_n; p++) {
            if (strcmp(pend[p].local_date, aff[a]) != 0) {
                continue;
            }
            if (!apply_event_to_row(st->work, &wc, &pend[p])) {
                rollback_saved_shards(st, aff, saved_n);
                st->last_save_ok = false;
                return MED_STORE_ERR_FULL;
            }
        }
        const uint32_t blen = build_day_blob(st->scratch, st->work, wc);
        char key[MED_STORE_KEY_MAX];
        day_key_from_date(aff[a], key);
        if (blen == 0u || !io_save(st, key, st->scratch, blen)) {
            rollback_saved_shards(st, aff, saved_n);
            st->last_save_ok = false;
            return MED_STORE_ERR_STORAGE;
        }
        saved_n = (uint8_t)(a + 1u);
    }

    med_store_meta_t m = st->meta;
    m.next_seq = next_seq;
    m.dropped += dropped_add;
    const uint32_t mlen = build_meta_blob(st->scratch, &m, new_dates, new_count);
    if (mlen == 0u || !io_save(st, "meta", st->scratch, mlen)) {
        rollback_saved_shards(st, aff, saved_n);
        st->last_save_ok = false;
        return MED_STORE_ERR_STORAGE;
    }

    // 4) 提交运行态
    for (uint8_t e = 0; e < evicted_n; e++) {
        const int idx = shard_index(st, evicted[e]);
        if (idx >= 0) {
            remove_shard_row(st, idx);
        }
    }
    for (uint8_t a = 0; a < aff_n; a++) {
        if (shard_index(st, aff[a]) < 0 && st->shard_count < MED_STORE_DAYS_MAX) {
            const uint8_t idx = st->shard_count++;
            memcpy(st->shard_dates[idx], aff[a], MED_DATE_LEN + 1);
            st->shard_event_count[idx] = 0;
        }
    }
    for (uint8_t p = 0; p < pend_n; p++) {
        const int idx = shard_index(st, pend[p].local_date);
        if (idx >= 0) {
            (void)apply_event_to_row(st->events[idx], &st->shard_event_count[idx], &pend[p]);
        }
    }
    st->meta = m;
    if (st->io != NULL && st->io->erase != NULL) {
        for (uint8_t e = 0; e < evicted_n; e++) {
            char key[MED_STORE_KEY_MAX];
            day_key_from_date(evicted[e], key);
            (void)st->io->erase(st->ctx, key);
        }
    }
    return MED_STORE_OK;
}

int med_store_ack(med_store_t *st, uint32_t through_seq, uint32_t *acked_out)
{
    if (st == NULL) {
        return MED_STORE_ERR_INVALID;
    }
    const uint32_t max_seq = med_store_max_seq(st);
    const uint32_t clamped = through_seq > max_seq ? max_seq : through_seq;
    const uint32_t new_acked = clamped > st->meta.acked_seq ? clamped : st->meta.acked_seq;
    if (new_acked != st->meta.acked_seq) {
        med_store_meta_t m = st->meta;
        m.acked_seq = new_acked;
        const uint32_t blen = build_meta_blob(st->scratch, &m, st->shard_dates, st->shard_count);
        if (blen == 0u || !io_save(st, "meta", st->scratch, blen)) {
            return MED_STORE_ERR_STORAGE;
        }
        st->meta = m;
    }
    if (acked_out != NULL) {
        *acked_out = st->meta.acked_seq;
    }
    return MED_STORE_OK;
}

int med_store_clear_events(med_store_t *st)
{
    if (st == NULL) {
        return MED_STORE_ERR_INVALID;
    }
    med_store_meta_t m = st->meta;
    m.store_epoch += 1u;
    m.next_seq = 1u;
    m.acked_seq = 0u;
    m.dropped = 0u;
    m.corrupt_count = 0u;
    const uint32_t blen = build_meta_blob(st->scratch, &m, NULL, 0u);
    if (blen == 0u || !io_save(st, "meta", st->scratch, blen)) {
        return MED_STORE_ERR_STORAGE;
    }
    if (st->io != NULL && st->io->erase != NULL) {
        for (uint8_t i = 0; i < st->shard_count; i++) {
            char key[MED_STORE_KEY_MAX];
            day_key_from_date(st->shard_dates[i], key);
            (void)st->io->erase(st->ctx, key);
        }
    }
    for (uint8_t i = 0; i < MED_STORE_DAYS_MAX; i++) {
        st->shard_event_count[i] = 0;
    }
    st->shard_count = 0;
    st->meta = m;
    return MED_STORE_OK;
}

// ---------- 提醒簿记 ----------

uint8_t med_store_rem_count(const med_store_t *st)
{
    return st != NULL ? st->rem_count : 0u;
}

const med_rem_entry_t *med_store_rem_at(const med_store_t *st, uint8_t idx)
{
    if (st == NULL || idx >= st->rem_count) {
        return NULL;
    }
    return &st->rem[idx];
}

const med_rem_entry_t *med_store_rem_find(const med_store_t *st, const uint8_t slot_id[MED_ID_BYTES])
{
    if (st == NULL || slot_id == NULL) {
        return NULL;
    }
    for (uint8_t i = 0; i < st->rem_count; i++) {
        if (memcmp(st->rem[i].slot_id, slot_id, MED_ID_BYTES) == 0) {
            return &st->rem[i];
        }
    }
    return NULL;
}

int med_store_rem_set(med_store_t *st, const med_rem_entry_t *entries, uint8_t count)
{
    if (st == NULL || count > MED_STORE_REM_MAX || (count > 0u && entries == NULL)) {
        return MED_STORE_ERR_INVALID;
    }
    for (uint8_t i = 0; i < count; i++) {
        if (entries[i].prompt_count > MED_PROMPT_MAX || entries[i].finished > 1u ||
            entries[i].next_prompt_at_ms < 0 || entries[i].snooze_until_ms < 0 ||
            entries[i].last_prompt_at_ms < 0) {
            return MED_STORE_ERR_INVALID;
        }
    }
    const uint32_t blen = build_rem_blob(st->scratch, entries, count);
    if (blen == 0u || !io_save(st, "rem", st->scratch, blen)) {
        return MED_STORE_ERR_STORAGE;
    }
    if (count > 0u) {
        memcpy(st->rem, entries, (size_t)count * sizeof(med_rem_entry_t));
    }
    st->rem_count = count;
    return MED_STORE_OK;
}

bool med_store_last_save_ok(const med_store_t *st)
{
    return st != NULL ? st->last_save_ok : false;
}
