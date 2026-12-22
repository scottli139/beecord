// Beecord 2.16 小组件页实现（desk_widgets.c；W1 P3 T3.1）。
// 仅显示已交付的吃药打卡通栏卡；三种空态与下一次推算口径同原型 medWidgetCard()。
#include "desk_widgets.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_med.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "theme.h"
#include "med_model.h"

static lv_obj_t *s_head_meta;
static lv_obj_t *s_card;
static lv_obj_t *s_icon;
static lv_obj_t *s_title;
static lv_obj_t *s_arrow;
static lv_obj_t *s_foot;
static lv_obj_t *s_state;
static lv_obj_t *s_meta;
static lv_obj_t *s_desc;
static uint32_t s_hash;
static bool s_created;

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

static void card_clicked(lv_event_t *e)
{
    (void)e;
    desk_shell_navigate(DESK_PAGE_MED);
}

void desk_widgets_create(lv_obj_t *page)
{
    lv_obj_t *meta = desk_page_head_create(page, "小组件", NULL);
    s_head_meta = meta;
    // 页头右侧保留与其它页面一致的“电量 · BLE”区位由 shell 渲染时统一不更新；
    // 小组件页参照原型无 meta，这里隐藏空 label 不占空间。
    lv_obj_set_hidden(meta, true);

    lv_obj_t *card = lv_obj_create(page);
    s_card = card;
    lv_obj_set_size(card, LV_PCT(100), DESK_WIDGET_CARD_MIN_H);
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_style_pad_row(card, 0, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_clickable(card, true);
    lv_obj_add_event_cb(card, card_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *head = lv_obj_create(card);
    lv_obj_set_size(head, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(head, 0, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_style_pad_column(head, 8, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(head, false);
    lv_obj_set_clickable(head, false);
    lv_obj_t *ic = desk_icon_create(head, DESK_ICON_PILL, 22, D_ACTION);
    s_icon = ic;
    lv_obj_t *title = lv_label_create(head);
    s_title = title;
    ui_theme_apply_text(title, FONT_BODY_STRONG, D_TEXT);
    lv_label_set_text(title, "吃药打卡");
    lv_obj_t *arrow = lv_label_create(head);
    s_arrow = arrow;
    ui_theme_apply_text(arrow, FONT_SUBTITLE, D_TEXT2);
    lv_label_set_text(arrow, "›");
    lv_obj_set_style_margin_left(arrow, 0, 0);
    lv_obj_set_width(arrow, 0);
    lv_obj_set_flex_grow(arrow, 1);
    lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *state_row = lv_obj_create(card);
    lv_obj_set_size(state_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(state_row, 0, 0);
    lv_obj_set_style_border_width(state_row, 0, 0);
    lv_obj_set_style_pad_all(state_row, 0, 0);
    lv_obj_set_style_pad_column(state_row, 8, 0);
    lv_obj_set_style_margin_top(state_row, 8, 0);
    lv_obj_set_flex_flow(state_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_END);
    lv_obj_set_scrollable(state_row, false);
    lv_obj_set_clickable(state_row, false);
    s_state = lv_label_create(state_row);
    ui_theme_apply_text(s_state, FONT_TITLE, D_TEXT);
    lv_label_set_text(s_state, "");
    s_meta = lv_label_create(state_row);
    ui_theme_apply_text(s_meta, FONT_MED_PLAN, D_TEXT2);
    lv_label_set_text(s_meta, "");
    lv_obj_set_style_margin_bottom(s_meta, 1, 0);

    s_desc = lv_label_create(card);
    ui_theme_apply_text(s_desc, FONT_MED_PLAN, D_TEXT2);
    lv_label_set_long_mode(s_desc, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_desc, LV_PCT(100));
    lv_obj_set_style_text_line_space(s_desc, 4, 0);
    lv_obj_set_style_margin_top(s_desc, 9, 0);
    lv_label_set_text(s_desc, "");

    lv_obj_t *foot = lv_label_create(page);
    s_foot = foot;
    ui_theme_apply_text(foot, FONT_CAPTION, D_TEXT2);
    lv_obj_set_width(foot, LV_PCT(100));
    lv_obj_set_style_text_align(foot, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(foot, 12, 0);
    lv_label_set_text(foot, "录音优先 · 录音中提醒仅显示，不播放提示音");
    s_created = true;
}

void desk_widgets_apply_theme(void)
{
    if (s_card == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    desk_page_head_apply_theme(lv_obj_get_parent(s_head_meta));
    lv_obj_set_style_bg_color(s_card, D_CARD, 0);
    lv_obj_set_style_border_color(s_card, D_LINE, 0);
    lv_obj_set_style_border_width(s_card, D_CARD_BORDER ? 1 : 0, 0);
    desk_icon_recolor(s_icon, D_ACTION);
    ui_theme_apply_text(s_title, modern ? FONT_TITLE : FONT_BODY_STRONG, D_TEXT);
    ui_theme_apply_text(s_arrow, FONT_SUBTITLE, D_TEXT2);
    ui_theme_apply_text(s_state, modern ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);
    ui_theme_apply_text(s_meta, modern ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN, D_TEXT2);
    ui_theme_apply_text(s_desc, modern ? FONT_MED_PLAN_LARGE : FONT_MED_PLAN, D_TEXT2);
    ui_theme_apply_text(s_foot, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    s_hash = 0u;
    desk_widgets_render(desk_shell_med_snapshot());
}

void desk_widgets_render(const med_snapshot_t *snap)
{
    if (!s_created || snap == NULL) {
        return;
    }
    const uint32_t h = fnv1a_bytes(((const uint8_t *)snap) + 4u, sizeof(*snap) - 4u);
    if (h == s_hash) {
        return;
    }
    s_hash = h;

    char state[64];
    char meta[96];
    char desc[160];
    state[0] = meta[0] = desc[0] = '\0';

    uint8_t visible = 0;
    uint8_t missed = 0;
    const uint8_t handled = desk_med_handled_slots(snap, &visible, &missed);

    if (snap->has_plan == 0u || snap->slot_count == 0u) {
        strcpy(state, "还没有用药计划");
        strcpy(meta, "请在 Studio 中设置");
        strcpy(desc, "连接 Studio 后会自动同步计划");
    } else if (visible == 0u) {
        char nx[80];
        strcpy(state, "今日没有安排");
        strcpy(meta, "今天不提醒");
        if (desk_med_next_occurrence(snap, nx, sizeof(nx))) {
            snprintf(desc, sizeof(desc), "下一次：%s", nx);
        } else {
            strcpy(desc, "暂无后续安排");
        }
    } else {
        const med_snapshot_slot_t *cur = NULL;
        const int ps = desk_med_prompt_slot(snap);
        if (ps >= 0 && (uint8_t)ps < snap->slot_count &&
            desk_med_slot_visible(&snap->slots[ps])) {
            cur = &snap->slots[ps];
        }
        for (uint8_t i = 0; cur == NULL && i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            const med_snapshot_slot_t *s = &snap->slots[i];
            if (!desk_med_slot_visible(s) || s->active_today == 0u) {
                continue;
            }
            if (s->agg == MED_AGG_PENDING || s->agg == MED_AGG_PARTIAL ||
                s->agg == MED_AGG_SNOOZED) {
                cur = s;
            }
        }
        for (uint8_t i = 0; cur == NULL && i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            const med_snapshot_slot_t *s = &snap->slots[i];
            if (desk_med_slot_visible(s) && s->agg == MED_AGG_UPCOMING) {
                cur = s;
            }
        }
        if (cur == NULL) {
            strcpy(state, "今日已处理");
            snprintf(meta, sizeof(meta), "%u/%u 时段", (unsigned)handled, (unsigned)visible);
            if (missed > 0u) {
                snprintf(desc, sizeof(desc), "含 %u 项错过", (unsigned)missed);
            } else {
                strcpy(desc, "明天继续按计划提醒");
            }
        } else {
            if (cur->agg == MED_AGG_SNOOZED) {
                strcpy(state, "已稍后 10 分钟");
            } else if (cur->agg == MED_AGG_UPCOMING) {
                snprintf(state, sizeof(state), "下一项 %s", cur->local_time);
            } else {
                snprintf(state, sizeof(state), "下一项 %s", cur->local_time);
            }
            snprintf(meta, sizeof(meta), "%s · %u 项", cur->label,
                     (unsigned)cur->item_count);
            size_t used = (size_t)snprintf(desc, sizeof(desc), "今日已处理 %u/%u 时段",
                                           (unsigned)handled, (unsigned)visible);
            if (missed > 0u) {
                used += (size_t)snprintf(desc + used, sizeof(desc) - used, " · 含 %u 项错过",
                                         (unsigned)missed);
            }
            if (snap->pending_sync_count > 0u) {
                (void)snprintf(desc + used, sizeof(desc) - used, " · %" PRIu32 " 条待同步",
                               snap->pending_sync_count);
            }
        }
    }
    if (!desk_med_time_ok(snap)) {
        strcpy(state, snap->time_suspect != 0u ? "时间异常" : "时间未确认");
        strcpy(meta, "提醒已暂停");
        strcpy(desc, "连接 Studio 重新对时后恢复计划");
    }
    lv_label_set_text(s_state, state);
    lv_label_set_text(s_meta, meta);
    lv_label_set_text(s_desc, desc);
}
