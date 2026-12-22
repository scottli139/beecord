// Beecord 2.16 吃药打卡页与提醒层实现（desk_med.c；W1 P3 T3.2/T3.3/T3.4）。
// 视觉与交互口径：prototype/desktop-2.16.html（27 个 W1 场景）与 MEDICATION_PLAN §4.4/§6。
#include "desk_med.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "med_service.h"
#include "ota_overlay.h"
#include "screen_pwr.h"
#include "theme.h"
#include "ui_toast.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define MED_UI_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define MED_UI_EXT_RAM
#endif

// ---------- 共享查询 ----------

static bool med_item_final(uint8_t st)
{
    return st == MED_STATUS_TAKEN || st == MED_STATUS_SKIPPED || st == MED_STATUS_MISSED;
}

bool desk_med_time_ok(const med_snapshot_t *snap)
{
    return snap != NULL && snap->time_valid != 0u && snap->time_suspect == 0u;
}

bool desk_med_slot_visible(const med_snapshot_slot_t *slot)
{
    return slot != NULL && (slot->active_today != 0u || slot->final_count > 0u);
}

void desk_med_slot_badge(const med_snapshot_slot_t *slot, char *label, size_t label_cap,
                         const char **tone)
{
    const char *t = "";
    const char *text = "";
    char buf[24];
    switch (slot->agg) {
    case MED_AGG_TAKEN:
        text = "已服用";
        t = "ok";
        break;
    case MED_AGG_SKIPPED:
        text = "已跳过";
        break;
    case MED_AGG_MISSED:
        text = "错过";
        t = "danger";
        break;
    case MED_AGG_MISSED_MIXED:
        snprintf(buf, sizeof(buf), "含错过 %u/%u", (unsigned)slot->final_count,
                 (unsigned)slot->item_count);
        text = buf;
        t = "danger";
        break;
    case MED_AGG_PARTIAL:
        snprintf(buf, sizeof(buf), "部分记录 %u/%u", (unsigned)slot->final_count,
                 (unsigned)slot->item_count);
        text = buf;
        t = "warn";
        break;
    case MED_AGG_SNOOZED:
        text = "稍后中";
        t = "blue";
        break;
    case MED_AGG_PENDING:
        text = "待打卡";
        t = "warn";
        break;
    case MED_AGG_UPCOMING:
        text = "未到时";
        break;
    case MED_AGG_NONE:
    default:
        text = "无项目";
        break;
    }
    if (label != NULL && label_cap > 0u) {
        snprintf(label, label_cap, "%s", text);
    }
    if (tone != NULL) {
        *tone = t;
    }
}

static bool parse_hhmm(const char *s, uint16_t *minutes)
{
    if (s == NULL || strlen(s) < 5u || s[2] != ':') {
        return false;
    }
    const int h = (s[0] - '0') * 10 + (s[1] - '0');
    const int m = (s[3] - '0') * 10 + (s[4] - '0');
    if (h < 0 || h > 23 || m < 0 || m > 59) {
        return false;
    }
    *minutes = (uint16_t)(h * 60 + m);
    return true;
}

static const char *weekday_name(uint8_t weekday_mon0)
{
    static const char *const names[7] = {"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
    return weekday_mon0 < 7u ? names[weekday_mon0] : "";
}

bool desk_med_next_occurrence(const med_snapshot_t *snap, char *buf, size_t cap)
{
    if (snap == NULL || buf == NULL || cap == 0u) {
        return false;
    }
    buf[0] = '\0';
    if (!snap->has_plan || snap->slot_count == 0u) {
        return false;
    }
    uint16_t now_min = 0;
    if (!parse_hhmm(snap->local_time, &now_min)) {
        now_min = 0;
    }
    for (uint8_t d = 0; d < 8u; d++) {
        const uint8_t dow = (uint8_t)((snap->weekday + d) % 7u);
        for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            const med_snapshot_slot_t *s = &snap->slots[i];
            if (!s->enabled || ((s->days_mask >> dow) & 1u) == 0u) {
                continue;
            }
            uint16_t m = 0;
            if (!parse_hhmm(s->local_time, &m)) {
                continue;
            }
            if (d == 0u && m <= now_min) {
                continue;
            }
            const char *day = d == 0u ? "今天" : d == 1u ? "明天" : d == 2u ? "后天" : "";
            char dow_buf[8];
            if (day[0] == '\0') {
                snprintf(dow_buf, sizeof(dow_buf), "%s", weekday_name(dow));
                day = dow_buf;
            }
            snprintf(buf, cap, "%s %s %s", day, s->local_time, s->label);
            return true;
        }
    }
    return false;
}

int desk_med_prompt_slot(const med_snapshot_t *snap)
{
    if (snap == NULL || snap->prompt_active == 0u || snap->prompt_slot < 0 ||
        (uint8_t)snap->prompt_slot >= snap->slot_count ||
        (uint8_t)snap->prompt_slot >= MED_SNAPSHOT_SLOTS) {
        return -1;
    }
    return snap->prompt_slot;
}

uint8_t desk_med_handled_slots(const med_snapshot_t *snap, uint8_t *visible_out,
                               uint8_t *missed_out)
{
    uint8_t handled = 0;
    uint8_t visible = 0;
    uint8_t missed = 0;
    if (snap != NULL) {
        for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            const med_snapshot_slot_t *s = &snap->slots[i];
            if (!desk_med_slot_visible(s)) {
                continue;
            }
            visible++;
            if (s->final_count >= s->item_count && s->item_count > 0u) {
                handled++;
            }
            for (uint8_t j = 0; j < s->item_count && j < MED_SNAPSHOT_ITEMS; j++) {
                if (s->items[j].status == MED_STATUS_MISSED) {
                    missed++;
                }
            }
        }
    }
    if (visible_out != NULL) {
        *visible_out = visible;
    }
    if (missed_out != NULL) {
        *missed_out = missed;
    }
    return handled;
}

// ---------- 共享界面构造助手 ----------

static uint32_t fnv1a_bytes(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                          lv_color_t color)
{
    lv_obj_t *lab = lv_label_create(parent);
    ui_theme_apply_text(lab, font, color);
    lv_label_set_text(lab, text != NULL ? text : "");
    return lab;
}

