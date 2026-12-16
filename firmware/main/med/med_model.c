// 用药提醒硬件无关模型实现（med_model.c，W1 T1.4，BUZZLINK.md §8.8）。
#include "med_model.h"

#include <string.h>

// ---------- 文本 ----------

bool med_utf8_valid(const char *s, size_t len)
{
    if (s == NULL && len > 0u) {
        return false;
    }
    const uint8_t *p = (const uint8_t *)s;
    size_t i = 0;
    while (i < len) {
        const uint8_t c = p[i];
        if (c < 0x80u) {
            if (c < 0x20u || c == 0x7Fu) {
                return false; // NUL / 控制字符
            }
            i += 1;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1u >= len) {
                return false;
            }
            const uint8_t c1 = p[i + 1u];
            if ((c1 & 0xC0u) != 0x80u) {
                return false;
            }
            const uint32_t cp = ((uint32_t)(c & 0x1Fu) << 6) | (uint32_t)(c1 & 0x3Fu);
            if (cp < 0x80u) {
                return false; // overlong
            }
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2u >= len) {
                return false;
            }
            const uint8_t c1 = p[i + 1u];
            const uint8_t c2 = p[i + 2u];
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) {
                return false;
            }
            const uint32_t cp = ((uint32_t)(c & 0x0Fu) << 12) |
                                ((uint32_t)(c1 & 0x3Fu) << 6) | (uint32_t)(c2 & 0x3Fu);
            if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                return false;
            }
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3u >= len) {
                return false;
            }
            const uint8_t c1 = p[i + 1u];
            const uint8_t c2 = p[i + 2u];
            const uint8_t c3 = p[i + 3u];
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) {
                return false;
            }
            const uint32_t cp = ((uint32_t)(c & 0x07u) << 18) |
                                ((uint32_t)(c1 & 0x3Fu) << 12) |
                                ((uint32_t)(c2 & 0x3Fu) << 6) | (uint32_t)(c3 & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) {
                return false;
            }
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

bool med_text_trimmed_nonempty(const char *s, size_t len)
{
    if (s == NULL) {
        return false;
    }
    size_t b = 0;
    size_t e = len;
    while (b < e) {
        const char c = s[b];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        b++;
    }
    while (e > b) {
        const char c = s[e - 1u];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        e--;
    }
    return e > b;
}

// ---------- ID ----------

bool med_id_parse(const char *hex32, uint8_t out[MED_ID_BYTES])
{
    if (hex32 == NULL || out == NULL || strlen(hex32) != MED_ID_HEX_LEN) {
        return false;
    }
    for (size_t i = 0; i < MED_ID_BYTES; i++) {
        uint8_t v = 0;
        for (int half = 0; half < 2; half++) {
            const char c = hex32[i * 2u + (size_t)half];
            uint8_t d;
            if (c >= '0' && c <= '9') {
                d = (uint8_t)(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                d = (uint8_t)(c - 'a' + 10);
            } else {
                return false; // 大写或其它字符非法：规范为小写 hex
            }
            v = (uint8_t)((v << 4) | d);
        }
        out[i] = v;
    }
    return true;
}

void med_id_format(const uint8_t id[MED_ID_BYTES], char out[MED_ID_HEX_LEN + 1])
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < MED_ID_BYTES; i++) {
        out[i * 2u] = hex[id[i] >> 4];
        out[i * 2u + 1u] = hex[id[i] & 0x0Fu];
    }
    out[MED_ID_HEX_LEN] = '\0';
}

bool med_id_is_zero(const uint8_t id[MED_ID_BYTES])
{
    for (size_t i = 0; i < MED_ID_BYTES; i++) {
        if (id[i] != 0u) {
            return false;
        }
    }
    return true;
}

// ---------- 日期 / 时间 ----------

static bool is_leap_year(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static int days_in_month(int y, int m)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) {
        return 0;
    }
    return (m == 2 && is_leap_year(y)) ? 29 : days[m - 1];
}

static bool parse_date_fields(const char *s, int *y, int *m, int *d)
{
    if (s == NULL || strlen(s) != MED_DATE_LEN) {
        return false;
    }
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            if (s[i] != '-') {
                return false;
            }
        } else if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    *y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    *m = (s[5] - '0') * 10 + (s[6] - '0');
    *d = (s[8] - '0') * 10 + (s[9] - '0');
    return true;
}

bool med_date_valid(const char *date)
{
    int y = 0, m = 0, d = 0;
    if (!parse_date_fields(date, &y, &m, &d)) {
        return false;
    }
    if (y < 2024 || y > 2099) {
        return false;
    }
    if (m < 1 || m > 12) {
        return false;
    }
    if (d < 1 || d > days_in_month(y, m)) {
        return false;
    }
    return true;
}

