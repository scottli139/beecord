// 用药提醒 MED_* 命令 JSON 编解码实现（med_proto.c，W1 T1.4，BUZZLINK.md §8.8）。
#include "med_proto.h"

#include <string.h>

#include "buzz_proto.h"
#include "med_json.h"

#define KEY_MAX 32u

// 事件 PUT 元素解析结果（区分 4000 结构错与 4603 字段值错）
enum {
    EPUT_OK = 0,
    EPUT_SYNTAX = -1,
    EPUT_MISSING = -2,
    EPUT_INVALID = -3,
    EPUT_ORIGIN = -4,
};

static const char *status_name(uint8_t status)
{
    switch (status) {
    case MED_STATUS_TAKEN:
        return "taken";
    case MED_STATUS_SKIPPED:
        return "skipped";
    case MED_STATUS_MISSED:
        return "missed";
    default:
        return "taken";
    }
}

static const char *origin_name(uint8_t origin)
{
    return origin == (uint8_t)MED_ORIGIN_STUDIO ? "studio" : "device";
}

// ---------- 写出基础 ----------

static int write_err_resp(uint8_t *resp, size_t cap, int code, const char *msg)
{
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    med_jw_raw(&w, "{\"status\":\"error\",\"code\":");
    med_jw_u32(&w, (uint32_t)code);
    med_jw_raw(&w, ",\"message\":");
    med_jw_cstr(&w, msg);
    med_jw_putc(&w, '}');
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

static void write_item_json(med_jw_t *w, const med_item_t *item)
{
    med_jw_raw(w, "{\"itemId\":");
    med_jw_id(w, item->id);
    med_jw_raw(w, ",\"name\":");
    med_jw_str(w, item->name, item->name_len);
    med_jw_raw(w, ",\"dose\":");
    med_jw_str(w, item->dose, item->dose_len);
    med_jw_putc(w, '}');
}

static void write_slot_json(med_jw_t *w, const med_slot_t *slot)
{
    med_jw_raw(w, "{\"slotId\":");
    med_jw_id(w, slot->id);
    med_jw_raw(w, ",\"label\":");
    med_jw_str(w, slot->label, slot->label_len);
    char t[6];
    med_hhmm_format(slot->local_min, t);
    med_jw_raw(w, ",\"localTime\":\"");
    med_jw_raw(w, t);
    med_jw_putc(w, '"');
    med_jw_raw(w, ",\"daysMask\":");
    med_jw_u32(w, slot->days_mask);
    med_jw_raw(w, ",\"enabled\":");
    med_jw_bool(w, slot->enabled != 0u);
    med_jw_raw(w, ",\"items\":[");
    for (uint8_t i = 0; i < slot->item_count; i++) {
        if (i > 0u) {
            med_jw_putc(w, ',');
        }
        write_item_json(w, &slot->items[i]);
    }
    med_jw_raw(w, "]}");
}

static void write_slots_json(med_jw_t *w, const med_plan_t *plan)
{
    med_jw_putc(w, '[');
    if (plan != NULL && plan->plan_version != 0u) {
        for (uint8_t i = 0; i < plan->slot_count; i++) {
            if (i > 0u) {
                med_jw_putc(w, ',');
            }
            write_slot_json(w, &plan->slots[i]);
        }
    }
    med_jw_putc(w, ']');
}

static void write_event_json(med_jw_t *w, const med_event_t *e)
{
    med_jw_raw(w, "{\"eventId\":");
    med_jw_id(w, e->event_id);
    med_jw_raw(w, ",\"slotId\":");
    med_jw_id(w, e->slot_id);
    med_jw_raw(w, ",\"itemId\":");
    med_jw_id(w, e->item_id);
    med_jw_raw(w, ",\"localDate\":");
    med_jw_cstr(w, e->local_date);
    med_jw_raw(w, ",\"status\":\"");
    med_jw_raw(w, status_name(e->status));
    med_jw_putc(w, '"');
    med_jw_raw(w, ",\"auto\":");
    med_jw_bool(w, e->auto_flag != 0u);
    med_jw_raw(w, ",\"revision\":");
    med_jw_u32(w, e->revision);
    med_jw_raw(w, ",\"updatedAtEpochMs\":");
    med_jw_i64(w, e->updated_at_ms);
    med_jw_raw(w, ",\"updatedUtcOffsetMin\":");
    med_jw_i64(w, (int64_t)e->updated_offset_min);
    med_jw_raw(w, ",\"origin\":\"");
    med_jw_raw(w, origin_name(e->origin));
    med_jw_putc(w, '"');
    med_jw_raw(w, ",\"seq\":");
    med_jw_u32(w, e->seq);
    med_jw_putc(w, '}');
}

// ---------- 计划 JSON 解析 ----------

static int parse_item_json(med_json_t *j, med_item_t *item)
{
    memset(item, 0, sizeof(*item));
    med_json_iter_t it;
    if (med_json_obj_begin(j, &it) != MED_JSON_OK) {
        return -1;
    }
    bool seen_id = false;
    bool seen_name = false;
    bool seen_dose = false;
    char key[KEY_MAX];
    int rc;
    while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
        if (strcmp(key, "itemId") == 0) {
            if (seen_id) {
                return -1;
            }
            char hex[MED_ID_HEX_LEN + 1];
            if (med_json_string(j, hex, sizeof(hex), NULL) != MED_JSON_OK ||
                !med_id_parse(hex, item->id)) {
                return -1;
            }
            seen_id = true;
        } else if (strcmp(key, "name") == 0) {
            if (seen_name) {
                return -1;
            }
            size_t dl = 0;
            if (med_json_string(j, item->name, sizeof(item->name), &dl) != MED_JSON_OK ||
                dl == 0u || dl > MED_NAME_MAX) {
                return -1;
            }
            item->name_len = (uint8_t)dl;
            seen_name = true;
        } else if (strcmp(key, "dose") == 0) {
            if (seen_dose) {
                return -1;
            }
            size_t dl = 0;
            if (med_json_string(j, item->dose, sizeof(item->dose), &dl) != MED_JSON_OK ||
                dl > MED_DOSE_MAX) {
                return -1;
            }
            item->dose_len = (uint8_t)dl;
            seen_dose = true;
        } else if (med_json_skip_value(j, 0) != MED_JSON_OK) {
            return -1;
        }
    }
    if (rc < 0 || !seen_id || !seen_name) {
        return -1;
    }
    return 0; // dose 可省略（等同空串）
}

