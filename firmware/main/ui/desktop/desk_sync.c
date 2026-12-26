// Beecord 2.16 桌面同步页实现（desk_sync.c）。
#include "desk_sync.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "buzz_ble.h"
#include "buzz_cmds.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "theme.h"
#include "ui_toast.h"

static lv_obj_t *s_head_meta;
static lv_obj_t *s_card;
static lv_obj_t *s_state_icon;
static lv_obj_t *s_grid;
static lv_obj_t *s_transfer;
static lv_obj_t *s_mini_cards[2];
static lv_obj_t *s_mini_labels[2];
static lv_obj_t *s_idle_icon;
static lv_obj_t *s_idle_title;
static lv_obj_t *s_idle_note;
static lv_obj_t *s_state_label;
static lv_obj_t *s_state_pill;
static lv_obj_t *s_description;
static lv_obj_t *s_toggle_btn;
static lv_obj_t *s_toggle_label;
static lv_obj_t *s_pending_value;
static lv_obj_t *s_time_value;
static lv_obj_t *s_transfer_active;   // 传输中内容容器
static lv_obj_t *s_transfer_idle;     // 空闲说明容器
static lv_obj_t *s_transfer_head;
static lv_obj_t *s_transfer_pct;
static lv_obj_t *s_transfer_file;
static lv_obj_t *s_transfer_bar;

static void ble_toggle_clicked(lv_event_t *e)
{
    (void)e;
    const device_snapshot_t *snap = desk_shell_device_snapshot();
    const bool enable = snap->ble_state == BUZZ_BLE_STATE_OFF ||
                        snap->ble_state == BUZZ_BLE_STATE_ERROR;
    if (buzz_cmds_set_ble(enable) != ESP_OK) {
        ui_toast_show("操作繁忙，请重试", true);
    }
}