int med_date_compare(const char *a, const char *b)
{
    const int c = strcmp(a, b);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

bool med_date_to_compact(const char *date, uint32_t *out)
{
    int y = 0, m = 0, d = 0;
    if (out == NULL || !med_date_valid(date) || !parse_date_fields(date, &y, &m, &d)) {
        return false;
    }
    *out = (uint32_t)(y * 10000 + m * 100 + d);
    return true;
}

void med_date_from_compact(uint32_t compact, char out[MED_DATE_LEN + 1])
{
    const unsigned y = compact / 10000u;
    const unsigned m = (compact / 100u) % 100u;
    const unsigned d = compact % 100u;
    out[0] = (char)('0' + (y / 1000u) % 10u);
    out[1] = (char)('0' + (y / 100u) % 10u);
    out[2] = (char)('0' + (y / 10u) % 10u);
    out[3] = (char)('0' + y % 10u);
    out[4] = '-';
    out[5] = (char)('0' + (m / 10u) % 10u);
    out[6] = (char)('0' + m % 10u);
    out[7] = '-';
    out[8] = (char)('0' + (d / 10u) % 10u);
    out[9] = (char)('0' + d % 10u);
    out[10] = '\0';
}

bool med_hhmm_parse(const char *s, uint16_t *minutes)
{
    if (s == NULL || minutes == NULL || strlen(s) != 5u || s[2] != ':') {
        return false;
    }
    for (int i = 0; i < 5; i++) {
        if (i == 2) {
            continue;
        }
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    const unsigned h = (unsigned)((s[0] - '0') * 10 + (s[1] - '0'));
    const unsigned m = (unsigned)((s[3] - '0') * 10 + (s[4] - '0'));
    if (h > 23u || m > 59u) {
        return false;
    }
    *minutes = (uint16_t)(h * 60u + m);
    return true;
}

void med_hhmm_format(uint16_t minutes, char out[6])
{
    const unsigned h = minutes / 60u;
    const unsigned m = minutes % 60u;
    out[0] = (char)('0' + (h / 10u) % 10u);
    out[1] = (char)('0' + h % 10u);
    out[2] = ':';
    out[3] = (char)('0' + (m / 10u) % 10u);
    out[4] = (char)('0' + m % 10u);
    out[5] = '\0';
}

// 公历 → 1970-01-01 起的天数（Howard Hinnant days_from_civil）。
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= m <= 2u;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned mp = (m > 2u) ? (m - 3u) : (m + 9u); // m - 3 (mod 12) → 0..11
    const unsigned doy = (153u * mp + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (int64_t)era * 146097LL + (int64_t)doe - 719468LL;
}

uint8_t med_days_mask_from_weekday(int rtc_weekday)
{
    if (rtc_weekday < 0 || rtc_weekday > 6) {
        return 0u;
    }
    return (uint8_t)(1u << ((rtc_weekday + 6) % 7)); // 0=周日 → bit6；1=周一 → bit0
}

uint8_t med_days_mask_for_date(const char *date)
{
    int y = 0, m = 0, d = 0;
    if (!med_date_valid(date) || !parse_date_fields(date, &y, &m, &d)) {
        return 0u;
    }
    const int64_t days = days_from_civil(y, (unsigned)m, (unsigned)d);
    // 1970-01-01 为周四（0=周日口径的 4）
    const int weekday_sun0 = (int)(((days + 4) % 7 + 7) % 7);
    return (uint8_t)(1u << ((weekday_sun0 + 6) % 7));
}

bool med_local_to_epoch_ms(const char *date, uint16_t local_min, int16_t offset_min,
                           int64_t *out_ms)
{
    int y = 0, m = 0, d = 0;
    if (out_ms == NULL || local_min >= 1440u || offset_min < MED_OFFSET_MIN ||
        offset_min > MED_OFFSET_MAX || !med_date_valid(date) ||
        !parse_date_fields(date, &y, &m, &d)) {
        return false;
    }
    const int64_t days = days_from_civil(y, (unsigned)m, (unsigned)d);
    *out_ms = days * 86400000LL + (int64_t)local_min * 60000LL - (int64_t)offset_min * 60000LL;
    return true;
}

// ---------- 计划 ----------

bool med_plan_valid(const med_plan_t *plan)
{
    if (plan == NULL || plan->plan_version == 0u || plan->slot_count < 1u ||
        plan->slot_count > MED_SLOTS_MAX) {
        return false;
    }
    for (uint8_t si = 0; si < plan->slot_count; si++) {
        const med_slot_t *slot = &plan->slots[si];
        if (slot->label_len < 1u || slot->label_len > MED_LABEL_MAX ||
            !med_utf8_valid(slot->label, slot->label_len) ||
            !med_text_trimmed_nonempty(slot->label, slot->label_len)) {
            return false;
        }
        if (slot->local_min >= 1440u || slot->days_mask == 0u || (slot->days_mask & 0x80u) != 0u ||
            slot->enabled > 1u || slot->item_count < 1u ||
            slot->item_count > MED_ITEMS_PER_SLOT_MAX) {
            return false;
        }
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            const med_item_t *item = &slot->items[ii];
            if (item->name_len < 1u || item->name_len > MED_NAME_MAX ||
                !med_utf8_valid(item->name, item->name_len) ||
                !med_text_trimmed_nonempty(item->name, item->name_len)) {
                return false;
            }
            if (item->dose_len > MED_DOSE_MAX || !med_utf8_valid(item->dose, item->dose_len)) {
                return false;
            }
        }
    }
    // ID 在计划内唯一（时段 ID 之间、药品 ID 全局）
    for (uint8_t i = 0; i < plan->slot_count; i++) {
        for (uint8_t j = (uint8_t)(i + 1u); j < plan->slot_count; j++) {
            if (memcmp(plan->slots[i].id, plan->slots[j].id, MED_ID_BYTES) == 0) {
                return false;
            }
        }
    }
    for (uint8_t si = 0; si < plan->slot_count; si++) {
        const med_slot_t *slot = &plan->slots[si];
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            for (uint8_t sj = si; sj < plan->slot_count; sj++) {
                const med_slot_t *other = &plan->slots[sj];
                const uint8_t start = (sj == si) ? (uint8_t)(ii + 1u) : 0u;
                for (uint8_t jj = start; jj < other->item_count; jj++) {
                    if (memcmp(slot->items[ii].id, other->items[jj].id, MED_ID_BYTES) == 0) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

uint32_t med_fnv1a32(const uint8_t *data, size_t len)
{
    uint32_t h = 0x811c9dc5u;
    for (size_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= 0x01000193u;
    }
    return h;
}

static uint32_t fnv_update(uint32_t h, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x01000193u;
    }
    return h;
}

size_t med_plan_canonical(const med_plan_t *plan, uint8_t *out, size_t cap)
{
    if (plan == NULL || out == NULL) {
        return 0u;
    }
    // 先算总长再写入（避免半截输出）
    size_t total = 1u + (size_t)plan->slot_count;
    for (uint8_t si = 0; si < plan->slot_count; si++) {
        const med_slot_t *slot = &plan->slots[si];
        total += MED_ID_BYTES + 1u + (size_t)slot->label_len + 2u + 1u + 1u + 1u;
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            const med_item_t *item = &slot->items[ii];
            total += MED_ID_BYTES + 1u + (size_t)item->name_len + 1u + (size_t)item->dose_len;
        }
    }
    if (cap < total) {
        return 0u;
    }
    uint8_t *p = out;
    *p++ = plan->slot_count;
    for (uint8_t si = 0; si < plan->slot_count; si++) {
        const med_slot_t *slot = &plan->slots[si];
        memcpy(p, slot->id, MED_ID_BYTES);
        p += MED_ID_BYTES;
        *p++ = slot->label_len;
        memcpy(p, slot->label, slot->label_len);
        p += slot->label_len;
        *p++ = (uint8_t)(slot->local_min & 0xFFu);
        *p++ = (uint8_t)(slot->local_min >> 8);
        *p++ = slot->days_mask;
        *p++ = slot->enabled ? 1u : 0u;
        *p++ = slot->item_count;
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            const med_item_t *item = &slot->items[ii];
            memcpy(p, item->id, MED_ID_BYTES);
            p += MED_ID_BYTES;
            *p++ = item->name_len;
            memcpy(p, item->name, item->name_len);
            p += item->name_len;
            *p++ = item->dose_len;
            memcpy(p, item->dose, item->dose_len);
            p += item->dose_len;
        }
    }
    return (size_t)(p - out);
}

uint32_t med_plan_digest(const med_plan_t *plan)
{
    if (plan == NULL) {
        return 0u;
    }
    uint32_t h = 0x811c9dc5u;
    h = fnv_update(h, &plan->slot_count, 1u);
    for (uint8_t si = 0; si < plan->slot_count; si++) {
        const med_slot_t *slot = &plan->slots[si];
        h = fnv_update(h, slot->id, MED_ID_BYTES);
        const uint8_t llen = slot->label_len;
        h = fnv_update(h, &llen, 1u);
        h = fnv_update(h, slot->label, llen);
        const uint8_t tlo[2] = {(uint8_t)(slot->local_min & 0xFFu),
                                (uint8_t)(slot->local_min >> 8)};
        h = fnv_update(h, tlo, 2u);
        const uint8_t tail[3] = {slot->days_mask, slot->enabled ? 1u : 0u, slot->item_count};
        h = fnv_update(h, tail, 3u);
        for (uint8_t ii = 0; ii < slot->item_count; ii++) {
            const med_item_t *item = &slot->items[ii];
            h = fnv_update(h, item->id, MED_ID_BYTES);
            const uint8_t nlen = item->name_len;
            h = fnv_update(h, &nlen, 1u);
            h = fnv_update(h, item->name, nlen);
            const uint8_t dlen = item->dose_len;
            h = fnv_update(h, &dlen, 1u);
            h = fnv_update(h, item->dose, dlen);
        }
    }
    return h;
}

uint8_t med_plan_slots_for_date(const med_plan_t *plan, const char *date,
                                uint8_t *slot_indices, uint8_t max)
{
    if (plan == NULL || slot_indices == NULL) {
        return 0u;
    }
    const uint8_t day_bit = med_days_mask_for_date(date);
    if (day_bit == 0u) {
        return 0u;
    }
    uint8_t n = 0;
    for (uint8_t si = 0; si < plan->slot_count && si < MED_SLOTS_MAX; si++) {
        const med_slot_t *slot = &plan->slots[si];
        if (!slot->enabled || (slot->days_mask & day_bit) == 0u) {
            continue;
        }
        if (n >= max) {
            break;
        }
        slot_indices[n++] = si;
    }
    return n;
}

// ---------- 事件与合并全序 ----------

bool med_status_valid(uint8_t status)
{
    return status == (uint8_t)MED_STATUS_TAKEN || status == (uint8_t)MED_STATUS_SKIPPED ||
           status == (uint8_t)MED_STATUS_MISSED;
}

bool med_origin_valid(uint8_t origin)
{
    return origin == (uint8_t)MED_ORIGIN_DEVICE || origin == (uint8_t)MED_ORIGIN_STUDIO;
}

bool med_event_valid(const med_event_t *e)
{
    if (e == NULL) {
        return false;
    }
    if (!med_status_valid(e->status) || e->auto_flag > 1u || !med_origin_valid(e->origin)) {
        return false;
    }
    if (e->origin == (uint8_t)MED_ORIGIN_STUDIO && e->auto_flag != 0u) {
        return false; // Studio 写入必须 auto=false
    }
    if (e->revision < 1u) {
        return false;
    }
    if (e->updated_at_ms < MED_EPOCH_MIN_MS || e->updated_at_ms > MED_EPOCH_MAX_MS) {
        return false;
    }
    if (e->updated_offset_min < MED_OFFSET_MIN || e->updated_offset_min > MED_OFFSET_MAX) {
        return false;
    }
    return med_date_valid(e->local_date);
}

bool med_event_same_key(const med_event_t *a, const med_event_t *b)
{
    return memcmp(a->slot_id, b->slot_id, MED_ID_BYTES) == 0 &&
           memcmp(a->item_id, b->item_id, MED_ID_BYTES) == 0 &&
           memcmp(a->local_date, b->local_date, MED_DATE_LEN + 1u) == 0;
}

int med_event_compare(const med_event_t *a, const med_event_t *b)
{
    if (a->updated_at_ms != b->updated_at_ms) {
        return a->updated_at_ms > b->updated_at_ms ? 1 : -1;
    }
    if (a->revision != b->revision) {
        return a->revision > b->revision ? 1 : -1;
    }
    const unsigned ra = a->origin == (uint8_t)MED_ORIGIN_STUDIO ? 1u : 0u;
    const unsigned rb = b->origin == (uint8_t)MED_ORIGIN_STUDIO ? 1u : 0u;
    if (ra != rb) {
        return ra > rb ? 1 : -1;
    }
    const int c = memcmp(a->event_id, b->event_id, MED_ID_BYTES);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

bool med_event_newer(const med_event_t *a, const med_event_t *b)
{
    return med_event_compare(a, b) > 0;
}

bool med_event_equal(const med_event_t *a, const med_event_t *b)
{
    return med_event_compare(a, b) == 0;
}

// ---------- 时段聚合 ----------

med_agg_t med_slot_aggregate(const uint8_t *item_statuses, uint8_t count, bool due,
                             bool snoozed, uint8_t *final_count)
{
    if (final_count != NULL) {
        *final_count = 0u;
    }
    if (count == 0u || item_statuses == NULL) {
        return MED_AGG_NONE;
    }
    uint8_t final = 0;
    uint8_t taken = 0;
    uint8_t skipped = 0;
    uint8_t missed = 0;
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t s = item_statuses[i];
        if (s == MED_STATUS_NONE) {
            continue;
        }
        final++;
        if (s == (uint8_t)MED_STATUS_TAKEN) {
            taken++;
        } else if (s == (uint8_t)MED_STATUS_SKIPPED) {
            skipped++;
        } else if (s == (uint8_t)MED_STATUS_MISSED) {
            missed++;
        }
    }
    if (final_count != NULL) {
        *final_count = final;
    }
    if (final == count) {
        if (taken == count) {
            return MED_AGG_TAKEN;
        }
        if (skipped == count) {
            return MED_AGG_SKIPPED;
        }
        if (missed == count) {
            return MED_AGG_MISSED;
        }
        if (missed > 0u) {
            return MED_AGG_MISSED_MIXED;
        }
        return MED_AGG_PARTIAL;
    }
    if (final > 0u) {
        return MED_AGG_PARTIAL;
    }
    if (!due) {
        return MED_AGG_UPCOMING;
    }
    return snoozed ? MED_AGG_SNOOZED : MED_AGG_PENDING;
}

// ---------- 提醒状态机 ----------

void med_rem_reset(med_rem_state_t *st)
{
    if (st != NULL) {
        memset(st, 0, sizeof(*st));
    }
}

bool med_rem_can_snooze(const med_rem_state_t *st, int64_t now_ms, int64_t due_ms)
{
    if (st == NULL || st->finished || st->prompt_count >= MED_PROMPT_MAX) {
        return false;
    }
    if (now_ms < due_ms) {
        return false;
    }
    return now_ms + MED_SNOOZE_MS <= due_ms + MED_MISS_AFTER_MS;
}

bool med_rem_snooze(med_rem_state_t *st, int64_t now_ms, int64_t due_ms)
{
    if (!med_rem_can_snooze(st, now_ms, due_ms)) {
        return false;
    }
    st->snoozed = 1u;
    st->snooze_until_ms = now_ms + MED_SNOOZE_MS;
    return true;
}

med_rem_action_t med_rem_step(med_rem_state_t *st, int64_t now_ms, int64_t due_ms,
                              bool has_unfinal)
{
    if (st == NULL) {
        return MED_REM_ACTION_NONE;
    }
    if (st->finished || !has_unfinal) {
        st->finished = 1u;
        st->snoozed = 0u;
        st->snooze_until_ms = 0;
        st->next_prompt_at_ms = 0;
        return MED_REM_ACTION_NONE;
    }
    if (now_ms >= due_ms + MED_MISS_AFTER_MS) {
        st->finished = 1u;
        st->snoozed = 0u;
        st->snooze_until_ms = 0;
        st->next_prompt_at_ms = 0;
        return MED_REM_ACTION_MISS;
    }
    bool fire = false;
    if (st->snoozed) {
        if (now_ms >= st->snooze_until_ms) {
            st->snoozed = 0u;
            st->snooze_until_ms = 0;
            fire = true;
        }
    } else if (now_ms >= due_ms && st->prompt_count < MED_PROMPT_MAX) {
        if (st->prompt_count == 0u && st->next_prompt_at_ms == 0) {
            st->next_prompt_at_ms = due_ms; // 到点首次提示
        }
        if (st->next_prompt_at_ms != 0 && now_ms >= st->next_prompt_at_ms) {
            fire = true;
        }
    }
    if (!fire || st->prompt_count >= MED_PROMPT_MAX) {
        return MED_REM_ACTION_NONE;
    }
    st->prompt_count++;
    st->last_prompt_at_ms = now_ms;
    if (st->prompt_count < MED_PROMPT_MAX) {
        const int64_t cadence = due_ms + MED_REPROMPT_MS * (int64_t)st->prompt_count;
        const int64_t floor_next = now_ms + MED_REPROMPT_MS;
        // 正常准点触发时 cadence > now（等于 due+10min×count）；延迟恢复/稍后触发时
        // 不让下次提示早于 now+10min，避免补播多次提示音（§2.3）。
        st->next_prompt_at_ms = cadence > floor_next ? cadence : floor_next;
    } else {
        st->next_prompt_at_ms = 0;
    }
    return MED_REM_ACTION_PROMPT;
}

int64_t med_missed_timestamp_ms(int64_t due_ms)
{
    return due_ms + MED_MISS_AFTER_MS;
}