// 纯样式基线：默认不可点不可滚，透传触摸到子按钮或父级可点卡片；可点行由调用方随后显式 set_clickable(true)。
static void style_plain(lv_obj_t *obj)
{
    lv_obj_set_style_bg_opa(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
}

static lv_obj_t *icon_circle_create(lv_obj_t *parent, uint16_t size, lv_color_t bg,
                                    desk_icon_t icon, lv_color_t fg, uint16_t icon_size)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, size, size);
    lv_obj_set_style_radius(c, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_color(c, bg, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_scrollable(c, false);
    lv_obj_set_clickable(c, false);
    lv_obj_t *ic = desk_icon_create(c, icon, icon_size, fg);
    if (ic != NULL) {
        lv_obj_center(ic);
    }
    return c;
}

static lv_obj_t *badge_create(lv_obj_t *parent, const char *text, const char *tone,
                              const lv_font_t *font)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(b, 6, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_hor(b, 7, 0);
    lv_obj_set_style_pad_ver(b, 3, 0);
    lv_obj_set_style_pad_column(b, 0, 0);
    lv_obj_set_scrollable(b, false);
    lv_obj_set_clickable(b, false);
    lv_color_t fg = D_TEXT2;
    lv_color_t bg = D_CARD2;
    if (tone != NULL && strcmp(tone, "ok") == 0) {
        bg = D_SUCCESS_BG;
        fg = UI_COLOR_SUCCESS;
    } else if (tone != NULL && strcmp(tone, "warn") == 0) {
        bg = D_NOTICE_BG;
        fg = D_NOTICE_TEXT;
    } else if (tone != NULL && strcmp(tone, "danger") == 0) {
        bg = D_DANGER_BG;
        fg = D_DANGER_TEXT;
    } else if (tone != NULL && strcmp(tone, "blue") == 0) {
        bg = D_INFO_BG;
        fg = D_INFO_TEXT;
    }
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_t *lab = ui_label(b, text, font, fg);
    lv_obj_center(lab);
    return b;
}

typedef enum {
    MED_BTN_NORMAL = 0,
    MED_BTN_PRIMARY,
    MED_BTN_LINK,
    MED_BTN_TEXT,
} med_btn_style_t;

static lv_obj_t *med_button_create(lv_obj_t *parent, const char *text, med_btn_style_t style,
                                   bool enabled, lv_event_cb_t cb, void *user_data,
                                   uint32_t height)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_height(btn, (int32_t)height);
    lv_obj_set_width(btn, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(btn, style == MED_BTN_LINK ? 9 : 10, 0);
    lv_obj_set_style_pad_hor(btn, style == MED_BTN_LINK ? 12 : 8, 0);
    lv_obj_set_style_pad_ver(btn, 0, 0);
    lv_obj_set_style_pad_column(btn, 0, 0);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, enabled);
    if (style == MED_BTN_PRIMARY) {
        lv_obj_set_style_bg_color(btn, D_ACTION, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
    } else if (style == MED_BTN_TEXT) {
        lv_obj_set_style_bg_opa(btn, 0, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
    } else if (style == MED_BTN_LINK) {
        lv_obj_set_style_bg_color(btn, D_CARD2, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(btn, D_CONTROL_BORDER, 0);
        lv_obj_set_style_border_width(btn, 1, 0);
    } else {
        lv_obj_set_style_bg_color(btn, D_CARD2, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
    }
    lv_obj_t *lab = ui_label(btn, text, (desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT),
                             style == MED_BTN_PRIMARY ? D_ON_ACTION : D_TEXT);
    lv_obj_center(lab);
    if (!enabled) {
        lv_obj_set_style_opa(btn, LV_OPA_40, 0);
    } else if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    }
    return btn;
}

static lv_obj_t *inline_warning_create(lv_obj_t *parent, const char *symbol,
                                       const char *text)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(row, D_NOTICE_BG, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_radius(row, 10, 0);
    lv_obj_set_style_pad_hor(row, 11, 0);
    lv_obj_set_style_pad_ver(row, 9, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    if (symbol != NULL) {
        lv_obj_t *ic = lv_label_create(row);
        ui_theme_apply_text(ic, &lv_font_montserrat_16, D_NOTICE_TEXT);
        lv_label_set_text(ic, symbol);
    }
    lv_obj_t *lab = ui_label(row, text, (desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT), D_NOTICE_TEXT);
    lv_obj_set_width(lab, 0);
    lv_obj_set_flex_grow(lab, 1);
    lv_label_set_long_mode(lab, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(lab, 4, 0);
    return row;
}

static lv_obj_t *med_card_create(lv_obj_t *parent)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_radius(card, DESK_MED_CARD_RADIUS, 0);
    lv_obj_set_style_pad_all(card, DESK_MED_CARD_PAD, 0);
    lv_obj_set_style_pad_row(card, 0, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(card, false);
    return card;
}

static lv_obj_t *card_head_create(lv_obj_t *card, const char *title)
{
    lv_obj_t *head = lv_obj_create(card);
    lv_obj_set_size(head, LV_PCT(100), LV_SIZE_CONTENT);
    style_plain(head);
    lv_obj_set_style_pad_column(head, 12, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *title_lab = ui_label(head, title, (desk_theme_is_modern() ? FONT_PAGE_TITLE : FONT_TITLE), D_TEXT);
    lv_obj_set_width(title_lab, 0);
    lv_obj_set_flex_grow(title_lab, 1);
    lv_label_set_long_mode(title_lab, LV_LABEL_LONG_DOT);
    return head;
}

static void format_updated_time(const med_snapshot_t *snap, uint32_t epoch_s, bool cross_day,
                                const char *date_label, char *out, size_t cap)
{
    if (epoch_s == 0u) {
        out[0] = '\0';
        return;
    }
    int64_t local_min = ((int64_t)epoch_s + (int64_t)snap->utc_offset_min * 60LL) / 60LL;
    local_min %= 1440LL;
    if (local_min < 0) {
        local_min += 1440LL;
    }
    const unsigned hh = (unsigned)(local_min / 60LL);
    const unsigned mm = (unsigned)(local_min % 60LL);
    if (cross_day && date_label[0] != '\0') {
        snprintf(out, cap, "%s %02u:%02u", date_label, hh, mm);
    } else {
        snprintf(out, cap, "今天 %02u:%02u", hh, mm);
    }
}

static void slot_note_text(const med_snapshot_slot_t *slot, char *out, size_t cap)
{
    out[0] = '\0';
    size_t used = 0;
    if ((slot->flags & MED_SNAP_SLOT_DISABLED) != 0u) {
        used += (size_t)snprintf(out + used, cap - used, "计划已停用");
    }
    if ((slot->flags & MED_SNAP_SLOT_CROSS_DAY) != 0u) {
        used += (size_t)snprintf(out + used, cap - used, "%s跨天 · 属于 %s",
                                 used > 0u ? " · " : "", slot->date_label);
    }
}

static const char *item_status_text(uint8_t status)
{
    switch (status) {
    case MED_STATUS_TAKEN:
        return "已服用";
    case MED_STATUS_SKIPPED:
        return "已跳过";
    case MED_STATUS_MISSED:
        return "错过";
    case MED_SNAPSHOT_STATUS_NONE:
    default:
        return "待处理";
    }
}

static const char *item_status_tone(uint8_t status)
{
    switch (status) {
    case MED_STATUS_TAKEN:
        return "ok";
    case MED_STATUS_MISSED:
        return "danger";
    case MED_STATUS_SKIPPED:
        return "";
    case MED_SNAPSHOT_STATUS_NONE:
    default:
        return "warn";
    }
}

static const char *snooze_block_text(const med_snapshot_slot_t *slot)
{
    if ((slot->flags & MED_SNAP_SLOT_SNOOZE_LIMIT) != 0u) {
        return "已达提醒上限（4 次）";
    }
    if ((slot->flags & MED_SNAP_SLOT_SNOOZE_WINDOW) != 0u) {
        return "即将记为错过，无法再稍后";
    }
    return "";
}

// ---------- 页面状态 ----------

typedef struct {
    bool created;
    uint8_t view;
    uint8_t selected_slot;
    uint8_t amend_item;
    uint8_t amend_mode; // 0=amend 1=backfill
    uint8_t amend_use_ids;
    uint8_t amend_slot_id[MED_ID_BYTES];
    uint8_t amend_item_id[MED_ID_BYTES];
    bool force_rebuild;
    uint32_t hash;
    lv_obj_t *content;
    med_snapshot_t snap;
} desk_med_state_t;

static MED_UI_EXT_RAM desk_med_state_t s_med;
static lv_obj_t *s_med_head;
static lv_obj_t *s_med_back_icon;
static lv_obj_t *s_med_back_label;
static lv_obj_t *s_med_meta;
static MED_UI_EXT_RAM med_snapshot_t s_ov_snap;
static uint32_t s_ov_hash;
static bool s_ov_created;
static lv_obj_t *s_ov_root;
static lv_obj_t *s_ov_card;
static bool s_ov_woke_from_off;
static bool s_ov_was_visible;
static int8_t s_ov_prompt_slot = -1;
static uint8_t s_ov_prompt_count;
static uint8_t s_ov_prompt_extra;
static bool s_alert_pending_seen;

// 前向声明
static void rebuild_overlay(void);

// ---------- 动作回调 ----------

static void page_back_clicked(lv_event_t *e)
{
    (void)e;
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void slot_taken_clicked(lv_event_t *e)
{
    const uint8_t slot = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_TAKEN, .slot_index = slot,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_med.snap.recording ? "已记录为已服用（待保存）" : "已记录为已服用",
                      false);
        s_med.view = DESK_MED_VIEW_MAIN;
        s_med.force_rebuild = true;
    }
}

static void slot_skip_clicked(lv_event_t *e)
{
    const uint8_t slot = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_SKIPPED, .slot_index = slot,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_med.snap.recording ? "已记录为跳过（待保存）" : "已记录为跳过", false);
        s_med.view = DESK_MED_VIEW_MAIN;
        s_med.force_rebuild = true;
    }
}

static void slot_snooze_clicked(lv_event_t *e)
{
    const uint8_t slot = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_SNOOZE, .slot_index = slot,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show("已稍后 10 分钟提醒（不增加提醒次数）", false);
        s_med.view = DESK_MED_VIEW_MAIN;
        s_med.force_rebuild = true;
    }
}

static void item_taken_clicked(lv_event_t *e)
{
    const uint32_t packed = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    const uint8_t slot = (uint8_t)(packed >> 8);
    const uint8_t item = (uint8_t)(packed & 0xFFu);
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_TAKEN, .slot_index = slot,
                               .item_index = item };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_med.snap.recording ? "已记录为已服用（待保存）" : "已记录为已服用",
                      false);
        s_med.force_rebuild = true;
    }
}

static void item_skip_clicked(lv_event_t *e)
{
    const uint32_t packed = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    const uint8_t slot = (uint8_t)(packed >> 8);
    const uint8_t item = (uint8_t)(packed & 0xFFu);
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_SKIPPED, .slot_index = slot,
                               .item_index = item };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_med.snap.recording ? "已记录为跳过（待保存）" : "已记录为跳过", false);
        s_med.force_rebuild = true;
    }
}

