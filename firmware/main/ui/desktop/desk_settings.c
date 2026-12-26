// Beecord 2.16 桌面设置与关于页实现（desk_settings.c）。
#include "desk_settings.h"

#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#endif

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio/buzz_recorder.h"
#include "board.h"
#include "buzz_cmds.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "fw_version.h"
#include "sys/settings.h"
#include "theme.h"
#include "ui_toast.h"

#ifndef BOARD_MODEL_SHORT
#error "board_config.h 必须提供 BOARD_MODEL_SHORT（关于页/设置行展示）"
#endif

// ---------- 设置页 ----------

static lv_obj_t *s_head_meta;

typedef enum {
    ROW_APPEARANCE = 0,
    ROW_SCREEN_OFF,
    ROW_QUALITY,
    ROW_BEEP,
    ROW_BLE_MODE,
    ROW_FORMAT,
    ROW_TIME_STATUS,
    ROW_ABOUT,
    ROW_AUTO_ROTATE, // 追加在末尾以保持既有行枚举值不变
#ifdef BEECORD_HAS_PWR_WIDGET
    ROW_DIAG_EXPORT, // W2 诊断与导出（追加保持既有枚举值，视觉位于对时状态与关于之间）
#endif
    ROW_COUNT,
} setting_row_id_t;

static lv_obj_t *s_values[ROW_COUNT];
static lv_obj_t *s_labels[ROW_COUNT];
static lv_obj_t *s_rows[ROW_COUNT];

static void setting_row_clicked(lv_event_t *e)
{
    const setting_row_id_t row = (setting_row_id_t)(intptr_t)lv_event_get_user_data(e);
    switch (row) {
    case ROW_APPEARANCE:
        desk_shell_navigate(DESK_PAGE_APPEARANCE);
        break;
    case ROW_SCREEN_OFF:
        (void)buzz_cmds_cycle_setting(BUZZ_LOCAL_SETTING_SCREEN_OFF);
        break;
    case ROW_AUTO_ROTATE:
        (void)buzz_cmds_cycle_setting(BUZZ_LOCAL_SETTING_AUTO_ROTATE);
        break;
    case ROW_QUALITY:
        (void)buzz_cmds_cycle_setting(BUZZ_LOCAL_SETTING_QUALITY);
        break;
    case ROW_BEEP:
        (void)buzz_cmds_cycle_setting(BUZZ_LOCAL_SETTING_BEEP);
        break;
    case ROW_BLE_MODE:
        (void)buzz_cmds_cycle_setting(BUZZ_LOCAL_SETTING_BLE_MODE);
        break;
    case ROW_FORMAT: {
        const device_snapshot_t *snap = desk_shell_device_snapshot();
        const bool busy = buzz_recorder_state() != BUZZ_REC_STATE_IDLE ||
                          snap->transfer_state != DEVICE_TRANSFER_IDLE;
        if (busy) {
            ui_toast_show("录音或同步中，暂不可格式化", true);
            return;
        }
        if (snap->storage_state != DEVICE_STORAGE_MOUNTED) {
            ui_toast_show("无可用存储卡，无法格式化", true);
            return;
        }
        desk_overlay_show_manual_format();
        break;
    }
    case ROW_ABOUT:
        desk_shell_navigate(DESK_PAGE_ABOUT);
        break;
#ifdef BEECORD_HAS_PWR_WIDGET
    case ROW_DIAG_EXPORT:
        desk_pwr_open_export(true);
        break;
#endif
    default:
        break;
    }
}

