// Beecord 2.16 桌面外观页实现（desk_appearance.c，P3）。
// 原型：prototype/desktop-2.16.html appearance / appearance-save-failed。
#include "desk_appearance.h"

#include <stdbool.h>

#include "buzz_cmds.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "theme.h"
#include "ui_toast.h"

typedef struct {
    desk_theme_id_t id;
    const char *name;
    const char *desc;
    uint32_t preview_bg;
    uint32_t preview_card;
} appearance_item_t;

#define APPEARANCE_THEME_COUNT 2u
static const appearance_item_t s_items[APPEARANCE_THEME_COUNT] = {
    { DESK_THEME_PORCELAIN, "暖瓷", "暖白底色 · 墨黑文字 · 琥珀主操作", 0xF7F7F8, 0xFFFFFF },
    { DESK_THEME_GRAPHITE, "石墨", "分层深灰 · 高亮文字 · 琥珀主操作", 0x141416, 0x242427 },
};

static lv_obj_t *s_head;
static lv_obj_t *s_back_icon;
static lv_obj_t *s_back_label;
static lv_obj_t *s_meta;
static lv_obj_t *s_cards[APPEARANCE_THEME_COUNT];
static lv_obj_t *s_previews[APPEARANCE_THEME_COUNT];
static lv_obj_t *s_names[APPEARANCE_THEME_COUNT];
static lv_obj_t *s_descs[APPEARANCE_THEME_COUNT];
static lv_obj_t *s_checks[APPEARANCE_THEME_COUNT];
static lv_obj_t *s_note;

static void appearance_back_clicked(lv_event_t *e)
{
    (void)e;
    desk_shell_navigate(DESK_PAGE_SETTINGS);
}

static void appearance_card_clicked(lv_event_t *e)
{
    const desk_theme_id_t id = (desk_theme_id_t)(intptr_t)lv_event_get_user_data(e);
    if (!desk_theme_set(id)) {
        return;
    }
    // NVS 写入交给 buzz_cmds 服务任务（LVGL 任务栈在 PSRAM，不能直接写 Flash）。
    if (buzz_cmds_set_theme((uint8_t)id) != ESP_OK) {
        ui_toast_show("已应用，保存失败，重启后可能恢复", true);
    }
}