static void open_slot_clicked(lv_event_t *e)
{
    const uint8_t slot = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (slot >= s_med.snap.slot_count) {
        return;
    }
    const med_snapshot_slot_t *s = &s_med.snap.slots[slot];
    if (!desk_med_slot_visible(s)) {
        return;
    }
    s_med.selected_slot = slot;
    s_med.amend_use_ids = 0;
    if (s->item_count > 1u) {
        s_med.view = DESK_MED_VIEW_ITEMS;
    } else if (s->item_count == 1u && med_item_final(s->items[0].status)) {
        s_med.amend_item = 0;
        s_med.amend_mode = s->items[0].status == MED_STATUS_MISSED ? 1u : 0u;
        s_med.view = DESK_MED_VIEW_AMEND;
    } else {
        s_med.view = DESK_MED_VIEW_MAIN;
    }
    s_med.force_rebuild = true;
}

static void item_amend_clicked(lv_event_t *e)
{
    const uint32_t packed = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    const uint8_t slot = (uint8_t)(packed >> 8);
    const uint8_t item = (uint8_t)(packed & 0xFFu);
    if (slot >= s_med.snap.slot_count || item >= MED_SNAPSHOT_ITEMS) {
        return;
    }
    const med_snapshot_slot_t *s = &s_med.snap.slots[slot];
    s_med.selected_slot = slot;
    s_med.amend_item = item;
    s_med.amend_use_ids = 0;
    s_med.amend_mode = s->items[item].status == MED_STATUS_MISSED ? 1u : 0u;
    s_med.view = DESK_MED_VIEW_AMEND;
    s_med.force_rebuild = true;
}

static void removed_amend_clicked(lv_event_t *e)
{
    const uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= s_med.snap.removed_count || idx >= MED_SNAPSHOT_REMOVED_MAX) {
        return;
    }
    const med_snapshot_removed_t *r = &s_med.snap.removed[idx];
    s_med.amend_use_ids = 1;
    memcpy(s_med.amend_slot_id, r->slot_id, MED_ID_BYTES);
    memcpy(s_med.amend_item_id, r->item_id, MED_ID_BYTES);
    s_med.amend_item = 0;
    s_med.amend_mode = r->status == MED_STATUS_MISSED ? 1u : 0u;
    s_med.view = DESK_MED_VIEW_AMEND;
    s_med.force_rebuild = true;
}

static void med_back_clicked(lv_event_t *e)
{
    (void)e;
    s_med.view = DESK_MED_VIEW_MAIN;
    s_med.amend_use_ids = 0;
    s_med.force_rebuild = true;
}

static void amend_confirm(uint8_t kind)
{
    const uint8_t status = kind == (uint8_t)MED_ACTION_TAKEN ? MED_STATUS_TAKEN
                                                              : MED_STATUS_SKIPPED;
    if (s_med.amend_use_ids != 0u) {
        if (s_med.snap.local_date[0] == '\0') {
            return;
        }
        // 已是同一终态：不重复写入
        med_action_t act;
        memset(&act, 0, sizeof(act));
        act.kind = kind;
        act.flags = MED_ACTION_FLAG_IDS;
        memcpy(act.slot_id, s_med.amend_slot_id, MED_ID_BYTES);
        memcpy(act.item_id, s_med.amend_item_id, MED_ID_BYTES);
        if (med_service_post_action(&act) == 0) {
            ui_toast_show(s_med.amend_mode == 1u ? (kind == (uint8_t)MED_ACTION_TAKEN
                                                         ? "已补登为已服用"
                                                         : "已记录为跳过")
                                                  : (kind == (uint8_t)MED_ACTION_TAKEN
                                                         ? "已改为已服用"
                                                         : "已改为已跳过"),
                          false);
            s_med.view = DESK_MED_VIEW_MAIN;
            s_med.amend_use_ids = 0;
            s_med.force_rebuild = true;
        }
        return;
    }
    if (s_med.selected_slot >= s_med.snap.slot_count ||
        s_med.amend_item >= MED_SNAPSHOT_ITEMS) {
        return;
    }
    const med_snapshot_item_t *it = &s_med.snap.slots[s_med.selected_slot].items[s_med.amend_item];
    if (it->status == status) {
        ui_toast_show(status == MED_STATUS_TAKEN ? "已是已服用，无需修改"
                                                 : "已是已跳过，无需修改",
                      false);
        return;
    }
    const med_action_t act = { .kind = kind, .slot_index = s_med.selected_slot,
                               .item_index = s_med.amend_item };
    if (med_service_post_action(&act) == 0) {
        const char *msg;
        if (s_med.amend_mode == 1u) {
            msg = status == MED_STATUS_TAKEN ? "已补登为已服用" : "已记录为跳过";
        } else {
            msg = status == MED_STATUS_TAKEN ? "已改为已服用" : "已改为已跳过";
        }
        ui_toast_show(msg, false);
        s_med.view = DESK_MED_VIEW_MAIN;
        s_med.force_rebuild = true;
    }
}

static void amend_taken_clicked(lv_event_t *e)
{
    (void)e;
    amend_confirm((uint8_t)MED_ACTION_TAKEN);
}

static void amend_skip_clicked(lv_event_t *e)
{
    (void)e;
    amend_confirm((uint8_t)MED_ACTION_SKIPPED);
}

// ---------- 页面内容构建 ----------

static const med_snapshot_slot_t *find_due_slot_ui(void)
{
    const int ps = desk_med_prompt_slot(&s_med.snap);
    if (ps >= 0 && (uint8_t)ps < s_med.snap.slot_count) {
        return &s_med.snap.slots[ps];
    }
    // 跨天宽限 occurrence 归属更早日期，优先于今日时段（与原型 medDueSlots 排序一致）
    for (uint8_t pass = 0; pass < 2u; pass++) {
        for (uint8_t i = 0; i < s_med.snap.slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            med_snapshot_slot_t *s = &s_med.snap.slots[i];
            if (!desk_med_slot_visible(s) || s->active_today == 0u) {
                continue;
            }
            const bool cross = (s->flags & MED_SNAP_SLOT_CROSS_DAY) != 0u;
            if ((pass == 0u) != cross) {
                continue;
            }
            if (s->agg == MED_AGG_PENDING || s->agg == MED_AGG_PARTIAL ||
                s->agg == MED_AGG_SNOOZED) {
                return s;
            }
        }
    }
    return NULL;
}

static int slot_index_of(const med_snapshot_slot_t *slot)
{
    const intptr_t off = (intptr_t)slot - (intptr_t)&s_med.snap.slots[0];
    if (off < 0 || (size_t)off >= sizeof(s_med.snap.slots[0]) * MED_SNAPSHOT_SLOTS) {
        return -1;
    }
    return (int)(off / (intptr_t)sizeof(s_med.snap.slots[0]));
}

static void build_banners(lv_obj_t *parent)
{
    const med_snapshot_t *s = &s_med.snap;
    if (s->time_valid == 0u) {
        inline_warning_create(parent, LV_SYMBOL_WARNING,
            "时间未确认，提醒已暂停。连接 Studio 对时后恢复计划；已保存的计划与记录完整保留。");
    } else if (s->time_suspect != 0u) {
        inline_warning_create(parent, LV_SYMBOL_WARNING,
            "设备时间异常，提醒已暂停。连接 Studio 重新对时后恢复；已记录状态不会被改写。");
    }
    if (s->unsaved_count > 0u) {
        char buf[128];
        snprintf(buf, sizeof(buf),
                 "%" PRIu32 " 条记录在录音期间暂存，停止录音后自动保存；此时断电可能丢失。",
                 s->unsaved_count);
        inline_warning_create(parent, LV_SYMBOL_REFRESH, buf);
    }
    if (s->pending_sync_count > 0u) {
        char buf[128];
        if (s->unsaved_count > 0u) {
            snprintf(buf, sizeof(buf),
                     "%" PRIu32 " 条记录待连接 Studio 同步（其中 %" PRIu32 " 条待保存）。",
                     s->pending_sync_count, s->unsaved_count);
        } else {
            snprintf(buf, sizeof(buf),
                     "%" PRIu32 " 条记录已保存在设备，待连接 Studio 同步。",
                     s->pending_sync_count);
        }
        inline_warning_create(parent, LV_SYMBOL_REFRESH, buf);
    }
    if ((s->flags & MED_SNAP_FLAG_PLAN_UPDATED) != 0u) {
        inline_warning_create(parent, LV_SYMBOL_OK,
            "计划已更新，今日列表已按新计划重新核对；已记录状态保留。");
    }
    if ((s->flags & MED_SNAP_FLAG_TIME_CHANGED) != 0u) {
        inline_warning_create(parent, LV_SYMBOL_OK,
            "本地时间已变化，今日提醒已按新时间重新核对；已记录状态不会被改写。");
    }
}