static int parse_slot_json(med_json_t *j, med_slot_t *slot)
{
    memset(slot, 0, sizeof(*slot));
    med_json_iter_t it;
    if (med_json_obj_begin(j, &it) != MED_JSON_OK) {
        return -1;
    }
    bool seen_id = false;
    bool seen_label = false;
    bool seen_time = false;
    bool seen_days = false;
    bool seen_enabled = false;
    bool seen_items = false;
    char key[KEY_MAX];
    int rc;
    while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
        if (strcmp(key, "slotId") == 0) {
            if (seen_id) {
                return -1;
            }
            char hex[MED_ID_HEX_LEN + 1];
            if (med_json_string(j, hex, sizeof(hex), NULL) != MED_JSON_OK ||
                !med_id_parse(hex, slot->id)) {
                return -1;
            }
            seen_id = true;
        } else if (strcmp(key, "label") == 0) {
            if (seen_label) {
                return -1;
            }
            size_t dl = 0;
            if (med_json_string(j, slot->label, sizeof(slot->label), &dl) != MED_JSON_OK ||
                dl == 0u || dl > MED_LABEL_MAX) {
                return -1;
            }
            slot->label_len = (uint8_t)dl;
            seen_label = true;
        } else if (strcmp(key, "localTime") == 0) {
            if (seen_time) {
                return -1;
            }
            char t[6];
            if (med_json_string(j, t, sizeof(t), NULL) != MED_JSON_OK ||
                !med_hhmm_parse(t, &slot->local_min)) {
                return -1;
            }
            seen_time = true;
        } else if (strcmp(key, "daysMask") == 0) {
            if (seen_days) {
                return -1;
            }
            uint32_t v = 0;
            if (med_json_u32(j, &v) != MED_JSON_OK || v > 0xFFu) {
                return -1;
            }
            slot->days_mask = (uint8_t)v;
            seen_days = true;
        } else if (strcmp(key, "enabled") == 0) {
            if (seen_enabled) {
                return -1;
            }
            bool b = false;
            if (med_json_bool(j, &b) != MED_JSON_OK) {
                return -1;
            }
            slot->enabled = b ? 1u : 0u;
            seen_enabled = true;
        } else if (strcmp(key, "items") == 0) {
            if (seen_items) {
                return -1;
            }
            seen_items = true;
            med_json_iter_t ai;
            if (med_json_arr_begin(j, &ai) != MED_JSON_OK) {
                return -1;
            }
            uint8_t ic = 0;
            int arc;
            while ((arc = med_json_arr_next(&ai)) > 0) {
                if (ic >= MED_ITEMS_PER_SLOT_MAX ||
                    parse_item_json(j, &slot->items[ic]) != 0) {
                    return -1;
                }
                ic++;
            }
            if (arc < 0) {
                return -1;
            }
            slot->item_count = ic;
        } else if (med_json_skip_value(j, 0) != MED_JSON_OK) {
            return -1;
        }
    }
    if (rc < 0) {
        return -1;
    }
    return (seen_id && seen_label && seen_time && seen_days && seen_enabled && seen_items) ? 0 : -1;
}