static lv_obj_t *setting_row_create(lv_obj_t *parent, setting_row_id_t id, const char *name,
                                    bool clickable)
{
    lv_obj_t *row = lv_obj_create(parent);
    s_rows[id] = row;
    lv_obj_set_size(row, LV_PCT(100), desk_theme_setting_row_height());
    lv_obj_set_style_bg_color(row, D_CARD, 0);
    lv_obj_set_style_radius(row, 11, 0); // 原型 .setting-row r11
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_hor(row, 13, 0);
    lv_obj_set_style_pad_ver(row, 0, 0);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_clickable(row, false);
    if (clickable) {
        lv_obj_set_clickable(row, true);
        lv_obj_add_event_cb(row, setting_row_clicked, LV_EVENT_CLICKED,
                            (void *)(intptr_t)id);
    }
    lv_obj_t *label = lv_label_create(row);
    s_labels[id] = label;
    ui_theme_apply_text(label, FONT_BODY, D_TEXT);
    lv_label_set_text(label, name);
    lv_obj_t *value = lv_label_create(row);
    s_values[id] = value;
    ui_theme_apply_text(value, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_width(value, 0);
    lv_obj_set_flex_grow(value, 1);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
    return row;
}

void desk_settings_create(lv_obj_t *page)
{
    lv_obj_t *meta = desk_page_head_create(page, "设置", NULL);
    s_head_meta = meta;

    lv_obj_t *list = lv_obj_create(page);
    lv_obj_set_size(list, LV_PCT(100), 0);
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_bg_opa(list, 0, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, DESK_SETTING_ROW_GAP, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER); // 超出一屏纵向滚动（§4.5）
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    setting_row_create(list, ROW_APPEARANCE, "外观", true);
    setting_row_create(list, ROW_SCREEN_OFF, "熄屏时间", true);
    setting_row_create(list, ROW_AUTO_ROTATE, "自动旋转", true);
    if (!board_display_rotation_supported()) {
        lv_obj_set_hidden(s_rows[ROW_AUTO_ROTATE], true);
    }
    setting_row_create(list, ROW_QUALITY, "录音质量", true);
    setting_row_create(list, ROW_BEEP, "提示音", true);
    setting_row_create(list, ROW_BLE_MODE, "蓝牙模式", true);
    setting_row_create(list, ROW_FORMAT, "格式化存储卡", true);
    setting_row_create(list, ROW_TIME_STATUS, "对时状态", false);
#ifdef BEECORD_HAS_PWR_WIDGET
    setting_row_create(list, ROW_DIAG_EXPORT, "诊断与导出", true);
#endif
    setting_row_create(list, ROW_ABOUT, "关于", true);
}

void desk_settings_apply_theme(void)
{
    if (s_head_meta == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    desk_page_head_apply_theme(lv_obj_get_parent(s_head_meta));
    for (uint8_t i = 0; i < (uint8_t)ROW_COUNT; i++) {
        lv_obj_t *row = s_rows[i];
        lv_obj_set_height(row, desk_theme_setting_row_height());
        lv_obj_set_style_bg_color(row, D_CARD, 0);
        lv_obj_set_style_border_color(row, D_LINE, 0);
        lv_obj_set_style_border_width(row, D_CARD_BORDER ? 1 : 0, 0);
        ui_theme_apply_text(s_labels[i], modern ? FONT_DESK_BODY : FONT_BODY, D_TEXT);
        ui_theme_apply_text(s_values[i], modern ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT2);
    }
    desk_settings_render(desk_shell_device_snapshot());
}

static void set_label_text_if(lv_obj_t *l, const char *s)
{
    if (l == NULL || s == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(l);
    if (cur == NULL || strcmp(cur, s) != 0) {
        lv_label_set_text(l, s);
    }
}

void desk_settings_render(const device_snapshot_t *snapshot)
{
    desk_page_head_set_meta(s_head_meta, snapshot);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s ›", desk_theme_label(desk_theme_current()));
    set_label_text_if(s_values[ROW_APPEARANCE], buf);
    if (snapshot->screen_off_s == 0u) {
        set_label_text_if(s_values[ROW_SCREEN_OFF], "永不 ›");
    } else {
        snprintf(buf, sizeof(buf), "%u 秒 ›", (unsigned)snapshot->screen_off_s);
        set_label_text_if(s_values[ROW_SCREEN_OFF], buf);
    }
    set_label_text_if(s_values[ROW_QUALITY],
                      snapshot->rec_quality == 0u ? "标准 44kbps ›" : "省空间 24kbps ›");
    set_label_text_if(s_values[ROW_BEEP], snapshot->beep_enabled ? "开 ›" : "关 ›");
    if (s_values[ROW_AUTO_ROTATE] != NULL) {
        set_label_text_if(s_values[ROW_AUTO_ROTATE],
                          settings_get_u8(SETTINGS_AUTO_ROTATE) != 0u ? "开 ›" : "关 ›");
    }
    set_label_text_if(s_values[ROW_BLE_MODE],
                      snapshot->ble_mode == BUZZ_BLE_MODE_ON_DEMAND ? "按需 ›" : "常开 ›");

    const bool busy = buzz_recorder_state() != BUZZ_REC_STATE_IDLE ||
                      snapshot->transfer_state != DEVICE_TRANSFER_IDLE;
    if (snapshot->storage_state != DEVICE_STORAGE_MOUNTED) {
        set_label_text_if(s_values[ROW_FORMAT], "无可用存储卡 ›");
    } else if (busy) {
        set_label_text_if(s_values[ROW_FORMAT], "任务完成后可操作 ›");
    } else {
        set_label_text_if(s_values[ROW_FORMAT], "全部数据将清除 ›");
    }

    if (snapshot->time_set_valid) {
        snprintf(buf, sizeof(buf), "自动 · %02u-%02u %02u:%02u",
                 (unsigned)snapshot->time_month, (unsigned)snapshot->time_day,
                 (unsigned)snapshot->time_hour, (unsigned)snapshot->time_minute);
        set_label_text_if(s_values[ROW_TIME_STATUS], buf);
    } else {
        set_label_text_if(s_values[ROW_TIME_STATUS], "本次启动未对时");
    }
    snprintf(buf, sizeof(buf), "Beecord · %s ›", BOARD_MODEL_SHORT);
#ifdef BEECORD_HAS_PWR_WIDGET
    if (s_values[ROW_DIAG_EXPORT] != NULL) {
        set_label_text_if(s_values[ROW_DIAG_EXPORT], "日志与故障数据 ›");
    }
#endif
    set_label_text_if(s_values[ROW_ABOUT], buf);
}

void desk_settings_debug_click(uint16_t index)
{
    // 调试下标 0..5 固定对应既有六行，6 对应自动旋转；与视觉插入位置解耦
    static const setting_row_id_t k_debug_map[] = {
        ROW_APPEARANCE, ROW_SCREEN_OFF, ROW_QUALITY, ROW_BEEP,
        ROW_BLE_MODE, ROW_FORMAT, ROW_AUTO_ROTATE,
#ifdef BEECORD_HAS_PWR_WIDGET
        ROW_DIAG_EXPORT,
#endif
    };
    if (index >= (uint16_t)(sizeof(k_debug_map) / sizeof(k_debug_map[0]))) {
        return;
    }
    const setting_row_id_t row = k_debug_map[index];
    if (s_rows[row] != NULL && !lv_obj_is_hidden(s_rows[row])) {
        lv_obj_send_event(s_rows[row], LV_EVENT_CLICKED, NULL);
    }
}

// ---------- 关于页 ----------

static lv_obj_t *s_about_head;
static lv_obj_t *s_about_body;
static lv_obj_t *s_about_back;
static lv_obj_t *s_about_back_icon;
static lv_obj_t *s_about_back_label;
static lv_obj_t *s_about_meta;
static lv_obj_t *s_about_hero;
static lv_obj_t *s_about_logo;
static lv_obj_t *s_about_hero_sub;
static lv_obj_t *s_about_rows;
static lv_obj_t *s_about_note;

static void about_back_clicked(lv_event_t *e)
{
    (void)e;
    desk_shell_navigate(DESK_PAGE_SETTINGS);
}

static void about_row_create(lv_obj_t *parent, const char *name, const char *value,
                             bool last)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), desk_theme_is_modern() ? 52 : DESK_ABOUT_ROW_MIN_H);
    lv_obj_set_style_bg_opa(row, 0, 0);
    lv_obj_set_style_border_width(row, last ? 0 : 1, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(row, D_LINE, 0);
    lv_obj_set_style_pad_hor(row, 13, 0);
    lv_obj_set_style_pad_ver(row, 0, 0);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_t *n = lv_label_create(row);
    ui_theme_apply_text(n, desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT2);
    lv_label_set_text(n, name);
    lv_obj_t *v = lv_label_create(row);
    ui_theme_apply_text(v, desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT);
    lv_obj_set_width(v, 245); // 原型 .about-row b max-width 245
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_label_set_text(v, value);
}

void desk_about_create(lv_obj_t *page)
{
    // 页头：返回设置 + 右侧"关于"
    lv_obj_t *head = lv_obj_create(page);
    s_about_head = head;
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
    s_about_back = back;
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
    lv_obj_add_event_cb(back, about_back_clicked, LV_EVENT_CLICKED, NULL);
    s_about_back_icon = desk_symbol_create(back, LV_SYMBOL_LEFT, &lv_font_montserrat_16, D_ACCENT);
    lv_obj_t *back_lab = lv_label_create(back);
    s_about_back_label = back_lab;
    ui_theme_apply_text(back_lab, FONT_CALLOUT, D_ACCENT);
    lv_label_set_text(back_lab, "设置");

    lv_obj_t *about_meta = lv_label_create(head);
    s_about_meta = about_meta;
    ui_theme_apply_text(about_meta, FONT_CAPTION, D_TEXT2);
    lv_obj_set_style_margin_top(about_meta, 5, 0);
    lv_label_set_text(about_meta, "关于");

    s_about_body = lv_obj_create(page);
    lv_obj_set_width(s_about_body, LV_PCT(100));
    lv_obj_set_height(s_about_body, 0);
    lv_obj_set_flex_grow(s_about_body, 1);
    lv_obj_set_style_bg_opa(s_about_body, 0, 0);
    lv_obj_set_style_border_width(s_about_body, 0, 0);
    lv_obj_set_style_pad_all(s_about_body, 0, 0);
    lv_obj_set_style_pad_row(s_about_body, 0, 0);
    lv_obj_set_flex_flow(s_about_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(s_about_body, true);
    lv_obj_set_scroll_dir(s_about_body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_about_body, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *hero = lv_obj_create(s_about_body);
    s_about_hero = hero;
    lv_obj_set_size(hero, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(hero, D_CARD, 0);
    lv_obj_set_style_radius(hero, 14, 0);
    lv_obj_set_style_border_width(hero, 0, 0);
    lv_obj_set_style_pad_all(hero, 18, 0);
    lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(hero, 5, 0);
    lv_obj_set_scrollable(hero, false);
    lv_obj_t *logo = lv_label_create(hero);
    s_about_logo = logo;
    ui_theme_apply_text(logo, FONT_BRAND, D_ACTION);
    lv_label_set_text(logo, "Beecord");
    lv_obj_t *hero_sub = lv_label_create(hero);
    s_about_hero_sub = hero_sub;
    ui_theme_apply_text(hero_sub, FONT_CAPTION, D_TEXT2);
    lv_obj_set_style_text_letter_space(hero_sub, 1, 0); // 原型 letter-spacing 1.2
    lv_label_set_text(hero_sub, "DESKTOP RECORDER");

    lv_obj_t *rows = lv_obj_create(s_about_body);
    s_about_rows = rows;
    lv_obj_set_size(rows, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(rows, 12, 0);
    lv_obj_set_style_bg_color(rows, D_CARD, 0);
    lv_obj_set_style_radius(rows, 14, 0);
    lv_obj_set_style_border_width(rows, 0, 0);
    lv_obj_set_style_pad_all(rows, 0, 0);
    lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(rows, 0, 0); // 默认主题 card 样式带 ~10px pad_row，必须显式清零
    lv_obj_set_scrollable(rows, false);
    about_row_create(rows, "目标板型", BOARD_NAME, false);
    char display[24];
    snprintf(display, sizeof(display), "%d × %d · AMOLED", BOARD_LCD_H_RES,
             BOARD_LCD_V_RES);
    about_row_create(rows, "显示", display, false);
    char fw[24];
    snprintf(fw, sizeof(fw), "FW %s", FW_VERSION);
    about_row_create(rows, "固件版本", fw, false);
    about_row_create(rows, "硬件信息", "-- · 待读取", true); // 未取得真实数据，不伪造

    lv_obj_t *note = lv_label_create(s_about_body);
    s_about_note = note;
    ui_theme_apply_text(note, FONT_TINY, D_TEXT2);
    lv_obj_set_width(note, LV_PCT(100));
    lv_obj_set_style_margin_top(note, 12, 0);
    lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(note, 4, 0);
    lv_label_set_text(note, "Beecord · 本地录音 · BuzzLink\n录音与转写数据由用户自行管理");
}

void desk_about_apply_theme(void)
{
    if (s_about_head == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_about_head, desk_theme_page_head_height());
    lv_obj_set_style_text_color(s_about_back_icon, D_ACCENT, 0);
    ui_theme_apply_text(s_about_back_label, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    ui_theme_apply_text(s_about_meta, modern ? FONT_CALLOUT : FONT_CAPTION, D_TEXT2);
    lv_obj_set_style_bg_color(s_about_hero, D_CARD, 0);
    lv_obj_set_style_border_color(s_about_hero, D_LINE, 0);
    lv_obj_set_style_border_width(s_about_hero, D_CARD_BORDER ? 1 : 0, 0);
    ui_theme_apply_text(s_about_logo, FONT_BRAND, D_ACTION);
    ui_theme_apply_text(s_about_hero_sub, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    lv_obj_set_style_bg_color(s_about_rows, D_CARD, 0);
    lv_obj_set_style_border_color(s_about_rows, D_LINE, 0);
    lv_obj_set_style_border_width(s_about_rows, D_CARD_BORDER ? 1 : 0, 0);
    const uint32_t count = lv_obj_get_child_count(s_about_rows);
    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *row = lv_obj_get_child(s_about_rows, i);
        lv_obj_set_height(row, modern ? 52 : DESK_ABOUT_ROW_MIN_H);
        lv_obj_set_style_border_color(row, D_LINE, 0);
        ui_theme_apply_text(lv_obj_get_child(row, 0), modern ? FONT_SUBTITLE : FONT_CALLOUT,
                            D_TEXT2);
        ui_theme_apply_text(lv_obj_get_child(row, 1), modern ? FONT_SUBTITLE : FONT_CALLOUT,
                            D_TEXT);
    }
    ui_theme_apply_text(s_about_note, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
}

void desk_about_render(const device_snapshot_t *snapshot)
{
    (void)snapshot; // 关于页内容静态（板型/显示/版本），无模型驱动项
}

#ifndef ESP_PLATFORM
lv_obj_t *desk_settings_sim_diag_row_obj(void)
{
#ifdef BEECORD_HAS_PWR_WIDGET
    return s_rows[ROW_DIAG_EXPORT];
#else
    return NULL;
#endif
}
#endif