static void build_medical_note(lv_obj_t *parent)
{
    lv_obj_t *n = ui_label(parent, "仅用于记录与提醒，不替代医嘱或专业医疗判断",
                           (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_width(n, LV_PCT(100));
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(n, 2, 0);
}

static void build_slot_actions(lv_obj_t *parent, const med_snapshot_slot_t *slot, int slot_idx)
{
    const bool time_ok = desk_med_time_ok(&s_med.snap);
    const bool can_act = slot->active_today && slot->final_count < slot->item_count &&
                         (slot->agg == MED_AGG_PENDING || slot->agg == MED_AGG_PARTIAL ||
                          slot->agg == MED_AGG_SNOOZED);
    if (!can_act) {
        return;
    }
    const uint8_t remaining = slot->item_count > slot->final_count
                                  ? (uint8_t)(slot->item_count - slot->final_count)
                                  : 0u;
    const char *taken_label = (slot->item_count > 1u && remaining > 1u) ? "全部已服用"
                                                                         : "已服用";
    const char *block = snooze_block_text(slot);
    const bool snooze_ok = time_ok && block[0] == '\0';
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), DESK_MED_ACTION_H);
    style_plain(row);
    lv_obj_set_style_margin_top(row, 12, 0);
    lv_obj_set_style_pad_column(row, DESK_MED_ACTION_GAP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_t *b1 = med_button_create(row, taken_label, MED_BTN_PRIMARY, time_ok,
                                     slot_taken_clicked, (void *)(intptr_t)slot_idx,
                                     DESK_MED_ACTION_H);
    lv_obj_set_width(b1, 0);
    lv_obj_set_flex_grow(b1, 1);
    lv_obj_t *b2 = med_button_create(row, "跳过", MED_BTN_NORMAL, time_ok,
                                     slot_skip_clicked, (void *)(intptr_t)slot_idx,
                                     DESK_MED_ACTION_H);
    lv_obj_set_width(b2, 0);
    lv_obj_set_flex_grow(b2, 1);
    lv_obj_t *b3 = med_button_create(row, "稍后 10 分钟", MED_BTN_NORMAL, snooze_ok,
                                     slot_snooze_clicked, (void *)(intptr_t)slot_idx,
                                     DESK_MED_ACTION_H);
    lv_obj_set_width(b3, 0);
    lv_obj_set_flex_grow(b3, 1);
    if (block[0] != '\0') {
        lv_obj_t *note = ui_label(parent, "", (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
        char buf[96];
        snprintf(buf, sizeof(buf), "稍后不可用：%s", block);
        lv_label_set_text(note, buf);
        lv_obj_set_style_margin_top(note, 8, 0);
    }
}

static void build_main_view(lv_obj_t *parent)
{
    const med_snapshot_t *snap = &s_med.snap;
    build_banners(parent);

    char date_line[64];
    char md[8];
    if (strlen(snap->local_date) >= 10u) {
        snprintf(md, sizeof(md), "%.5s", snap->local_date + 5);
    } else {
        snprintf(md, sizeof(md), "%.5s", snap->local_date);
    }
    snprintf(date_line, sizeof(date_line), "%.5s · %.8s · 设备本地日期", md,
             weekday_name(snap->weekday));
    lv_obj_t *dl = ui_label(parent, date_line, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_style_margin_top(dl, 2, 0);

    uint8_t visible_n = 0;
    uint8_t missed_n = 0;
    const uint8_t handled_n = desk_med_handled_slots(snap, &visible_n, &missed_n);
    if (visible_n == 0u) {
        lv_obj_t *box = lv_obj_create(parent);
        lv_obj_set_size(box, LV_PCT(100), 0);
        lv_obj_set_flex_grow(box, 1);
        style_plain(box);
        lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_hor(box, 20, 0);
        lv_obj_t *ic = desk_icon_create(box, DESK_ICON_PILL, 36, D_TEXT2);
        if (ic != NULL) {
            lv_obj_set_style_margin_bottom(ic, 12, 0);
        }
        lv_obj_t *title = ui_label(box, "今日没有安排", (desk_theme_is_modern() ? FONT_PAGE_TITLE : FONT_TITLE), D_TEXT);
        (void)title;
        char nx[80];
        char body[200];
        if (desk_med_next_occurrence(snap, nx, sizeof(nx))) {
            snprintf(body, sizeof(body),
                     "计划存在，但今天没有匹配的时段（星期掩码或已停用）。\n下一次：%s。",
                     nx);
        } else {
            strcpy(body, "计划存在，但今天没有匹配的时段（星期掩码或已停用）。\n暂无后续安排。");
        }
        lv_obj_t *p = ui_label(box, body, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
        lv_obj_set_width(p, 300);
        lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_line_space(p, 4, 0);
        lv_obj_set_style_margin_top(p, 8, 0);
        build_medical_note(box);
        return;
    }

    // 当前/下一时段卡
    const med_snapshot_slot_t *due = find_due_slot_ui();
    const med_snapshot_slot_t *card = due;
    if (card == NULL && s_med.selected_slot < snap->slot_count &&
        desk_med_slot_visible(&snap->slots[s_med.selected_slot])) {
        card = &snap->slots[s_med.selected_slot];
    }
    if (card == NULL) {
        for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            if (desk_med_slot_visible(&snap->slots[i])) {
                card = &snap->slots[i];
                break;
            }
        }
    }
    if (card != NULL) {
        const int card_idx = slot_index_of(card);
        lv_obj_t *dose_card = med_card_create(parent);
        char head_text[64];
        snprintf(head_text, sizeof(head_text), "%s · %s", card->label, card->local_time);
        lv_obj_t *head = card_head_create(dose_card, head_text);
        lv_obj_t *head_title = lv_obj_get_child(head, 0);
        if (head_title != NULL) {
            ui_theme_apply_text(head_title, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT);
        }
        char blabel[24];
        const char *tone = "";
        desk_med_slot_badge(card, blabel, sizeof(blabel), &tone);
        badge_create(head, blabel, tone, (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));

        char note[64];
        slot_note_text(card, note, sizeof(note));
        if (note[0] != '\0') {
            lv_obj_t *nl = ui_label(dose_card, note, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
            lv_obj_set_style_margin_top(nl, 8, 0);
        }
        lv_obj_t *items_lab = lv_label_create(dose_card);
        ui_theme_apply_text(items_lab, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT2);
        lv_label_set_long_mode(items_lab, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(items_lab, LV_PCT(100));
        lv_obj_set_style_margin_top(items_lab, 8, 0);
        lv_obj_set_style_text_line_space(items_lab, 4, 0);
        char items_buf[512];
        items_buf[0] = '\0';
        size_t used = 0;
        for (uint8_t j = 0; j < card->item_count && j < MED_SNAPSHOT_ITEMS; j++) {
            const med_snapshot_item_t *it = &card->items[j];
            used += (size_t)snprintf(items_buf + used, sizeof(items_buf) - used, "%s%s%s%s",
                                     j > 0u ? "\n" : "", it->name,
                                     it->dose[0] != '\0' ? " · " : "", it->dose);
        }
        lv_label_set_text(items_lab, items_buf);

        if (card->agg == MED_AGG_SNOOZED) {
            char sn[96];
            if (card->snooze_at_min != MED_SNAPSHOT_SNOOZE_NONE) {
                snprintf(sn, sizeof(sn),
                         "已稍后 10 分钟，将在 %02u:%02u 再次提醒（不增加提醒次数）。",
                         (unsigned)(card->snooze_at_min / 60u),
                         (unsigned)(card->snooze_at_min % 60u));
            } else {
                strcpy(sn, "已稍后 10 分钟，将在稍后再次提醒（不增加提醒次数）。");
            }
            lv_obj_t *sl = ui_label(dose_card, sn, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
            lv_obj_set_style_margin_top(sl, 8, 0);
        }

        const bool can_act = card->active_today && card->final_count < card->item_count &&
                             (card->agg == MED_AGG_PENDING || card->agg == MED_AGG_PARTIAL ||
                              card->agg == MED_AGG_SNOOZED);
        if (can_act) {
            build_slot_actions(dose_card, card, card_idx);
        } else if (card->agg == MED_AGG_UPCOMING) {
            lv_obj_t *l = ui_label(dose_card, "未到时间，不能提前打卡。", (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION),
                                   D_TEXT2);
            lv_obj_set_style_margin_top(l, 8, 0);
        } else if (card->agg != MED_AGG_NONE) {
            const char *reason = card->agg == MED_AGG_MISSED
                                     ? "已超过 60 分钟，自动记为错过。"
                                     : card->agg == MED_AGG_MISSED_MIXED
                                           ? "含错过项，可逐项回改。"
                                           : "已记录。";
            char rbuf[160];
            snprintf(rbuf, sizeof(rbuf), "%s", reason);
            lv_obj_t *l = ui_label(dose_card, rbuf, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
            lv_obj_set_width(l, LV_PCT(100));
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_margin_top(l, 8, 0);
            lv_obj_t *open = med_button_create(dose_card,
                                               card->item_count > 1u ? "查看逐项记录"
                                                                     : "补登／回改",
                                               MED_BTN_LINK, true, open_slot_clicked,
                                               (void *)(intptr_t)card_idx, DESK_MED_ACTION_H);
            lv_obj_set_style_margin_top(open, 10, 0);
            lv_obj_t *btnlab = lv_obj_get_child(open, 0);
            if (btnlab != NULL) {
                lv_obj_center(btnlab);
            }
        }
    }

    // 今日计划标题
    char title_buf[96];
    if (missed_n > 0u) {
        snprintf(title_buf, sizeof(title_buf), "今日计划 · 已处理 %u/%u 时段 · 含 %u 项错过",
                 (unsigned)handled_n, (unsigned)visible_n, (unsigned)missed_n);
    } else {
        snprintf(title_buf, sizeof(title_buf), "今日计划 · 已处理 %u/%u 时段",
                 (unsigned)handled_n, (unsigned)visible_n);
    }
    lv_obj_t *st = ui_label(parent, title_buf, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_style_margin_top(st, 4, 0);

    // 今日列表
    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_set_size(list, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(list, D_CARD, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_radius(list, 14, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(list, false);
    for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
        const med_snapshot_slot_t *s = &snap->slots[i];
        if (!desk_med_slot_visible(s)) {
            continue;
        }
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_set_size(row, LV_PCT(100), DESK_MED_ITEM_ROW_MIN_H);
        style_plain(row);
        lv_obj_set_clickable(row, true);
        lv_obj_add_event_cb(row, open_slot_clicked, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
        lv_obj_set_style_pad_hor(row, 12, 0);
        lv_obj_set_style_pad_ver(row, 7, 0);
        lv_obj_set_style_pad_column(row, 12, 0);
        if (i > 0u) {
            lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
            lv_obj_set_style_border_color(row, UI_DESK_ROW_SEPARATOR, 0);
            lv_obj_set_style_border_width(row, 1, 0);
        }
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        char main_text[128];
        char note[64];
        slot_note_text(s, note, sizeof(note));
        if (note[0] != '\0') {
            snprintf(main_text, sizeof(main_text), "%s · %s\n%s", s->label, s->local_time,
                     note);
        } else {
            snprintf(main_text, sizeof(main_text), "%s · %s", s->label, s->local_time);
        }
        lv_obj_t *lab = ui_label(row, main_text, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT2);
        lv_obj_set_width(lab, 0);
        lv_obj_set_flex_grow(lab, 1);
        lv_obj_set_style_text_line_space(lab, 3, 0);
        char blabel[24];
        const char *tone = "";
        desk_med_slot_badge(s, blabel, sizeof(blabel), &tone);
        badge_create(row, blabel, tone, (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));
    }
    // 已移除时段/药品补充行（只有 ID 与状态）
    for (uint8_t r = 0; r < snap->removed_count && r < MED_SNAPSHOT_REMOVED_MAX; r++) {
        const med_snapshot_removed_t *rm = &snap->removed[r];
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_set_size(row, LV_PCT(100), DESK_MED_ITEM_ROW_MIN_H);
        style_plain(row);
        lv_obj_set_clickable(row, true);
        lv_obj_add_event_cb(row, removed_amend_clicked, LV_EVENT_CLICKED,
                            (void *)(intptr_t)r);
        lv_obj_set_style_pad_hor(row, 12, 0);
        lv_obj_set_style_pad_ver(row, 7, 0);
        lv_obj_set_style_pad_column(row, 12, 0);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_color(row, UI_DESK_ROW_SEPARATOR, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        char upd[24];
        format_updated_time(snap, rm->updated_at_s, false, "", upd, sizeof(upd));
        char meta[96];
        snprintf(meta, sizeof(meta), "已移除时段\n计划已移除%s%s", upd[0] ? " · 修改于 " : "",
                 upd);
        lv_obj_t *lab = ui_label(row, meta, (desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT), D_TEXT2);
        lv_obj_set_width(lab, 0);
        lv_obj_set_flex_grow(lab, 1);
        lv_obj_set_style_text_line_space(lab, 3, 0);
        badge_create(row, item_status_text(rm->status), item_status_tone(rm->status),
                     (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));
    }
    build_medical_note(parent);
}

static void build_items_view(lv_obj_t *parent)
{
    const med_snapshot_t *snap = &s_med.snap;
    if (s_med.selected_slot >= snap->slot_count) {
        s_med.view = DESK_MED_VIEW_MAIN;
        build_main_view(parent);
        return;
    }
    const uint8_t si = s_med.selected_slot;
    const med_snapshot_slot_t *slot = &snap->slots[si];
    const bool valid = desk_med_time_ok(snap);

    lv_obj_t *back = med_button_create(parent, "‹ 今日列表", MED_BTN_TEXT, true,
                                       med_back_clicked, NULL, DESK_MED_BACK_H);
    lv_obj_set_width(back, LV_PCT(100));
    lv_obj_t *blab = lv_obj_get_child(back, 0);
    if (blab != NULL) {
        lv_obj_set_style_text_color(blab, D_ACTION, 0);
        lv_obj_align(blab, LV_ALIGN_LEFT_MID, 0, 0);
    }

    char title[64];
    snprintf(title, sizeof(title), "%s · %s", slot->label, slot->local_time);
    lv_obj_t *head = lv_obj_create(parent);
    lv_obj_set_size(head, LV_PCT(100), LV_SIZE_CONTENT);
    style_plain(head);
    lv_obj_set_style_pad_column(head, 10, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *tl = ui_label(head, title, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT);
    lv_obj_set_width(tl, 0);
    lv_obj_set_flex_grow(tl, 1);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
    char blabel[24];
    const char *tone = "";
    desk_med_slot_badge(slot, blabel, sizeof(blabel), &tone);
    badge_create(head, blabel, tone, (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));

    char note[64];
    slot_note_text(slot, note, sizeof(note));
    if (note[0] != '\0') {
        lv_obj_t *nl = ui_label(parent, note, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
        (void)nl;
    }

    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_set_size(list, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(list, D_CARD, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_radius(list, 12, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(list, false);
    const bool not_due = slot->active_today && slot->agg == MED_AGG_UPCOMING;
    for (uint8_t j = 0; j < slot->item_count && j < MED_SNAPSHOT_ITEMS; j++) {
        const med_snapshot_item_t *it = &slot->items[j];
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
        style_plain(row);
        lv_obj_set_style_pad_hor(row, 12, 0);
        lv_obj_set_style_pad_ver(row, 8, 0);
        lv_obj_set_style_pad_column(row, 10, 0);
        lv_obj_set_style_min_height(row, DESK_MED_ITEM_ROW_MIN_H, 0);
        if (j > 0u) {
            lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
            lv_obj_set_style_border_color(row, UI_DESK_ROW_SEPARATOR, 0);
            lv_obj_set_style_border_width(row, 1, 0);
        }
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);

        lv_obj_t *main = lv_obj_create(row);
        lv_obj_set_size(main, 0, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(main, 1);
        style_plain(main);
        lv_obj_set_flex_flow(main, LV_FLEX_FLOW_COLUMN);
        lv_obj_t *name = ui_label(main, it->name, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT);
        (void)name;
        char meta[128];
        char upd[32];
        format_updated_time(snap, it->updated_at_s,
                            (slot->flags & MED_SNAP_SLOT_CROSS_DAY) != 0u, slot->date_label,
                            upd, sizeof(upd));
        if (upd[0] != '\0') {
            snprintf(meta, sizeof(meta), "%s · 修改于 %s%s",
                     it->dose[0] != '\0' ? it->dose : "—", upd,
                     (it->flags & MED_SNAP_ITEM_AUTO) != 0u ? " · 自动记为错过" : "");
        } else {
            snprintf(meta, sizeof(meta), "%s", it->dose[0] != '\0' ? it->dose : "—");
        }
        lv_obj_t *ml = ui_label(main, meta, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT2);
        lv_obj_set_style_margin_top(ml, 3, 0);

        const bool fin = med_item_final(it->status);
        badge_create(row, fin ? item_status_text(it->status)
                              : (not_due ? "未到时" : item_status_text(MED_SNAPSHOT_STATUS_NONE)),
                     fin ? item_status_tone(it->status) : (not_due ? "" : "warn"), (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));

        const uint32_t packed = ((uint32_t)si << 8) | j;
        if (fin) {
            med_button_create(row, "回改", MED_BTN_LINK, valid, item_amend_clicked,
                              (void *)(uintptr_t)packed, DESK_MED_ACTION_H);
        } else if (not_due) {
            med_button_create(row, "未到时间", MED_BTN_LINK, false, NULL, NULL,
                              DESK_MED_ACTION_H);
        } else {
            lv_obj_t *mini = lv_obj_create(row);
            lv_obj_set_size(mini, 128, DESK_MED_ACTION_H);
            style_plain(mini);
            lv_obj_set_flex_flow(mini, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_column(mini, 6, 0);
            lv_obj_t *b1 = med_button_create(mini, "已服用", MED_BTN_PRIMARY, valid,
                                             item_taken_clicked, (void *)(uintptr_t)packed,
                                             DESK_MED_ACTION_H);
            lv_obj_set_width(b1, 0);
            lv_obj_set_flex_grow(b1, 1);
            lv_obj_t *b2 = med_button_create(mini, "跳过", MED_BTN_NORMAL, valid,
                                             item_skip_clicked, (void *)(uintptr_t)packed,
                                             DESK_MED_ACTION_H);
            lv_obj_set_width(b2, 0);
            lv_obj_set_flex_grow(b2, 1);
        }
    }
    const bool can_act = slot->active_today && slot->final_count < slot->item_count &&
                         (slot->agg == MED_AGG_PENDING || slot->agg == MED_AGG_PARTIAL ||
                          slot->agg == MED_AGG_SNOOZED);
    if (can_act) {
        lv_obj_t *actions_box = lv_obj_create(parent);
        lv_obj_set_size(actions_box, LV_PCT(100), LV_SIZE_CONTENT);
        style_plain(actions_box);
        lv_obj_set_flex_flow(actions_box, LV_FLEX_FLOW_COLUMN);
        build_slot_actions(actions_box, slot, (int)si);
    }
    if (!valid) {
        lv_obj_t *l = ui_label(parent, "时间未确认或异常：当前仅可查看，不能打卡或修改。",
                               (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
        (void)l;
    }
    build_medical_note(parent);
}

static void build_amend_view(lv_obj_t *parent)
{
    const med_snapshot_t *snap = &s_med.snap;
    const bool valid = desk_med_time_ok(snap);
    const char *slot_title = "";
    const char *item_title = "";
    const char *item_dose = "";
    uint8_t status = MED_SNAPSHOT_STATUS_NONE;
    uint32_t updated_s = 0u;
    uint8_t flags = 0u;
    bool cross_day = false;
    const char *date_label = "";
    char title_buf[96];

    if (s_med.amend_use_ids != 0u) {
        slot_title = "已移除时段";
        item_title = "已移除的药品";
        // 从已移除列表查找状态字段（s_med.snap.removed）
        for (uint8_t i = 0; i < snap->removed_count && i < MED_SNAPSHOT_REMOVED_MAX; i++) {
            const med_snapshot_removed_t *r = &snap->removed[i];
            if (memcmp(r->slot_id, s_med.amend_slot_id, MED_ID_BYTES) == 0 &&
                memcmp(r->item_id, s_med.amend_item_id, MED_ID_BYTES) == 0) {
                status = r->status;
                updated_s = r->updated_at_s;
                flags = r->flags;
                break;
            }
        }
    } else {
        if (s_med.selected_slot >= snap->slot_count ||
            s_med.amend_item >= MED_SNAPSHOT_ITEMS) {
            s_med.view = DESK_MED_VIEW_MAIN;
            build_main_view(parent);
            return;
        }
        const med_snapshot_slot_t *slot = &snap->slots[s_med.selected_slot];
        const med_snapshot_item_t *it = &slot->items[s_med.amend_item];
        slot_title = slot->label;
        item_title = it->name;
        item_dose = it->dose;
        status = it->status;
        updated_s = it->updated_at_s;
        flags = it->flags;
        cross_day = (slot->flags & MED_SNAP_SLOT_CROSS_DAY) != 0u;
        date_label = slot->date_label;
        snprintf(title_buf, sizeof(title_buf), "%s · %s", slot->label, slot->local_time);
    }

    lv_obj_t *back = med_button_create(parent, "‹ 今日列表", MED_BTN_TEXT, true,
                                       med_back_clicked, NULL, DESK_MED_BACK_H);
    lv_obj_set_width(back, LV_PCT(100));
    lv_obj_t *blab = lv_obj_get_child(back, 0);
    if (blab != NULL) {
        lv_obj_set_style_text_color(blab, D_ACTION, 0);
        lv_obj_align(blab, LV_ALIGN_LEFT_MID, 0, 0);
    }

    lv_obj_t *head = lv_obj_create(parent);
    lv_obj_set_size(head, LV_PCT(100), LV_SIZE_CONTENT);
    style_plain(head);
    lv_obj_set_style_pad_column(head, 10, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *tl = ui_label(head, s_med.amend_use_ids ? slot_title : title_buf,
                            (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT);
    lv_obj_set_width(tl, 0);
    lv_obj_set_flex_grow(tl, 1);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
    char blabel[24];
    const char *tone = "";
    if (s_med.amend_use_ids) {
        snprintf(blabel, sizeof(blabel), "%s", item_status_text(status));
        tone = item_status_tone(status);
    } else {
        desk_med_slot_badge(&snap->slots[s_med.selected_slot], blabel, sizeof(blabel), &tone);
    }
    badge_create(head, blabel, tone, (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));

    lv_obj_t *card = med_card_create(parent);
    const char *mode_title = s_med.amend_mode == 1u ? "补登记录" : "修改记录";
    lv_obj_t *mh = card_head_create(card, mode_title);
    badge_create(mh, item_status_text(status), item_status_tone(status), (desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY));
    char item_line[96];
    snprintf(item_line, sizeof(item_line), "%s%s%s", item_title,
             item_dose[0] != '\0' ? " · " : "", item_dose);
    lv_obj_t *il = ui_label(card, item_line, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT2);
    lv_obj_set_style_margin_top(il, 8, 0);

    char upd[32];
    format_updated_time(snap, updated_s, cross_day, date_label, upd, sizeof(upd));
    char info[256];
    if (upd[0] != '\0') {
        snprintf(info, sizeof(info),
                 "上次修改：%s%s · 修改后会更新修改时间并同步到 Studio；只影响这一项，不覆盖同组其他项。",
                 upd, (flags & MED_SNAP_ITEM_AUTO) != 0u ? "（自动记为错过）" : "");
    } else {
        strcpy(info, "尚未记录 · 修改后会更新修改时间并同步到 Studio；只影响这一项，不覆盖同组其他项。");
    }
    lv_obj_t *infol = ui_label(card, info, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_width(infol, LV_PCT(100));
    lv_label_set_long_mode(infol, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(infol, 4, 0);
    lv_obj_set_style_margin_top(infol, 8, 0);

    lv_obj_t *row = lv_obj_create(card);
    lv_obj_set_size(row, LV_PCT(100), DESK_MED_ACTION_H);
    style_plain(row);
    lv_obj_set_style_margin_top(row, 12, 0);
    lv_obj_set_style_pad_column(row, DESK_MED_ACTION_GAP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    const char *t1 = s_med.amend_mode == 1u ? "补登为已服用" : "改为已服用";
    const char *t2 = s_med.amend_mode == 1u ? "记录为跳过" : "改为已跳过";
    lv_obj_t *b1 = med_button_create(row, t1, MED_BTN_PRIMARY, valid, amend_taken_clicked,
                                     NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b1, 0);
    lv_obj_set_flex_grow(b1, 1);
    lv_obj_t *b2 = med_button_create(row, t2, MED_BTN_NORMAL, valid, amend_skip_clicked,
                                     NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b2, 0);
    lv_obj_set_flex_grow(b2, 1);
    lv_obj_t *b3 = med_button_create(row, "返回", MED_BTN_NORMAL, true, med_back_clicked,
                                     NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b3, 0);
    lv_obj_set_flex_grow(b3, 1);
    build_medical_note(parent);
}

static void build_empty_no_plan(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_size(box, LV_PCT(100), 0);
    lv_obj_set_flex_grow(box, 1);
    style_plain(box);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(box, 20, 0);
    lv_obj_t *ic = desk_icon_create(box, DESK_ICON_PILL, 36, D_TEXT2);
    if (ic != NULL) {
        lv_obj_set_style_margin_bottom(ic, 12, 0);
    }
    ui_label(box, "还没有用药计划", (desk_theme_is_modern() ? FONT_PAGE_TITLE : FONT_TITLE), D_TEXT);
    lv_obj_t *p = ui_label(box,
        "请在 Beecord Studio 的“用药提醒”中设置时段与药品；连接后会自动同步到本设备。",
        (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_width(p, 300);
    lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(p, 4, 0);
    lv_obj_set_style_margin_top(p, 8, 0);
    build_medical_note(box);
}

static void rebuild_med_page(void)
{
    if (!s_med.created || s_med.content == NULL) {
        return;
    }
    lv_obj_clean(s_med.content);
    if (s_med.snap.slot_count == 0u || s_med.snap.has_plan == 0u) {
        build_empty_no_plan(s_med.content);
    } else if (s_med.view == DESK_MED_VIEW_ITEMS) {
        build_items_view(s_med.content);
    } else if (s_med.view == DESK_MED_VIEW_AMEND) {
        build_amend_view(s_med.content);
    } else {
        build_main_view(s_med.content);
    }
    lv_obj_scroll_to_y(s_med.content, 0, LV_ANIM_OFF);
}

void desk_med_page_create(lv_obj_t *page)
{
    memset(&s_med, 0, sizeof(s_med));
    s_med.view = DESK_MED_VIEW_MAIN;
    s_med.created = true;

    lv_obj_t *head = lv_obj_create(page);
    s_med_head = head;
    lv_obj_set_size(head, LV_PCT(100), DESK_PAGE_HEAD_H);
    lv_obj_set_style_bg_opa(head, 0, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_style_pad_left(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_right(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_top(head, DESK_PAGE_HEAD_INSET_Y, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(head, false);

    lv_obj_t *back = lv_obj_create(head);
    lv_obj_set_size(back, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
    style_plain(back);
    lv_obj_set_style_pad_column(back, 3, 0);
    lv_obj_set_flex_flow(back, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(back, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, page_back_clicked, LV_EVENT_CLICKED, NULL);
    s_med_back_icon = desk_symbol_create(back, LV_SYMBOL_LEFT, &lv_font_montserrat_16, D_ACCENT);
    lv_obj_t *bl = ui_label(back, "小组件", (desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT), D_ACCENT);
    s_med_back_label = bl;
    lv_obj_t *meta = ui_label(head, "吃药打卡", (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    s_med_meta = meta;
    lv_obj_set_style_margin_top(meta, 5, 0);

    s_med.content = lv_obj_create(page);
    lv_obj_set_width(s_med.content, LV_PCT(100));
    lv_obj_set_height(s_med.content, 0);
    lv_obj_set_flex_grow(s_med.content, 1);
    style_plain(s_med.content);
    lv_obj_set_flex_flow(s_med.content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_med.content, DESK_MED_CONTENT_GAP, 0);
    lv_obj_set_style_pad_bottom(s_med.content, 8, 0);
    lv_obj_set_scrollable(s_med.content, true);
    lv_obj_set_scroll_dir(s_med.content, LV_DIR_VER);
    lv_obj_set_style_bg_opa(s_med.content, 0, 0);
    lv_obj_set_style_border_width(s_med.content, 0, 0);
    lv_obj_set_style_pad_hor(s_med.content, 0, 0);
    lv_obj_set_style_pad_top(s_med.content, 0, 0);

    // 初始占位（等待首个快照）
    build_empty_no_plan(s_med.content);
}

void desk_med_apply_theme(void)
{
    if (!s_med.created || s_med_head == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_med_head, desk_theme_page_head_height());
    lv_obj_set_style_text_color(s_med_back_icon, D_ACCENT, 0);
    ui_theme_apply_text(s_med_back_label, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    ui_theme_apply_text(s_med_meta, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    if (s_ov_root != NULL) {
        lv_obj_set_style_bg_color(s_ov_root, D_SCRIM, 0);
        lv_obj_set_style_bg_opa(s_ov_root, D_SCRIM_OPA, 0);
    }
    if (s_ov_card != NULL) {
        lv_obj_set_style_bg_color(s_ov_card, D_CARD, 0);
        lv_obj_set_style_border_color(s_ov_card, D_LINE, 0);
        lv_obj_set_style_border_width(s_ov_card, D_CARD_BORDER ? 1 : 0, 0);
    }
    const int32_t scroll_y = s_med.content != NULL ? lv_obj_get_scroll_y(s_med.content) : 0;
    s_med.force_rebuild = true;
    const med_snapshot_t *snapshot = desk_shell_med_snapshot();
    desk_med_render(snapshot);
    if (s_med.content != NULL) {
        lv_obj_scroll_to_y(s_med.content, scroll_y, LV_ANIM_OFF);
    }
    s_ov_hash = 0u;
    desk_med_overlay_render(snapshot, desk_shell_device_snapshot());
}

void desk_med_render(const med_snapshot_t *snap)
{
    if (!s_med.created || snap == NULL) {
        return;
    }
    const uint32_t base = fnv1a_bytes(((const uint8_t *)snap) + 4u, sizeof(*snap) - 4u);
    const uint32_t state = (uint32_t)s_med.view | ((uint32_t)s_med.selected_slot << 8) |
                           ((uint32_t)s_med.amend_item << 16) |
                           ((uint32_t)s_med.amend_mode << 24);
    uint32_t h = base ^ state ^ (s_med.amend_use_ids ? 0xA5A5A5A5u : 0u);
    if (s_med.amend_use_ids) {
        h ^= fnv1a_bytes(s_med.amend_slot_id, MED_ID_BYTES);
        h ^= fnv1a_bytes(s_med.amend_item_id, MED_ID_BYTES);
    }
    if (!s_med.force_rebuild && h == s_med.hash) {
        return;
    }
    s_med.hash = h;
    s_med.force_rebuild = false;
    s_med.snap = *snap;
    rebuild_med_page();
}

void desk_med_debug_view(uint8_t view, uint8_t slot, uint8_t item, uint8_t amend_mode)
{
    s_med.view = view;
    s_med.selected_slot = slot;
    s_med.amend_item = item;
    s_med.amend_mode = amend_mode;
    s_med.amend_use_ids = 0;
    s_med.force_rebuild = true;
}

void desk_med_debug_reset(void)
{
    s_med.view = DESK_MED_VIEW_MAIN;
    s_med.selected_slot = 0;
    s_med.amend_item = 0;
    s_med.amend_mode = 0;
    s_med.amend_use_ids = 0;
    s_med.force_rebuild = true;
}

// ---------- 提醒层（layer_top，z 序低于系统/OTA 浮层） ----------

static bool overlay_blocked(const device_snapshot_t *main_snap)
{
    if (desk_overlay_is_blocking() || ui_ota_overlay_is_visible()) {
        return true;
    }
    if (main_snap != NULL) {
        const device_storage_state_t st = main_snap->storage_state;
        if (st == DEVICE_STORAGE_FORMAT_CONFIRM || st == DEVICE_STORAGE_FORMATTING ||
            st == DEVICE_STORAGE_FORMAT_FAILED || st == DEVICE_STORAGE_UNAVAILABLE) {
            return true;
        }
    }
    const uint8_t pct = desk_shell_power_pct();
    if (pct != 0xFFu && pct < 15u && !desk_shell_power_charging()) {
        return true;
    }
    return false;
}

static void overlay_taken_clicked(lv_event_t *e)
{
    (void)e;
    const int ps = desk_med_prompt_slot(&s_ov_snap);
    if (ps < 0) {
        return;
    }
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_TAKEN, .slot_index = (uint8_t)ps,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_ov_snap.recording ? "已记录为已服用（待保存）" : "已记录为已服用",
                      false);
        s_ov_snap.prompt_active = 0u;
        s_ov_hash = 0u;
    }
}

static void overlay_skip_clicked(lv_event_t *e)
{
    (void)e;
    const int ps = desk_med_prompt_slot(&s_ov_snap);
    if (ps < 0) {
        return;
    }
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_SKIPPED, .slot_index = (uint8_t)ps,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show(s_ov_snap.recording ? "已记录为跳过（待保存）" : "已记录为跳过", false);
        s_ov_snap.prompt_active = 0u;
        s_ov_hash = 0u;
    }
}

static void overlay_snooze_clicked(lv_event_t *e)
{
    (void)e;
    const int ps = desk_med_prompt_slot(&s_ov_snap);
    if (ps < 0) {
        return;
    }
    const med_action_t act = { .kind = (uint8_t)MED_ACTION_SNOOZE, .slot_index = (uint8_t)ps,
                               .item_index = MED_ACTION_ITEM_ALL };
    if (med_service_post_action(&act) == 0) {
        ui_toast_show("已稍后 10 分钟提醒（不增加提醒次数）", false);
        s_ov_snap.prompt_active = 0u;
        s_ov_hash = 0u;
    }
}

void desk_med_overlay_create(void)
{
    s_ov_root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_ov_root, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_color(s_ov_root, D_SCRIM, 0);
    lv_obj_set_style_bg_opa(s_ov_root, D_SCRIM_OPA, 0);
    lv_obj_set_style_border_width(s_ov_root, 0, 0);
    lv_obj_set_style_pad_all(s_ov_root, 28, 0);
    lv_obj_set_style_radius(s_ov_root, 0, 0);
    lv_obj_set_scrollable(s_ov_root, false);
    lv_obj_set_clickable(s_ov_root, true);
    lv_obj_set_flex_flow(s_ov_root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_ov_root, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    s_ov_card = lv_obj_create(s_ov_root);
    lv_obj_set_width(s_ov_card, LV_PCT(100));
    lv_obj_set_height(s_ov_card, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(s_ov_card, D_CARD, 0);
    lv_obj_set_style_bg_opa(s_ov_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ov_card, 0, 0);
    lv_obj_set_style_radius(s_ov_card, UI_RADIUS_XL, 0);
    lv_obj_set_style_pad_all(s_ov_card, DESK_MED_DIALOG_PAD, 0);
    lv_obj_set_style_pad_row(s_ov_card, 0, 0);
    lv_obj_set_flex_flow(s_ov_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_ov_card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_ov_card, false);

    lv_obj_set_hidden(s_ov_root, true);
    s_ov_created = true;
}

static void rebuild_overlay(void)
{
    if (!s_ov_created || s_ov_card == NULL) {
        return;
    }
    lv_obj_clean(s_ov_card);
    const med_snapshot_t *snap = &s_ov_snap;
    const int ps = desk_med_prompt_slot(snap);
    if (ps < 0) {
        return;
    }
    const med_snapshot_slot_t *slot = &snap->slots[ps];
    const bool time_ok = desk_med_time_ok(snap);
    const bool can_act = time_ok && slot->active_today && slot->final_count < slot->item_count;
    const uint8_t remaining = slot->item_count > slot->final_count
                                  ? (uint8_t)(slot->item_count - slot->final_count)
                                  : 0u;
    const char *action_label = (slot->item_count > 1u && remaining > 1u) ? "全部已服用"
                                                                         : "已服用";
    const char *block = snooze_block_text(slot);
    const bool snooze_ok = can_act && block[0] == '\0';

    lv_obj_t *icon = icon_circle_create(s_ov_card, DESK_DIALOG_ICON,
                                        D_AMBER_SOFT, DESK_ICON_PILL,
                                        D_ACTION, 22);
    lv_obj_set_style_margin_bottom(icon, 12, 0);

    char title[96];
    snprintf(title, sizeof(title), "%s用药 · %u 项", slot->label,
             (unsigned)slot->item_count);
    lv_obj_t *tl = ui_label(s_ov_card, title, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT);
    lv_obj_set_width(tl, LV_PCT(100));
    lv_obj_set_style_text_align(tl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_WRAP);

    char items_buf[512];
    items_buf[0] = '\0';
    size_t used = 0;
    for (uint8_t j = 0; j < slot->item_count && j < MED_SNAPSHOT_ITEMS; j++) {
        const med_snapshot_item_t *it = &slot->items[j];
        used += (size_t)snprintf(items_buf + used, sizeof(items_buf) - used, "%s%s%s%s",
                                 j > 0u ? "\n" : "", it->name,
                                 it->dose[0] != '\0' ? " · " : "", it->dose);
    }
    lv_obj_t *il = ui_label(s_ov_card, items_buf, (desk_theme_is_modern() ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN), D_TEXT2);
    lv_obj_set_width(il, LV_PCT(100));
    lv_obj_set_style_text_align(il, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(il, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(il, 4, 0);
    lv_obj_set_style_margin_top(il, 9, 0);

    const unsigned count = slot->prompt_count < 1u ? 1u
                           : (slot->prompt_count > MED_PROMPT_MAX ? MED_PROMPT_MAX
                                                                  : slot->prompt_count);
    char sub[160];
    snprintf(sub, sizeof(sub), "第 %u/%u 次提醒", count, (unsigned)MED_PROMPT_MAX);
    size_t slen = strlen(sub);
    if (snap->prompt_extra_count > 0u) {
        snprintf(sub + slen, sizeof(sub) - slen,
                 " · 另有 %u 个时段到点，按最早到点依次提醒",
                 (unsigned)snap->prompt_extra_count);
        slen = strlen(sub);
    }
    if (s_ov_woke_from_off) {
        snprintf(sub + slen, sizeof(sub) - slen, " · 已自动亮屏");
    }
    lv_obj_t *sl = ui_label(s_ov_card, sub, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_width(sl, LV_PCT(100));
    lv_obj_set_style_text_align(sl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_margin_top(sl, 8, 0);

    if (snap->recording != 0u) {
        // 无法区分暂停态；录音中统一显示静默说明（暂停也静音）
        lv_obj_t *quiet = badge_create(s_ov_card, "录音中 · 仅显示提醒，不播放提示音",
                                       "warn", (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION));
        lv_obj_set_style_margin_top(quiet, 8, 0);
    }
    if (snap->unsaved_count > 0u) {
        char qb[64];
        snprintf(qb, sizeof(qb), "待保存 %" PRIu32 " 条 · 停止录音后自动保存",
                 snap->unsaved_count);
        lv_obj_t *q = badge_create(s_ov_card, qb, "warn", (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION));
        lv_obj_set_style_margin_top(q, 8, 0);
    }

    lv_obj_t *row = lv_obj_create(s_ov_card);
    lv_obj_set_size(row, LV_PCT(100), DESK_MED_ACTION_H);
    style_plain(row);
    lv_obj_set_style_margin_top(row, 12, 0);
    lv_obj_set_style_pad_column(row, DESK_MED_ACTION_GAP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_t *b1 = med_button_create(row, action_label, MED_BTN_PRIMARY, can_act,
                                     overlay_taken_clicked, NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b1, 0);
    lv_obj_set_flex_grow(b1, 1);
    lv_obj_t *b2 = med_button_create(row, "跳过", MED_BTN_NORMAL, can_act,
                                     overlay_skip_clicked, NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b2, 0);
    lv_obj_set_flex_grow(b2, 1);
    lv_obj_t *b3 = med_button_create(row, "稍后 10 分钟", MED_BTN_NORMAL, snooze_ok,
                                     overlay_snooze_clicked, NULL, DESK_MED_ACTION_H);
    lv_obj_set_width(b3, 0);
    lv_obj_set_flex_grow(b3, 1);
    if (block[0] != '\0') {
        char nb[96];
        snprintf(nb, sizeof(nb), "稍后不可用：%s", block);
        lv_obj_t *nl = ui_label(s_ov_card, nb, (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
        lv_obj_set_width(nl, LV_PCT(100));
        lv_obj_set_style_text_align(nl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_margin_top(nl, 8, 0);
    }
    lv_obj_t *note = ui_label(s_ov_card, "仅用于记录与提醒，不替代医嘱或专业医疗判断",
                              (desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION), D_TEXT2);
    lv_obj_set_width(note, LV_PCT(100));
    lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(note, 8, 0);
}

void desk_med_overlay_render(const med_snapshot_t *snap, const device_snapshot_t *main_snap)
{
    if (!s_ov_created || snap == NULL) {
        return;
    }
    // 录音停止后一次性"有待处理的用药提醒"（静默 toast，不播提示音）
    if (snap->alert_pending != 0u) {
        if (!s_alert_pending_seen) {
            s_alert_pending_seen = true;
            ui_toast_show("已保存录音 · 有待处理的用药提醒", false);
            med_service_clear_alert_pending();
        }
    } else {
        s_alert_pending_seen = false;
    }

    const int ps = desk_med_prompt_slot(snap);
    const bool blocked = overlay_blocked(main_snap);
    const bool visible = ps >= 0 && !blocked && !med_service_diag_suppressed();
    bool prompt_event = false;
    if (visible) {
        const uint8_t prompt_count = snap->slots[ps].prompt_count;
        prompt_event = ps != (int)s_ov_prompt_slot ||
                       prompt_count != s_ov_prompt_count ||
                       snap->prompt_extra_count != s_ov_prompt_extra;
        s_ov_prompt_slot = (int8_t)ps;
        s_ov_prompt_count = prompt_count;
        s_ov_prompt_extra = snap->prompt_extra_count;
    } else {
        s_ov_prompt_slot = -1;
        s_ov_prompt_count = 0u;
        s_ov_prompt_extra = 0u;
    }
    const uint32_t h = fnv1a_bytes(((const uint8_t *)snap) + 4u, sizeof(*snap) - 4u);
    if (visible && h != s_ov_hash) {
        s_ov_snap = *snap;
        s_ov_hash = h;
        rebuild_overlay();
    }
    if (visible && (!s_ov_was_visible || prompt_event)) {
        const bool was_off = screen_pwr_is_off();
        s_ov_woke_from_off = was_off;
        screen_pwr_set_on(true);
        if (was_off && s_ov_hash != 0u) {
            rebuild_overlay(); // 显示“已自动亮屏”
        }
    }
    s_ov_was_visible = visible;
    if (!visible) {
        s_ov_woke_from_off = false;
    }
    lv_obj_set_hidden(s_ov_root, !visible);
}

bool desk_med_overlay_is_visible(void)
{
    return s_ov_created && s_ov_root != NULL && !lv_obj_is_hidden(s_ov_root);
}