int med_proto_parse_plan_json(const uint8_t *json, uint32_t length, med_plan_t *out)
{
    if (json == NULL || out == NULL) {
        return -1;
    }
    med_json_t j;
    med_json_init(&j, json, length);
    memset(out, 0, sizeof(*out));
    med_json_iter_t it;
    if (med_json_obj_begin(&j, &it) != MED_JSON_OK) {
        return -1;
    }
    bool seen_version = false;
    bool seen_slots = false;
    char key[KEY_MAX];
    int rc;
    while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
        if (strcmp(key, "planVersion") == 0) {
            if (seen_version) {
                return -1;
            }
            uint32_t v = 0;
            if (med_json_u32(&j, &v) != MED_JSON_OK || v == 0u) {
                return -1;
            }
            out->plan_version = v;
            seen_version = true;
        } else if (strcmp(key, "slots") == 0) {
            if (seen_slots) {
                return -1;
            }
            seen_slots = true;
            med_json_iter_t ai;
            if (med_json_arr_begin(&j, &ai) != MED_JSON_OK) {
                return -1;
            }
            uint8_t sc = 0;
            int arc;
            while ((arc = med_json_arr_next(&ai)) > 0) {
                if (sc >= MED_SLOTS_MAX || parse_slot_json(&j, &out->slots[sc]) != 0) {
                    return -1;
                }
                sc++;
            }
            if (arc < 0) {
                return -1;
            }
            out->slot_count = sc;
        } else if (med_json_skip_value(&j, 0) != MED_JSON_OK) {
            return -1;
        }
    }
    if (rc < 0 || med_json_finish(&j) != MED_JSON_OK) {
        return -1;
    }
    if (!seen_version || !seen_slots || !med_plan_valid(out)) {
        return -1;
    }
    return 0;
}

// ---------- 事件 JSON 解析（PUT） ----------