static void preview_block_create(lv_obj_t *parent, uint32_t color, int32_t x, int32_t y,
                                 int32_t w, int32_t h, int32_t radius)
{
    lv_obj_t *block = lv_obj_create(parent);
    lv_obj_set_size(block, w, h);
    lv_obj_set_pos(block, x, y);
    lv_obj_set_style_bg_color(block, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(block, 0, 0);
    lv_obj_set_style_radius(block, radius, 0);
    lv_obj_set_style_pad_all(block, 0, 0);
    lv_obj_set_scrollable(block, false);
    lv_obj_set_clickable(block, false);
}

static void card_create(lv_obj_t *parent, uint8_t index)
{
    const appearance_item_t *item = &s_items[index];
    lv_obj_t *card = lv_obj_create(parent);
    s_cards[index] = card;
    lv_obj_set_size(card, LV_PCT(100), DESK_APPEARANCE_CARD_MIN_H);
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_radius(card, DESK_APPEARANCE_CARD_RADIUS, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_color(card, D_LINE, 0);
    lv_obj_set_style_pad_all(card, DESK_APPEARANCE_CARD_PAD, 0);
    lv_obj_set_style_pad_column(card, 14, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_clickable(card, true);
    lv_obj_add_event_cb(card, appearance_card_clicked, LV_EVENT_CLICKED,
                        (void *)(intptr_t)item->id);

    lv_obj_t *preview = lv_obj_create(card);
    s_previews[index] = preview;
    lv_obj_set_size(preview, DESK_APPEARANCE_PREVIEW_W, DESK_APPEARANCE_PREVIEW_H);
    lv_obj_set_style_bg_color(preview, lv_color_hex(item->preview_bg), 0);
    lv_obj_set_style_bg_opa(preview, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(preview, 1, 0);
    lv_obj_set_style_border_color(preview, D_LINE, 0);
    lv_obj_set_style_radius(preview, DESK_APPEARANCE_PREVIEW_RADIUS, 0);
    lv_obj_set_style_pad_all(preview, 0, 0);
    lv_obj_set_scrollable(preview, false);
    lv_obj_set_clickable(preview, false);
    // 原型 .appearance-preview：上方 12px 琥珀条 + 下方 28px 卡片块（固定预览色）。
    preview_block_create(preview, 0xF5A623, 7, 8, DESK_APPEARANCE_PREVIEW_W - 16, 12, 4);
    preview_block_create(preview, item->preview_card, 7, 28, DESK_APPEARANCE_PREVIEW_W - 16,
                         28, 6);

    lv_obj_t *copy = lv_obj_create(card);
    lv_obj_set_height(copy, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(copy, 1);
    lv_obj_set_style_bg_opa(copy, 0, 0);
    lv_obj_set_style_border_width(copy, 0, 0);
    lv_obj_set_style_pad_all(copy, 0, 0);
    lv_obj_set_style_pad_row(copy, 0, 0);
    lv_obj_set_flex_flow(copy, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(copy, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(copy, false);
    lv_obj_set_clickable(copy, false);

    lv_obj_t *name = lv_label_create(copy);
    s_names[index] = name;
    ui_theme_apply_text(name, FONT_DESK_BODY_STRONG, D_TEXT);
    lv_label_set_text(name, item->name);

    lv_obj_t *desc = lv_label_create(copy);
    s_descs[index] = desc;
    ui_theme_apply_text(desc, FONT_BODY, D_TEXT2);
    lv_obj_set_width(desc, LV_PCT(100));
    lv_label_set_long_mode(desc, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_margin_top(desc, 6, 0);
    lv_label_set_text(desc, item->desc);

    lv_obj_t *check = lv_label_create(card);
    s_checks[index] = check;
    lv_obj_set_size(check, DESK_APPEARANCE_CHECK_SIZE, DESK_APPEARANCE_CHECK_SIZE);
    lv_obj_set_style_text_font(check, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(check, D_ACCENT, 0);
    lv_obj_set_style_text_align(check, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(check, "");
}

void desk_appearance_create(lv_obj_t *page)
{
    // 页头：返回设置 + 右侧“即时预览”（与关于页同一布局规则）
    lv_obj_t *head = lv_obj_create(page);
    s_head = head;
    lv_obj_set_size(head, LV_PCT(100), DESK_PAGE_HEAD_H);
    lv_obj_set_style_bg_opa(head, 0, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_style_pad_left(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_right(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_top(head, DESK_PAGE_HEAD_INSET_Y, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(head, 0, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(head, false);

    lv_obj_t *back = lv_obj_create(head);
    lv_obj_set_size(back, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
    lv_obj_set_style_bg_opa(back, 0, 0);
    lv_obj_set_style_border_width(back, 0, 0);
    lv_obj_set_style_pad_all(back, 0, 0);
    lv_obj_set_style_pad_right(back, 8, 0);
    lv_obj_set_style_pad_column(back, 3, 0);
    lv_obj_set_flex_flow(back, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(back, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(back, false);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, appearance_back_clicked, LV_EVENT_CLICKED, NULL);
    s_back_icon = desk_symbol_create(back, LV_SYMBOL_LEFT, &lv_font_montserrat_16, D_ACCENT);
    s_back_label = lv_label_create(back);
    ui_theme_apply_text(s_back_label, FONT_SUBTITLE, D_ACCENT);
    lv_label_set_text(s_back_label, "设置");

    s_meta = lv_label_create(head);
    ui_theme_apply_text(s_meta, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_style_margin_top(s_meta, 5, 0);
    lv_label_set_text(s_meta, "即时预览");

    lv_obj_t *content = lv_obj_create(page);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_height(content, 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_bg_opa(content, 0, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_style_pad_row(content, DESK_APPEARANCE_CARD_GAP, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_OFF);

    for (uint8_t i = 0; i < APPEARANCE_THEME_COUNT; i++) {
        card_create(content, i);
    }

    s_note = lv_label_create(content);
    ui_theme_apply_text(s_note, FONT_BODY, D_TEXT2);
    lv_obj_set_width(s_note, LV_PCT(100));
    lv_obj_set_style_text_align(s_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(s_note, DESK_APPEARANCE_NOTE_GAP, 0);
    lv_label_set_text(s_note, "轻点立即应用并保存\n两套主题共用相同字号、布局与状态含义");
}

void desk_appearance_apply_theme(void)
{
    if (s_head == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_head, desk_theme_page_head_height());
    lv_obj_set_style_text_color(s_back_icon, D_ACCENT, 0);
    ui_theme_apply_text(s_back_label, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    ui_theme_apply_text(s_meta, modern ? FONT_CALLOUT : FONT_CAPTION, D_TEXT2);
    const desk_theme_id_t current = desk_theme_current();
    for (uint8_t i = 0; i < APPEARANCE_THEME_COUNT; i++) {
        const bool selected = current == s_items[i].id;
        lv_obj_set_style_bg_color(s_cards[i], D_CARD, 0);
        lv_obj_set_style_border_color(s_cards[i], selected ? D_ACCENT : D_LINE, 0);
        lv_obj_set_style_border_width(s_cards[i], 2, 0);
        lv_obj_set_style_border_color(s_previews[i], D_LINE, 0);
        ui_theme_apply_text(s_names[i], modern ? FONT_DESK_BODY_STRONG : FONT_BODY_STRONG,
                            D_TEXT);
        ui_theme_apply_text(s_descs[i], modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
        lv_obj_set_style_text_color(s_checks[i], D_ACCENT, 0);
        lv_label_set_text(s_checks[i], selected ? LV_SYMBOL_OK : "");
    }
    ui_theme_apply_text(s_note, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
}

void desk_appearance_debug_click(uint16_t index)
{
    if (index < (uint16_t)APPEARANCE_THEME_COUNT && s_cards[index] != NULL) {
        lv_obj_send_event(s_cards[index], LV_EVENT_CLICKED, NULL);
    }
}