static lv_obj_t *mini_card_create(lv_obj_t *parent, uint8_t index, const char *label,
                                    lv_obj_t **value_out)
{
    lv_obj_t *card = lv_obj_create(parent);
    s_mini_cards[index] = card;
    lv_obj_set_size(card, 0, DESK_SYNC_MINI_H);
    lv_obj_set_flex_grow(card, 1); // 等分（DESIGN §6 规则 13）
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_radius(card, 12, 0); // 原型 .sync-mini r12
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_pad_hor(card, 12, 0);
    lv_obj_set_style_pad_top(card, 9, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(card, 5, 0); // 原型 .sync-mini b margin-top 5
    lv_obj_set_scrollable(card, false);
    lv_obj_t *lab = lv_label_create(card);
    s_mini_labels[index] = lab;
    lv_label_set_text(lab, label);
    ui_theme_apply_text(lab, FONT_TINY, D_TEXT2);
    lv_obj_t *val = lv_label_create(card);
    ui_theme_apply_text(val, FONT_TITLE, D_TEXT);
    lv_label_set_text(val, "--");
    *value_out = val;
    return card;
}

void desk_sync_create(lv_obj_t *page)
{
    lv_obj_t *meta = desk_page_head_create(page, "同步", NULL);
    s_head_meta = meta;

    lv_obj_t *stack = lv_obj_create(page);
    lv_obj_set_size(stack, LV_PCT(100), 0);
    lv_obj_set_flex_grow(stack, 1);
    lv_obj_set_style_bg_opa(stack, 0, 0);
    lv_obj_set_style_border_width(stack, 0, 0);
    lv_obj_set_style_pad_all(stack, 0, 0);
    lv_obj_set_style_pad_row(stack, 10, 0); // 原型 .sync-stack gap 10
    lv_obj_set_flex_flow(stack, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(stack, false);

    // 状态卡
    lv_obj_t *card = lv_obj_create(stack);
    s_card = card;
    lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_set_style_pad_hor(card, 14, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(card, 0, 0);
    lv_obj_set_scrollable(card, false);

    lv_obj_t *state_row = lv_obj_create(card);
    lv_obj_set_size(state_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(state_row, 0, 0);
    lv_obj_set_style_border_width(state_row, 0, 0);
    lv_obj_set_style_pad_all(state_row, 0, 0);
    lv_obj_set_style_pad_column(state_row, 8, 0);
    lv_obj_set_flex_flow(state_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(state_row, false);
    s_state_icon = desk_symbol_create(state_row, LV_SYMBOL_REFRESH, &lv_font_montserrat_20, D_SYNC);
    s_state_label = lv_label_create(state_row);
    ui_theme_apply_text(s_state_label, FONT_TITLE, D_TEXT);
    lv_obj_t *state_spacer = lv_obj_create(state_row); // 原型 .state-pill margin-left auto
    lv_obj_set_size(state_spacer, 1, 1);
    lv_obj_set_flex_grow(state_spacer, 1);
    lv_obj_set_style_bg_opa(state_spacer, 0, 0);
    lv_obj_set_style_border_width(state_spacer, 0, 0);
    lv_obj_set_style_pad_all(state_spacer, 0, 0);
    lv_obj_set_scrollable(state_spacer, false);
    s_state_pill = lv_label_create(state_row);
    ui_theme_apply_text(s_state_pill, FONT_TINY, D_TEXT2);
    lv_obj_set_style_bg_color(s_state_pill, D_CARD2, 0);
    lv_obj_set_style_bg_opa(s_state_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_state_pill, 6, 0); // 原型 .state-pill r6
    lv_obj_set_style_pad_hor(s_state_pill, 7, 0);
    lv_obj_set_style_pad_ver(s_state_pill, 3, 0);
    lv_label_set_text(s_state_pill, "按需");

    s_description = lv_label_create(card);
    ui_theme_apply_text(s_description, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_width(s_description, LV_PCT(100));
    lv_obj_set_style_margin_top(s_description, 5, 0);
    lv_obj_set_style_min_height(s_description, 18, 0); // 原型 min-height 18
    lv_label_set_long_mode(s_description, LV_LABEL_LONG_WRAP);

    s_toggle_btn = lv_obj_create(card);
    lv_obj_set_size(s_toggle_btn, LV_PCT(100), desk_theme_sync_button_height());
    lv_obj_set_style_margin_top(s_toggle_btn, 8, 0);
    lv_obj_set_style_radius(s_toggle_btn, 11, 0); // 原型 .sync-button r11
    lv_obj_set_style_bg_color(s_toggle_btn, D_SYNC_ACTION, 0);
    lv_obj_set_style_border_width(s_toggle_btn, 0, 0);
    lv_obj_set_style_pad_all(s_toggle_btn, 0, 0);
    lv_obj_set_scrollable(s_toggle_btn, false);
    lv_obj_set_clickable(s_toggle_btn, true);
    lv_obj_add_event_cb(s_toggle_btn, ble_toggle_clicked, LV_EVENT_CLICKED, NULL);
    s_toggle_label = lv_label_create(s_toggle_btn);
    ui_theme_apply_text(s_toggle_label, FONT_BODY_STRONG, D_TEXT);
    lv_obj_center(s_toggle_label);

    // 小卡格
    lv_obj_t *grid = lv_obj_create(stack);
    s_grid = grid;
    lv_obj_set_size(grid, LV_PCT(100), DESK_SYNC_MINI_H);
    lv_obj_set_style_bg_opa(grid, 0, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_column(grid, 10, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW);
    lv_obj_set_scrollable(grid, false);
    mini_card_create(grid, 0, "待同步", &s_pending_value);
    mini_card_create(grid, 1, "上次对时", &s_time_value);

    // 传输卡
    lv_obj_t *transfer = lv_obj_create(stack);
    s_transfer = transfer;
    lv_obj_set_size(transfer, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(transfer, DESK_TRANSFER_MIN_H, 0);
    lv_obj_set_style_bg_color(transfer, D_CARD, 0);
    lv_obj_set_style_radius(transfer, 12, 0);
    lv_obj_set_style_border_width(transfer, 0, 0);
    lv_obj_set_style_pad_all(transfer, 11, 0);
    lv_obj_set_style_pad_hor(transfer, 13, 0);
    lv_obj_set_flex_flow(transfer, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(transfer, 0, 0);
    lv_obj_set_scrollable(transfer, false);

    s_transfer_idle = lv_obj_create(transfer);
    lv_obj_set_size(s_transfer_idle, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(s_transfer_idle, 0, 0);
    lv_obj_set_style_border_width(s_transfer_idle, 0, 0);
    lv_obj_set_style_pad_all(s_transfer_idle, 0, 0);
    lv_obj_set_flex_flow(s_transfer_idle, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_transfer_idle, 0, 0);
    lv_obj_set_scrollable(s_transfer_idle, false);
    lv_obj_t *idle_head = lv_obj_create(s_transfer_idle);
    lv_obj_set_size(idle_head, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(idle_head, 0, 0);
    lv_obj_set_style_border_width(idle_head, 0, 0);
    lv_obj_set_style_pad_all(idle_head, 0, 0);
    lv_obj_set_flex_flow(idle_head, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(idle_head, 0, 0);
    lv_obj_set_flex_align(idle_head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(idle_head, false);
    lv_obj_t *idle_title = lv_label_create(idle_head);
    s_idle_title = idle_title;
    ui_theme_apply_text(idle_title, FONT_CALLOUT, D_TEXT);
    lv_label_set_text(idle_title, "由 Beecord Studio 发起文件同步");
    s_idle_icon = desk_symbol_create(idle_head, LV_SYMBOL_OK, &lv_font_montserrat_20, D_TEXT2);
    lv_obj_t *idle_note = lv_label_create(s_transfer_idle);
    s_idle_note = idle_note;
    ui_theme_apply_text(idle_note, FONT_CAPTION, D_TEXT2);
    lv_obj_set_width(idle_note, LV_PCT(100));
    lv_obj_set_style_margin_top(idle_note, 7, 0);
    lv_label_set_long_mode(idle_note, LV_LABEL_LONG_WRAP);
    lv_label_set_text(idle_note, "连接后自动对时；同步完成后会更新录音状态。");

    s_transfer_active = lv_obj_create(transfer);
    lv_obj_set_size(s_transfer_active, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(s_transfer_active, 0, 0);
    lv_obj_set_style_border_width(s_transfer_active, 0, 0);
    lv_obj_set_style_pad_all(s_transfer_active, 0, 0);
    lv_obj_set_flex_flow(s_transfer_active, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_transfer_active, 0, 0);
    lv_obj_set_scrollable(s_transfer_active, false);
    lv_obj_t *active_head = lv_obj_create(s_transfer_active);
    lv_obj_set_size(active_head, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(active_head, 0, 0);
    lv_obj_set_style_border_width(active_head, 0, 0);
    lv_obj_set_style_pad_all(active_head, 0, 0);
    lv_obj_set_flex_flow(active_head, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(active_head, 0, 0);
    lv_obj_set_flex_align(active_head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(active_head, false);
    s_transfer_head = lv_label_create(active_head);
    ui_theme_apply_text(s_transfer_head, FONT_CALLOUT, D_TEXT);
    lv_obj_set_width(s_transfer_head, 0);
    lv_obj_set_flex_grow(s_transfer_head, 1);
    lv_label_set_long_mode(s_transfer_head, LV_LABEL_LONG_DOT);
    s_transfer_pct = lv_label_create(active_head);
    ui_theme_apply_text(s_transfer_pct, FONT_CALLOUT, D_SYNC);
    s_transfer_file = lv_label_create(s_transfer_active);
    ui_theme_apply_text(s_transfer_file, FONT_TINY, D_TEXT2);
    lv_obj_set_width(s_transfer_file, LV_PCT(100));
    lv_obj_set_style_margin_top(s_transfer_file, 6, 0);
    lv_label_set_long_mode(s_transfer_file, LV_LABEL_LONG_DOT);
    s_transfer_bar = lv_bar_create(s_transfer_active);
    lv_obj_set_size(s_transfer_bar, LV_PCT(100), 5); // 原型 .progress h5
    lv_obj_set_style_margin_top(s_transfer_bar, 10, 0);
    lv_obj_set_style_radius(s_transfer_bar, 3, 0);
    lv_bar_set_range(s_transfer_bar, 0, 100);
    lv_obj_set_style_bg_color(s_transfer_bar, D_CARD2, 0);
    lv_obj_set_style_bg_color(s_transfer_bar, D_SYNC, LV_PART_INDICATOR);
    lv_obj_set_hidden(s_transfer_active, true);
}

static void sync_card_style(lv_obj_t *card)
{
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_border_color(card, D_LINE, 0);
    lv_obj_set_style_border_width(card, D_CARD_BORDER ? 1 : 0, 0);
}

void desk_sync_apply_theme(void)
{
    if (s_card == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    desk_page_head_apply_theme(lv_obj_get_parent(s_head_meta));
    sync_card_style(s_card);
    sync_card_style(s_transfer);
    lv_obj_set_style_text_color(s_state_icon, D_SYNC, 0);
    ui_theme_apply_text(s_state_label, modern ? FONT_DESK_BODY_STRONG : FONT_TITLE, D_TEXT);
    ui_theme_apply_text(s_state_pill, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    lv_obj_set_style_bg_color(s_state_pill, D_CARD2, 0);
    ui_theme_apply_text(s_description, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_height(s_toggle_btn, desk_theme_sync_button_height());
    ui_theme_apply_text(s_toggle_label, modern ? FONT_SUBTITLE : FONT_BODY_STRONG, D_TEXT);
    for (uint8_t i = 0; i < 2; i++) {
        sync_card_style(s_mini_cards[i]);
        ui_theme_apply_text(s_mini_labels[i], modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
        ui_theme_apply_text(i == 0 ? s_pending_value : s_time_value, FONT_TITLE, D_TEXT);
    }
    ui_theme_apply_text(s_idle_title, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT);
    lv_obj_set_style_text_color(s_idle_icon, D_TEXT2, 0);
    ui_theme_apply_text(s_idle_note, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    ui_theme_apply_text(s_transfer_head, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT);
    ui_theme_apply_text(s_transfer_pct, modern ? FONT_BODY : FONT_CALLOUT, D_SYNC);
    ui_theme_apply_text(s_transfer_file, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    lv_obj_set_style_bg_color(s_transfer_bar, D_CARD2, 0);
    lv_obj_set_style_bg_color(s_transfer_bar, D_SYNC, LV_PART_INDICATOR);
    desk_sync_render(desk_shell_device_snapshot());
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

static void set_text_color_if(lv_obj_t *l, lv_color_t c)
{
    if (l != NULL && !lv_color_eq(lv_obj_get_style_text_color(l, 0), c)) {
        lv_obj_set_style_text_color(l, c, 0);
    }
}

static void set_bg_color_if(lv_obj_t *o, lv_color_t c)
{
    if (o != NULL && !lv_color_eq(lv_obj_get_style_bg_color(o, 0), c)) {
        lv_obj_set_style_bg_color(o, c, 0);
    }
}

static void set_hidden_if(lv_obj_t *o, bool hidden)
{
    if (o != NULL && lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

void desk_sync_render(const device_snapshot_t *snapshot)
{
    desk_page_head_set_meta(s_head_meta, snapshot);
    const bool on_demand = snapshot->ble_mode == BUZZ_BLE_MODE_ON_DEMAND;
    set_label_text_if(s_state_pill, on_demand ? "按需" : "常开");

    const bool transfer_active = snapshot->transfer_state != DEVICE_TRANSFER_IDLE;
    const bool waiting = snapshot->transfer_state == DEVICE_TRANSFER_WAIT_END;
    char buf[64];

    // 状态文案与按钮（原型 bleCopy 六态 + 启停过渡）
    const char *state;
    const char *desc;
    const char *button;
    bool button_off_style = false;
    bool button_disabled = false;
    switch (snapshot->ble_state) {
    case BUZZ_BLE_STATE_STARTING:
        state = "正在开启…";
        desc = "正在启动蓝牙协议栈";
        button = "正在开启…";
        button_disabled = true;
        button_off_style = true;
        break;
    case BUZZ_BLE_STATE_STOPPING:
        state = "正在关闭…";
        desc = "正在断开并关闭蓝牙协议栈";
        button = "正在关闭…";
        button_disabled = true;
        button_off_style = true;
        break;
    case BUZZ_BLE_STATE_DISCOVERABLE:
        state = "等待 Mac 连接";
        snprintf(buf, sizeof(buf), "可连接窗口 · %u 秒后自动关闭",
                 (unsigned)snapshot->ble_window_remaining_s);
        desc = buf;
        button = "关闭蓝牙";
        break;
    case BUZZ_BLE_STATE_CONNECTED:
        if (waiting) {
            state = "等待完成确认";
            desc = "当前文件已入队，尚未标记已同步";
            button = "同步中，暂不可关";
            button_disabled = true;
            button_off_style = true;
        } else if (transfer_active) {
            state = "正在同步";
            desc = "连接与下载期间保持蓝牙开启";
            button = "同步中，暂不可关";
            button_disabled = true;
            button_off_style = true;
        } else {
            state = "已连接 Studio";
            desc = on_demand ? "自动对时完成 · 业务空闲后自动关闭" : "自动对时完成 · 常开模式";
            button = "关闭蓝牙";
        }
        break;
    case BUZZ_BLE_STATE_ERROR:
        state = "蓝牙开启失败";
        desc = "本地录音和设置不受影响，可重试开启";
        button = "重试开启";
        button_off_style = true;
        break;
    case BUZZ_BLE_STATE_OFF:
    default:
        state = "蓝牙已关闭";
        desc = on_demand ? "按需模式 · 开启后 60 秒内可用 Mac 连接" : "常开模式 · 开启后持续广播";
        button = "开启蓝牙";
        button_off_style = true;
        break;
    }
    set_label_text_if(s_state_label, state);
    set_label_text_if(s_description, desc);
    set_label_text_if(s_toggle_label, button);
    set_bg_color_if(s_toggle_btn,
                    button_off_style ? D_CARD2 : D_SYNC_ACTION);
    const lv_color_t button_text = button_disabled ? D_TEXT2
                                   : button_off_style ? D_TEXT : D_ON_DANGER;
    set_text_color_if(s_toggle_label, button_text);
    if (lv_obj_has_state(s_toggle_btn, LV_STATE_DISABLED) != button_disabled) {
        if (button_disabled) {
            lv_obj_add_state(s_toggle_btn, LV_STATE_DISABLED);
        } else {
            lv_obj_clear_state(s_toggle_btn, LV_STATE_DISABLED);
        }
    }

    // 小卡
    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED) {
        snprintf(buf, sizeof(buf), "%u 条", (unsigned)snapshot->pending_count);
        set_label_text_if(s_pending_value, buf);
    } else {
        set_label_text_if(s_pending_value, "--");
    }
    if (snapshot->time_set_valid) {
        snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)snapshot->time_hour,
                 (unsigned)snapshot->time_minute);
        set_label_text_if(s_time_value, buf);
    } else {
        set_label_text_if(s_time_value, "本次未对时");
    }

    // 传输卡：进度只表达设备可证实的当前文件入队比例（§4.4）
    set_hidden_if(s_transfer_active, !transfer_active);
    set_hidden_if(s_transfer_idle, transfer_active);
    if (transfer_active) {
        int32_t progress = 0;
        if (snapshot->total_chunks > 0u) {
            progress = (int32_t)((uint64_t)snapshot->sent_chunks * 100u /
                                 snapshot->total_chunks);
        } else if (waiting) {
            progress = 100;
        }
        set_label_text_if(s_transfer_head,
                          waiting ? "等待 Mac 完成确认" : "当前文件发送进度");
        snprintf(buf, sizeof(buf), "%" PRId32 "%%", progress);
        set_label_text_if(s_transfer_pct, buf);
        snprintf(buf, sizeof(buf), "%s · 等待 Mac 校验并确认", snapshot->transfer_id);
        set_label_text_if(s_transfer_file, buf);
        if (lv_bar_get_value(s_transfer_bar) != progress) {
            lv_bar_set_value(s_transfer_bar, progress, LV_ANIM_OFF);
        }
    }
}

void desk_sync_debug_click(void)
{
    if (s_toggle_btn != NULL) {
        lv_obj_send_event(s_toggle_btn, LV_EVENT_CLICKED, NULL);
    }
}