static int parse_event_json(med_json_t *j, med_event_t *e)
{
    memset(e, 0, sizeof(*e));
    med_json_iter_t it;
    if (med_json_obj_begin(j, &it) != MED_JSON_OK) {
        return EPUT_SYNTAX;
    }
    bool seen_ev = false, seen_slot = false, seen_item = false, seen_date = false;
    bool seen_status = false, seen_auto = false, seen_rev = false, seen_ts = false;
    bool seen_off = false, seen_origin = false;
    char key[KEY_MAX];
    int rc;
    while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
        if (strcmp(key, "eventId") == 0) {
            if (seen_ev) {
                return EPUT_SYNTAX;
            }
            char hex[MED_ID_HEX_LEN + 1];
            if (med_json_string(j, hex, sizeof(hex), NULL) != MED_JSON_OK ||
                !med_id_parse(hex, e->event_id)) {
                return EPUT_INVALID;
            }
            seen_ev = true;
        } else if (strcmp(key, "slotId") == 0) {
            if (seen_slot) {
                return EPUT_SYNTAX;
            }
            char hex[MED_ID_HEX_LEN + 1];
            if (med_json_string(j, hex, sizeof(hex), NULL) != MED_JSON_OK ||
                !med_id_parse(hex, e->slot_id)) {
                return EPUT_INVALID;
            }
            seen_slot = true;
        } else if (strcmp(key, "itemId") == 0) {
            if (seen_item) {
                return EPUT_SYNTAX;
            }
            char hex[MED_ID_HEX_LEN + 1];
            if (med_json_string(j, hex, sizeof(hex), NULL) != MED_JSON_OK ||
                !med_id_parse(hex, e->item_id)) {
                return EPUT_INVALID;
            }
            seen_item = true;
        } else if (strcmp(key, "localDate") == 0) {
            if (seen_date) {
                return EPUT_SYNTAX;
            }
            char d[MED_DATE_LEN + 1];
            if (med_json_string(j, d, sizeof(d), NULL) != MED_JSON_OK || !med_date_valid(d)) {
                return EPUT_INVALID;
            }
            memcpy(e->local_date, d, sizeof(d));
            seen_date = true;
        } else if (strcmp(key, "status") == 0) {
            if (seen_status) {
                return EPUT_SYNTAX;
            }
            char s[10];
            if (med_json_string(j, s, sizeof(s), NULL) != MED_JSON_OK) {
                return EPUT_INVALID;
            }
            if (strcmp(s, "taken") == 0) {
                e->status = MED_STATUS_TAKEN;
            } else if (strcmp(s, "skipped") == 0) {
                e->status = MED_STATUS_SKIPPED;
            } else if (strcmp(s, "missed") == 0) {
                e->status = MED_STATUS_MISSED;
            } else {
                return EPUT_INVALID;
            }
            seen_status = true;
        } else if (strcmp(key, "auto") == 0) {
            if (seen_auto) {
                return EPUT_SYNTAX;
            }
            bool b = false;
            if (med_json_bool(j, &b) != MED_JSON_OK) {
                return EPUT_SYNTAX;
            }
            seen_auto = true; // origin=studio 强制 auto=false（§8.8.2）
        } else if (strcmp(key, "revision") == 0) {
            if (seen_rev) {
                return EPUT_SYNTAX;
            }
            uint32_t v = 0;
            const int prc = med_json_u32(j, &v);
            if (prc != MED_JSON_OK) {
                return prc == MED_JSON_ERR_RANGE ? EPUT_INVALID : EPUT_SYNTAX;
            }
            if (v == 0u) {
                return EPUT_INVALID;
            }
            e->revision = v;
            seen_rev = true;
        } else if (strcmp(key, "updatedAtEpochMs") == 0) {
            if (seen_ts) {
                return EPUT_SYNTAX;
            }
            int64_t v = 0;
            const int prc = med_json_i64(j, &v);
            if (prc != MED_JSON_OK) {
                return prc == MED_JSON_ERR_RANGE ? EPUT_INVALID : EPUT_SYNTAX;
            }
            if (v < MED_EPOCH_MIN_MS || v > MED_EPOCH_MAX_MS) {
                return EPUT_INVALID;
            }
            e->updated_at_ms = v;
            seen_ts = true;
        } else if (strcmp(key, "updatedUtcOffsetMin") == 0) {
            if (seen_off) {
                return EPUT_SYNTAX;
            }
            int64_t v = 0;
            const int prc = med_json_i64(j, &v);
            if (prc != MED_JSON_OK) {
                return prc == MED_JSON_ERR_RANGE ? EPUT_INVALID : EPUT_SYNTAX;
            }
            if (v < MED_OFFSET_MIN || v > MED_OFFSET_MAX) {
                return EPUT_INVALID;
            }
            e->updated_offset_min = (int16_t)v;
            seen_off = true;
        } else if (strcmp(key, "origin") == 0) {
            if (seen_origin) {
                return EPUT_SYNTAX;
            }
            char o[10];
            if (med_json_string(j, o, sizeof(o), NULL) != MED_JSON_OK) {
                return EPUT_INVALID;
            }
            if (strcmp(o, "studio") != 0) {
                return EPUT_ORIGIN;
            }
            e->origin = MED_ORIGIN_STUDIO;
            seen_origin = true;
        } else if (strcmp(key, "seq") == 0) {
            // 请求字段同响应但无需 seq；容忍携带并忽略
            if (med_json_skip_value(j, 0) != MED_JSON_OK) {
                return EPUT_SYNTAX;
            }
        } else if (med_json_skip_value(j, 0) != MED_JSON_OK) {
            return EPUT_SYNTAX;
        }
    }
    if (rc < 0) {
        return EPUT_SYNTAX;
    }
    if (!seen_ev || !seen_slot || !seen_item || !seen_date || !seen_status || !seen_auto ||
        !seen_rev || !seen_ts || !seen_off || !seen_origin) {
        return EPUT_MISSING;
    }
    e->auto_flag = 0u; // Studio 写入强制 auto=false
    e->origin = MED_ORIGIN_STUDIO;
    e->seq = 0u;
    return EPUT_OK;
}

// 返回 0 成功；否则返回 in-payload 错误码（4000/4603）并填 *msg_out。
static int parse_put_request(const uint8_t *payload, uint32_t length, med_event_t *evs,
                             uint8_t *count_out, const char **msg_out)
{
    med_json_t j;
    med_json_init(&j, payload, length);
    med_json_iter_t it;
    if (med_json_obj_begin(&j, &it) != MED_JSON_OK) {
        *msg_out = "bad_request";
        return MED_ERR_CODE_BAD_REQUEST;
    }
    bool seen_events = false;
    uint8_t n = 0;
    char key[KEY_MAX];
    int rc;
    while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
        if (strcmp(key, "events") == 0) {
            if (seen_events) {
                *msg_out = "bad_request";
                return MED_ERR_CODE_BAD_REQUEST;
            }
            seen_events = true;
            med_json_iter_t ai;
            if (med_json_arr_begin(&j, &ai) != MED_JSON_OK) {
                *msg_out = "bad_request";
                return MED_ERR_CODE_BAD_REQUEST;
            }
            int arc;
            while ((arc = med_json_arr_next(&ai)) > 0) {
                if (n >= MED_STORE_MERGE_MAX) {
                    *msg_out = "bad_request";
                    return MED_ERR_CODE_BAD_REQUEST;
                }
                const int erc = parse_event_json(&j, &evs[n]);
                if (erc == EPUT_INVALID) {
                    *msg_out = "invalid_event";
                    return MED_ERR_CODE_EVENT_INVALID;
                }
                if (erc == EPUT_ORIGIN) {
                    *msg_out = "origin_invalid";
                    return MED_ERR_CODE_EVENT_INVALID;
                }
                if (erc != EPUT_OK) {
                    *msg_out = "bad_request";
                    return MED_ERR_CODE_BAD_REQUEST;
                }
                n++;
            }
            if (arc < 0) {
                *msg_out = "bad_request";
                return MED_ERR_CODE_BAD_REQUEST;
            }
        } else if (med_json_skip_value(&j, 0) != MED_JSON_OK) {
            *msg_out = "bad_request";
            return MED_ERR_CODE_BAD_REQUEST;
        }
    }
    if (rc < 0 || med_json_finish(&j) != MED_JSON_OK || !seen_events || n == 0u) {
        *msg_out = "bad_request";
        return MED_ERR_CODE_BAD_REQUEST;
    }
    for (uint8_t i = 0; i < n; i++) {
        for (uint8_t k = (uint8_t)(i + 1u); k < n; k++) {
            if (med_event_same_key(&evs[i], &evs[k])) {
                *msg_out = "duplicate_key";
                return MED_ERR_CODE_EVENT_INVALID;
            }
        }
    }
    *count_out = n;
    return 0;
}

// ---------- 响应构建 ----------

static int build_state_resp(med_store_t *st, const med_proto_env_t *env, uint8_t *resp, size_t cap)
{
    const bool time_ok = env->time_valid && !env->time_suspect && env->local_date[0] != '\0';
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    med_jw_raw(&w, "{\"status\":\"ok\",\"storeEpoch\":");
    med_jw_u32(&w, med_store_store_epoch(st));
    med_jw_raw(&w, ",\"planVersion\":");
    med_jw_u32(&w, med_store_plan_version(st));
    med_jw_raw(&w, ",\"planDigest\":");
    med_jw_hex8(&w, med_store_plan_digest(st));
    med_jw_raw(&w, ",\"timeValid\":");
    med_jw_bool(&w, env->time_valid);
    med_jw_raw(&w, ",\"timeSuspect\":");
    med_jw_bool(&w, env->time_suspect);
    med_jw_raw(&w, ",\"localDate\":");
    med_jw_cstr(&w, time_ok ? env->local_date : "");
    med_jw_raw(&w, ",\"localTime\":");
    med_jw_cstr(&w, time_ok ? env->local_time : "");
    med_jw_raw(&w, ",\"slotCount\":");
    med_jw_u32(&w, st->plan.plan_version != 0u ? st->plan.slot_count : 0u);
    med_jw_raw(&w, ",\"bufferedCount\":");
    med_jw_u32(&w, med_store_event_count(st));
    med_jw_raw(&w, ",\"todayCount\":");
    med_jw_u32(&w, time_ok ? med_store_today_count(st, env->local_date) : 0u);
    med_jw_raw(&w, ",\"unsavedCount\":");
    med_jw_u32(&w, env->unsaved_count);
    med_jw_raw(&w, ",\"maxSeq\":");
    med_jw_u32(&w, med_store_max_seq(st));
    med_jw_raw(&w, ",\"ackedSeq\":");
    med_jw_u32(&w, med_store_acked_seq(st));
    med_jw_raw(&w, ",\"oldestSeq\":");
    med_jw_u32(&w, med_store_oldest_seq(st));
    med_jw_raw(&w, ",\"dropped\":");
    med_jw_u32(&w, med_store_dropped(st));
    med_jw_putc(&w, '}');
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

static void write_plan_get(med_jw_t *w, const med_store_t *st)
{
    med_jw_raw(w, "{\"status\":\"ok\",\"planVersion\":");
    med_jw_u32(w, med_store_plan_version(st));
    med_jw_raw(w, ",\"planDigest\":");
    med_jw_hex8(w, med_store_plan_digest(st));
    med_jw_raw(w, ",\"slots\":");
    write_slots_json(w, st->plan.plan_version != 0u ? &st->plan : NULL);
    med_jw_putc(w, '}');
}

static int build_plan_get_resp(med_store_t *st, uint8_t *resp, size_t cap)
{
    med_jw_t cw;
    med_jw_init(&cw, NULL, 0);
    write_plan_get(&cw, st);
    if (med_jw_bytes(&cw) > cap) {
        return -1;
    }
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    write_plan_get(&w, st);
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

static void write_events_prefix(med_jw_t *w, med_store_t *st, uint32_t next_since)
{
    med_jw_raw(w, "{\"status\":\"ok\",\"storeEpoch\":");
    med_jw_u32(w, med_store_store_epoch(st));
    med_jw_raw(w, ",\"maxSeq\":");
    med_jw_u32(w, med_store_max_seq(st));
    med_jw_raw(w, ",\"oldestSeq\":");
    med_jw_u32(w, med_store_oldest_seq(st));
    med_jw_raw(w, ",\"nextSinceSeq\":");
    med_jw_u32(w, next_since);
    med_jw_raw(w, ",\"dropped\":");
    med_jw_u32(w, med_store_dropped(st));
    med_jw_raw(w, ",\"events\":[");
}

static int build_events_resp(med_store_t *st, uint32_t since, uint32_t limit, uint8_t *resp,
                             size_t cap)
{
    const med_event_t *evs[MED_EVENTS_PAGE_MAX];
    const uint32_t n = med_store_events_since(st, since, limit, evs);
    uint32_t lens[MED_EVENTS_PAGE_MAX];
    for (uint32_t i = 0; i < n; i++) {
        med_jw_t cw;
        med_jw_init(&cw, NULL, 0);
        write_event_json(&cw, evs[i]);
        lens[i] = (uint32_t)med_jw_bytes(&cw);
    }
    // 动态截断（宁少不多）：先选最大可放入 cap 的 k 条，再按 nextSinceSeq 生成
    uint32_t k = n;
    for (;;) {
        const uint32_t next_since = k > 0u ? evs[k - 1u]->seq : since;
        med_jw_t cw;
        med_jw_init(&cw, NULL, 0);
        write_events_prefix(&cw, st, next_since);
        uint32_t total = (uint32_t)med_jw_bytes(&cw) + 2u; // 收尾 "]}"
        for (uint32_t i = 0; i < k; i++) {
            total += lens[i] + (i > 0u ? 1u : 0u);
        }
        if (total <= cap) {
            med_jw_t w;
            med_jw_init(&w, (char *)resp, cap);
            write_events_prefix(&w, st, next_since);
            for (uint32_t i = 0; i < k; i++) {
                if (i > 0u) {
                    med_jw_putc(&w, ',');
                }
                write_event_json(&w, evs[i]);
            }
            med_jw_raw(&w, "]}");
            return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
        }
        if (k == 0u) {
            return -1; // cap 连空页都放不下
        }
        k--;
    }
}

// ---------- 各命令处理 ----------

static int handle_plan_set(med_store_t *st, const med_proto_env_t *env, const uint8_t *payload,
                           uint32_t length, uint8_t *resp, size_t cap)
{
    if (env->write_busy) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BUSY, "busy");
    }
    if (length > MED_PLAN_JSON_MAX) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "plan_too_large");
    }
    if (med_proto_parse_plan_json(payload, length, &st->plan_stage) != 0) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "invalid_plan");
    }
    uint32_t digest = 0;
    const int rc = med_store_apply_plan(st, &st->plan_stage, &digest);
    if (rc == MED_STORE_ERR_CONFLICT) {
        return write_err_resp(resp, cap, MED_ERR_CODE_PLAN_CONFLICT, "plan_version_conflict");
    }
    if (rc == MED_STORE_ERR_STORAGE) {
        return write_err_resp(resp, cap, MED_ERR_CODE_STORAGE, "storage_error");
    }
    if (rc != MED_STORE_OK) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "invalid_plan");
    }
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    med_jw_raw(&w, "{\"status\":\"ok\",\"planVersion\":");
    med_jw_u32(&w, med_store_plan_version(st));
    med_jw_raw(&w, ",\"planDigest\":");
    med_jw_hex8(&w, med_store_plan_digest(st));
    med_jw_putc(&w, '}');
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

static int handle_events_req(med_store_t *st, const uint8_t *payload, uint32_t length,
                             uint8_t *resp, size_t cap)
{
    uint32_t since = 0;
    uint32_t limit = MED_EVENTS_PAGE_MAX;
    bool seen_since = false;
    bool seen_limit = false;
    med_json_t j;
    med_json_init(&j, payload, length);
    med_json_iter_t it;
    if (med_json_obj_begin(&j, &it) == MED_JSON_OK) {
        char key[KEY_MAX];
        int rc;
        bool ok = true;
        while (ok && (rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
            if (strcmp(key, "sinceSeq") == 0) {
                if (seen_since || med_json_u32(&j, &since) != MED_JSON_OK) {
                    ok = false;
                }
                seen_since = true;
            } else if (strcmp(key, "limit") == 0) {
                uint32_t v = 0;
                if (seen_limit || med_json_u32(&j, &v) != MED_JSON_OK || v < 1u ||
                    v > MED_EVENTS_PAGE_MAX) {
                    ok = false;
                } else {
                    limit = v;
                }
                seen_limit = true;
            } else if (med_json_skip_value(&j, 0) != MED_JSON_OK) {
                ok = false;
            }
        }
        if (ok && rc >= 0 && med_json_finish(&j) == MED_JSON_OK) {
            return build_events_resp(st, since, limit, resp, cap);
        }
    }
    return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "bad_request");
}

static int handle_events_ack(med_store_t *st, const med_proto_env_t *env, const uint8_t *payload,
                             uint32_t length, uint8_t *resp, size_t cap)
{
    if (env->write_busy) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BUSY, "busy");
    }
    uint32_t through = 0;
    bool seen = false;
    med_json_t j;
    med_json_init(&j, payload, length);
    med_json_iter_t it;
    bool ok = false;
    if (med_json_obj_begin(&j, &it) == MED_JSON_OK) {
        char key[KEY_MAX];
        int rc;
        ok = true;
        while (ok && (rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
            if (strcmp(key, "throughSeq") == 0) {
                if (seen || med_json_u32(&j, &through) != MED_JSON_OK) {
                    ok = false;
                }
                seen = true;
            } else if (med_json_skip_value(&j, 0) != MED_JSON_OK) {
                ok = false;
            }
        }
        ok = ok && rc >= 0 && seen && med_json_finish(&j) == MED_JSON_OK;
    }
    if (!ok) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "bad_request");
    }
    uint32_t acked = 0;
    const int rc = med_store_ack(st, through, &acked);
    if (rc == MED_STORE_ERR_STORAGE) {
        return write_err_resp(resp, cap, MED_ERR_CODE_STORAGE, "storage_error");
    }
    if (rc != MED_STORE_OK) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BAD_REQUEST, "bad_request");
    }
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    med_jw_raw(&w, "{\"status\":\"ok\",\"ackedSeq\":");
    med_jw_u32(&w, acked);
    med_jw_putc(&w, '}');
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

static int handle_event_put(med_store_t *st, const med_proto_env_t *env, const uint8_t *payload,
                            uint32_t length, uint8_t *resp, size_t cap)
{
    if (env->write_busy) {
        return write_err_resp(resp, cap, MED_ERR_CODE_BUSY, "busy");
    }
    uint8_t count = 0;
    const char *msg = "bad_request";
    const int prc = parse_put_request(payload, length, st->put_events, &count, &msg);
    if (prc != 0) {
        return write_err_resp(resp, cap, prc, msg);
    }
    if (!env->time_valid || env->time_suspect || env->local_date[0] == '\0') {
        return write_err_resp(resp, cap, MED_ERR_CODE_EVENT_INVALID, "time_untrusted");
    }
    for (uint8_t i = 0; i < count; i++) {
        if (med_date_compare(st->put_events[i].local_date, env->local_date) > 0) {
            return write_err_resp(resp, cap, MED_ERR_CODE_EVENT_INVALID, "future_date");
        }
    }
    const int src = med_store_merge_events(st, st->put_events, count, env->local_date,
                                           st->put_winners);
    if (src == MED_STORE_ERR_STORAGE) {
        return write_err_resp(resp, cap, MED_ERR_CODE_STORAGE, "storage_error");
    }
    if (src == MED_STORE_ERR_FULL) {
        return write_err_resp(resp, cap, MED_ERR_CODE_STORAGE, "day_full");
    }
    if (src != MED_STORE_OK) {
        return write_err_resp(resp, cap, MED_ERR_CODE_EVENT_INVALID, "invalid_event");
    }
    med_jw_t w;
    med_jw_init(&w, (char *)resp, cap);
    med_jw_raw(&w, "{\"status\":\"ok\",\"events\":[");
    for (uint8_t i = 0; i < count; i++) {
        if (i > 0u) {
            med_jw_putc(&w, ',');
        }
        write_event_json(&w, &st->put_winners[i]);
    }
    med_jw_raw(&w, "],\"maxSeq\":");
    med_jw_u32(&w, med_store_max_seq(st));
    med_jw_raw(&w, ",\"storeEpoch\":");
    med_jw_u32(&w, med_store_store_epoch(st));
    med_jw_putc(&w, '}');
    return med_jw_ok(&w) ? (int)med_jw_bytes(&w) : -1;
}

int med_proto_dispatch(med_store_t *st, const med_proto_env_t *env, uint8_t req_type,
                       const uint8_t *payload, uint32_t length, uint8_t *resp, size_t resp_cap)
{
    if (st == NULL || env == NULL || resp == NULL || resp_cap < 64u ||
        (payload == NULL && length > 0u)) {
        return -1;
    }
    switch (req_type) {
    case BUZZ_TYPE_MED_STATE_REQ:
        return build_state_resp(st, env, resp, resp_cap);
    case BUZZ_TYPE_MED_PLAN_SET_REQ:
        return handle_plan_set(st, env, payload, length, resp, resp_cap);
    case BUZZ_TYPE_MED_EVENTS_REQ:
        return handle_events_req(st, payload, length, resp, resp_cap);
    case BUZZ_TYPE_MED_EVENTS_ACK_REQ:
        return handle_events_ack(st, env, payload, length, resp, resp_cap);
    case BUZZ_TYPE_MED_EVENT_PUT_REQ:
        return handle_event_put(st, env, payload, length, resp, resp_cap);
    case BUZZ_TYPE_MED_PLAN_GET_REQ:
        return build_plan_get_resp(st, resp, resp_cap);
    default:
        return write_err_resp(resp, resp_cap, MED_ERR_CODE_BAD_REQUEST, "bad_request");
    }
}
