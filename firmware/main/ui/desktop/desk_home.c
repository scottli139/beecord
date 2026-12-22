// Beecord 2.16 桌面主页实现（desk_home.c）。
#include "desk_home.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio/buzz_recorder.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "sys/rtc_pcf.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"
#include "ui_toast.h"

// ---------- 状态栏 ----------

static lv_obj_t *s_ble_dot;
static lv_obj_t *s_ble_label;
static lv_obj_t *s_pct_label;
static lv_obj_t *s_batt_fill;
static lv_obj_t *s_batt_shell;
static lv_obj_t *s_batt_nub;
static lv_obj_t *s_charge_icon;

// ---------- 时钟 ----------

static lv_obj_t *s_clock;
static lv_obj_t *s_time_label;
static lv_obj_t *s_date_label;

// ---------- 提示条 / 主按钮 / 状态卡 / 最近录音 ----------

static lv_obj_t *s_notice;
static lv_obj_t *s_notice_icon;
static lv_obj_t *s_notice_label;
static bool s_notice_danger;
static lv_obj_t *s_record_btn;
static lv_obj_t *s_record_icon_circle;
static lv_obj_t *s_record_icon;       // 墨黑麦克风（空闲）
static lv_obj_t *s_record_icon_white; // 白色麦克风（录音中红底）
static lv_obj_t *s_record_icon_gray;  // 灰色麦克风（无卡不可用）
static lv_obj_t *s_record_title;
static lv_obj_t *s_record_sub;
static lv_obj_t *s_record_arrow;
static lv_obj_t *s_stats;
static lv_obj_t *s_stat_cards[2];
static lv_obj_t *s_stat_labels[2];
static lv_obj_t *s_storage_value;
static lv_obj_t *s_pending_value;
static lv_obj_t *s_recent;
static lv_obj_t *s_recent_icon;
static lv_obj_t *s_recent_name;
static lv_obj_t *s_recent_meta;
static lv_obj_t *s_recent_state;

static void status_bar_create(lv_obj_t *page)
{
    lv_obj_t *bar = lv_obj_create(page);
    lv_obj_set_size(bar, LV_PCT(100), DESK_STATUSBAR_H);
    lv_obj_set_style_bg_opa(bar, 0, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, 4, 0); // 原型 .statusbar padding 0 4px
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 0, 0);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bar, false);

    // 左：BLE 点 7px + 状态文案
    lv_obj_t *ble = lv_obj_create(bar);
    lv_obj_set_size(ble, LV_SIZE_CONTENT, DESK_STATUSBAR_H);
    lv_obj_set_style_bg_opa(ble, 0, 0);
    lv_obj_set_style_border_width(ble, 0, 0);
    lv_obj_set_style_pad_all(ble, 0, 0);
    lv_obj_set_style_pad_column(ble, 6, 0); // 原型 .status-group gap 6
    lv_obj_set_flex_flow(ble, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ble, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(ble, false);
    s_ble_dot = lv_obj_create(ble);
    lv_obj_set_size(s_ble_dot, 7, 7); // 原型 .status-dot 7px
    lv_obj_set_style_radius(s_ble_dot, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_opa(s_ble_dot, 0, 0);
    lv_obj_set_style_border_color(s_ble_dot, D_TEXT2, 0);
    lv_obj_set_style_border_width(s_ble_dot, 2, 0); // 原型 1.5px 描边（取偶数宽）
    lv_obj_set_style_pad_all(s_ble_dot, 0, 0);
    s_ble_label = lv_label_create(ble);
    lv_label_set_text(s_ble_label, "BLE");
    ui_theme_apply_text(s_ble_label, FONT_CALLOUT, D_TEXT2);

    // 右：电量 % + 电池壳 21×11
    lv_obj_t *pwr = lv_obj_create(bar);
    lv_obj_set_size(pwr, LV_SIZE_CONTENT, DESK_STATUSBAR_H);
    lv_obj_set_style_bg_opa(pwr, 0, 0);
    lv_obj_set_style_border_width(pwr, 0, 0);
    lv_obj_set_style_pad_all(pwr, 0, 0);
    lv_obj_set_style_pad_column(pwr, 6, 0);
    lv_obj_set_flex_flow(pwr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pwr, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(pwr, false);
    s_pct_label = lv_label_create(pwr);
    lv_label_set_text(s_pct_label, "--%");
    ui_theme_apply_text(s_pct_label, FONT_CALLOUT, D_TEXT2);

    lv_obj_t *batt = lv_obj_create(pwr);
    lv_obj_set_size(batt, 25, 11); // 壳 21 + 极柱 2 + 间隙
    lv_obj_set_style_bg_opa(batt, 0, 0);
    lv_obj_set_style_border_width(batt, 0, 0);
    lv_obj_set_style_pad_all(batt, 0, 0);
    lv_obj_set_scrollable(batt, false);
    lv_obj_t *shell = lv_obj_create(batt);
    s_batt_shell = shell;
    lv_obj_set_size(shell, 21, 11); // 原型 .battery 21×11
    lv_obj_align(shell, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(shell, 3, 0);
    lv_obj_set_style_bg_opa(shell, 0, 0);
    lv_obj_set_style_border_color(shell, D_TEXT2, 0);
    lv_obj_set_style_border_width(shell, 2, 0); // 原型 1.5px
    lv_obj_set_style_pad_all(shell, 2, 0);
    s_batt_fill = lv_obj_create(shell);
    lv_obj_set_size(s_batt_fill, 0, 5); // 内腔 21-2*2-2*2=13×5
    lv_obj_align(s_batt_fill, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(s_batt_fill, 1, 0);
    lv_obj_set_style_bg_color(s_batt_fill, D_SUCCESS, 0);
    lv_obj_set_style_border_width(s_batt_fill, 0, 0);
    lv_obj_set_style_pad_all(s_batt_fill, 0, 0);
    lv_obj_t *nub = lv_obj_create(batt);
    s_batt_nub = nub;
    lv_obj_set_size(nub, 2, 4); // 原型 .battery:after 2×4
    lv_obj_align(nub, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_set_style_radius(nub, 1, 0);
    lv_obj_set_style_bg_color(nub, D_TEXT2, 0);
    lv_obj_set_style_border_width(nub, 0, 0);
    lv_obj_set_style_pad_all(nub, 0, 0);
    s_charge_icon = desk_icon_create(pwr, DESK_ICON_CHARGE, 14, D_SUCCESS);
    lv_obj_set_hidden(s_charge_icon, true);
}

void desk_home_set_power(uint8_t pct, bool charging)
{
    lv_obj_set_hidden(s_charge_icon, !charging);
    if (pct == 0xFFu) {
        lv_label_set_text(s_pct_label, "--%");
        lv_obj_set_width(s_batt_fill, 0);
        return;
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    lv_label_set_text(s_pct_label, buf);
    lv_obj_set_width(s_batt_fill, (int32_t)((13u * pct) / 100u));
    lv_obj_set_style_bg_color(s_batt_fill, pct < 15u ? D_WARNING : D_SUCCESS,
                              0);
}

// ---------- 时钟 ----------

static const char *s_weekday_cn[] = { "周日", "周一", "周二", "周三",
                                      "周四", "周五", "周六" };

static void clock_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    rtc_datetime_t dt;
    bool valid = false;
    rtc_pcf_clock_snapshot(&dt, &valid);
    if (!valid) {
        lv_label_set_text(s_time_label, "--:--:--");
        lv_label_set_text(s_date_label, "未对时 · 连接 Studio 自动对时");
        return;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", (unsigned)dt.hour, (unsigned)dt.minute,
             (unsigned)dt.second);
    lv_label_set_text(s_time_label, buf);
    snprintf(buf, sizeof(buf), "%u月%u日 %s", (unsigned)dt.month,
             (unsigned)dt.day, s_weekday_cn[rtc_weekday(&dt)]);
    lv_label_set_text(s_date_label, buf);
}

// ---------- 录音主按钮 ----------

static void record_btn_clicked(lv_event_t *e)
{
    (void)e;
    if (buzz_recorder_state() != BUZZ_REC_STATE_IDLE) {
        desk_rec_show(true); // 录音中：回到会话页（查看/暂停/标记）
        return;
    }
    const device_snapshot_t *snap = desk_shell_device_snapshot();
    if (snap->storage_state != DEVICE_STORAGE_MOUNTED) {
        ui_toast_show(snap->storage_state == DEVICE_STORAGE_UNAVAILABLE
                          ? "无存储卡，无法开始录音"
                          : "请先检查存储卡",
                      true);
        return;
    }
    (void)ui_rec_request_toggle();
}

static void record_button_create(lv_obj_t *parent)
{
    s_record_btn = lv_obj_create(parent);
    lv_obj_set_size(s_record_btn, LV_PCT(100), desk_theme_record_button_height());
    lv_obj_set_style_radius(s_record_btn, 16, 0); // 原型 .record-button r16
    lv_obj_set_style_bg_color(s_record_btn, D_ACTION, 0);
    lv_obj_set_style_border_width(s_record_btn, 0, 0);
    lv_obj_set_style_pad_all(s_record_btn, 0, 0);
    lv_obj_set_style_pad_hor(s_record_btn, 18, 0);
    lv_obj_set_style_pad_column(s_record_btn, 12, 0);
    lv_obj_set_flex_flow(s_record_btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_record_btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_record_btn, false);
    lv_obj_set_clickable(s_record_btn, true);
    lv_obj_add_event_cb(s_record_btn, record_btn_clicked, LV_EVENT_CLICKED, NULL);

    s_record_icon_circle = lv_obj_create(s_record_btn);
    lv_obj_set_size(s_record_icon_circle, DESK_RECORD_ICON, DESK_RECORD_ICON);
    lv_obj_set_style_radius(s_record_icon_circle, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_color(s_record_icon_circle, D_ON_ACTION, 0);
    lv_obj_set_style_bg_opa(s_record_icon_circle, (lv_opa_t)31, 0); // rgba(16,16,20,.12)
    lv_obj_set_style_border_width(s_record_icon_circle, 0, 0);
    lv_obj_set_style_pad_all(s_record_icon_circle, 0, 0);
    lv_obj_set_scrollable(s_record_icon_circle, false);
    lv_obj_set_clickable(s_record_icon_circle, false);
    s_record_icon = desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22, D_ON_ACTION);
    lv_obj_center(s_record_icon);
    s_record_icon_white =
        desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22, D_TEXT);
    lv_obj_center(s_record_icon_white);
    lv_obj_set_hidden(s_record_icon_white, true);
    s_record_icon_gray = desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22,
                                          D_TEXT2);
    lv_obj_center(s_record_icon_gray);
    lv_obj_set_hidden(s_record_icon_gray, true);

    lv_obj_t *texts = lv_obj_create(s_record_btn);
    lv_obj_set_size(texts, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(texts, 1);
    lv_obj_set_style_bg_opa(texts, 0, 0);
    lv_obj_set_style_border_width(texts, 0, 0);
    lv_obj_set_style_pad_all(texts, 0, 0);
    lv_obj_set_style_pad_row(texts, 3, 0); // 原型 small margin-top 3
    lv_obj_set_flex_flow(texts, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(texts, false);
    lv_obj_set_clickable(texts, false);
    s_record_title = lv_label_create(texts);
    ui_theme_apply_text(s_record_title, FONT_PAGE_TITLE, D_ON_ACTION);
    lv_label_set_text(s_record_title, "开始录音");
    s_record_sub = lv_label_create(texts);
    ui_theme_apply_text(s_record_sub, FONT_CAPTION, D_ON_ACTION);
    lv_obj_set_style_text_opa(s_record_sub, (lv_opa_t)194, 0); // 原型 small opacity .76
    lv_label_set_text(s_record_sub, "轻点开始，或按录音键");

    s_record_arrow = lv_label_create(s_record_btn);
    ui_theme_apply_text(s_record_arrow, FONT_PAGE_TITLE, D_ON_ACTION);
    lv_label_set_text(s_record_arrow, "›");
}

// 主按钮三态：空闲（琥珀）/ 录音中（深红描边）/ 无卡不可用（灰）
static void record_button_render(const device_snapshot_t *snapshot)
{
    const buzz_rec_state_t rec = buzz_recorder_state();
    if (rec != BUZZ_REC_STATE_IDLE) {
        char dur[16];
        char title[32];
        ui_format_duration(buzz_recorder_elapsed_ms(), dur, sizeof(dur));
        snprintf(title, sizeof(title), "录音中 · %s", dur);
        lv_label_set_text(s_record_title, title);
        lv_label_set_text(s_record_sub, "返回录音页查看、暂停或标记");
        lv_obj_set_style_bg_color(s_record_btn, D_DANGER_BG, 0);
        lv_obj_set_style_border_color(s_record_btn, D_RECORDING, 0);
        lv_obj_set_style_border_width(s_record_btn, 1, 0);
        lv_obj_set_style_bg_color(s_record_icon_circle, D_RECORDING, 0);
        lv_obj_set_style_bg_opa(s_record_icon_circle, LV_OPA_COVER, 0);
        lv_obj_set_hidden(s_record_icon, true);
        lv_obj_set_hidden(s_record_icon_white, false);
        lv_obj_set_hidden(s_record_icon_gray, true);
        lv_obj_set_style_text_color(s_record_title, D_DANGER_TEXT, 0);
        lv_obj_set_style_text_color(s_record_sub, D_DANGER_TEXT, 0);
        lv_obj_set_style_text_color(s_record_arrow, D_DANGER_TEXT, 0);
        return;
    }
    const bool unavailable = snapshot->storage_state != DEVICE_STORAGE_MOUNTED;
    lv_label_set_text(s_record_title, "开始录音");
    lv_label_set_text(s_record_sub, unavailable ? "请先检查存储卡" : "轻点开始，或按录音键");
    lv_obj_set_style_bg_color(s_record_btn, unavailable ? D_CARD2 : D_ACTION,
                              0);
    lv_obj_set_style_border_width(s_record_btn, 0, 0);
    lv_obj_set_style_bg_opa(s_record_icon_circle, (lv_opa_t)31, 0);
    lv_obj_set_hidden(s_record_icon, unavailable);
    lv_obj_set_hidden(s_record_icon_white, true);
    lv_obj_set_hidden(s_record_icon_gray, !unavailable);
    const lv_color_t text = unavailable ? D_TEXT2 : D_ON_ACTION;
    lv_obj_set_style_text_color(s_record_title, text, 0);
    lv_obj_set_style_text_color(s_record_sub, text, 0);
    lv_obj_set_style_text_color(s_record_arrow, text, 0);
}

// ---------- 状态卡 / 最近录音 ----------

static lv_obj_t *stat_card_create(lv_obj_t *parent, uint8_t index, const char *label,
                                    lv_obj_t **value_out)
{
    lv_obj_t *card = lv_obj_create(parent);
    s_stat_cards[index] = card;
    lv_obj_set_size(card, 0, desk_theme_stat_height());
    lv_obj_set_flex_grow(card, 1); // 等分：宽 0 + flex_grow（DESIGN §6 规则 13）
    lv_obj_set_style_bg_color(card, D_CARD, 0);
    lv_obj_set_style_radius(card, 13, 0); // 原型 .stat r13
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_pad_hor(card, 13, 0);
    lv_obj_set_style_pad_top(card, 10, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(card, 5, 0); // 原型 .stat-value margin-top 5
    lv_obj_set_scrollable(card, false);
    lv_obj_t *lab = lv_label_create(card);
    s_stat_labels[index] = lab;
    lv_label_set_text(lab, label);
    ui_theme_apply_text(lab, FONT_CAPTION, D_TEXT2);
    lv_obj_t *val = lv_label_create(card);
    ui_theme_apply_text(val, FONT_TITLE, D_TEXT);
    lv_label_set_text(val, "--");
    *value_out = val;
    return card;
}

static void recent_create(lv_obj_t *parent)
{
    lv_obj_t *recent = lv_obj_create(parent);
    s_recent = recent;
    lv_obj_set_size(recent, LV_PCT(100), desk_theme_recent_height());
    lv_obj_set_style_bg_color(recent, D_CARD, 0);
    lv_obj_set_style_radius(recent, 13, 0);
    lv_obj_set_style_border_width(recent, 0, 0);
    lv_obj_set_style_pad_all(recent, 0, 0);
    lv_obj_set_style_pad_hor(recent, 13, 0);
    lv_obj_set_style_pad_ver(recent, 8, 0);
    lv_obj_set_style_pad_column(recent, 11, 0);
    lv_obj_set_flex_flow(recent, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(recent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(recent, false);

    s_recent_icon = desk_symbol_create(recent, LV_SYMBOL_LIST, &lv_font_montserrat_20, D_TEXT2);

    lv_obj_t *main = lv_obj_create(recent);
    lv_obj_set_size(main, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(main, 1);
    lv_obj_set_style_bg_opa(main, 0, 0);
    lv_obj_set_style_border_width(main, 0, 0);
    lv_obj_set_style_pad_all(main, 0, 0);
    lv_obj_set_style_pad_row(main, 4, 0); // 原型 .recent-main span margin-top 4
    lv_obj_set_flex_flow(main, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(main, false);
    s_recent_name = lv_label_create(main);
    ui_theme_apply_text(s_recent_name, FONT_CALLOUT, D_TEXT);
    lv_obj_set_width(s_recent_name, LV_PCT(100));
    lv_label_set_long_mode(s_recent_name, LV_LABEL_LONG_DOT);
    s_recent_meta = lv_label_create(main);
    ui_theme_apply_text(s_recent_meta, FONT_CAPTION, D_TEXT2);
    lv_obj_set_width(s_recent_meta, LV_PCT(100));
    lv_label_set_long_mode(s_recent_meta, LV_LABEL_LONG_DOT);

    s_recent_state = lv_label_create(recent);
    ui_theme_apply_text(s_recent_state, FONT_TINY, D_TEXT2);
}

// ---------- 提示条 ----------

static void notice_create(lv_obj_t *parent)
{
    s_notice = lv_obj_create(parent);
    lv_obj_set_size(s_notice, LV_PCT(100), desk_theme_notice_height());
    lv_obj_set_style_bg_color(s_notice, D_NOTICE_BG, 0);
    lv_obj_set_style_radius(s_notice, 10, 0); // 原型 .notice r10
    lv_obj_set_style_border_width(s_notice, 0, 0);
    lv_obj_set_style_pad_all(s_notice, 0, 0);
    lv_obj_set_style_pad_hor(s_notice, 11, 0);
    lv_obj_set_style_pad_column(s_notice, 8, 0);
    lv_obj_set_flex_flow(s_notice, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_notice, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_notice, false);
    s_notice_icon = desk_symbol_create(s_notice, LV_SYMBOL_WARNING, &lv_font_montserrat_16,
                                       D_NOTICE_TEXT);
    s_notice_label = lv_label_create(s_notice);
    ui_theme_apply_text(s_notice_label, FONT_CALLOUT, D_NOTICE_TEXT);
    lv_obj_set_hidden(s_notice, true);
}

// ---------- 构建与渲染 ----------

void desk_home_create(lv_obj_t *page)
{
    status_bar_create(page);

    lv_obj_t *content = lv_obj_create(page);
    lv_obj_set_size(content, LV_PCT(100), 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_bg_opa(content, 0, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_style_pad_row(content, DESK_HOME_GAP, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(content, false);

    // 时钟区保持 h84：上 10、时间/日期间距 10，以既有底部余量吸收下移。
    lv_obj_t *clock = lv_obj_create(content);
    s_clock = clock;
    lv_obj_set_size(clock, LV_PCT(100), desk_theme_clock_height());
    lv_obj_set_style_bg_opa(clock, 0, 0);
    lv_obj_set_style_border_width(clock, 0, 0);
    lv_obj_set_style_pad_all(clock, 0, 0);
    lv_obj_set_style_pad_top(clock, 10, 0);
    lv_obj_set_flex_flow(clock, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(clock, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(clock, 10, 0);
    lv_obj_set_scrollable(clock, false);
    s_time_label = lv_label_create(clock);
    ui_theme_apply_text(s_time_label, FONT_TIMER, D_TEXT);
    lv_label_set_text(s_time_label, "--:--:--");
    s_date_label = lv_label_create(clock);
    ui_theme_apply_text(s_date_label, FONT_BODY, D_TEXT2);
    lv_label_set_text(s_date_label, "未对时 · 连接 Studio 自动对时");

    notice_create(content);
    record_button_create(content);

    lv_obj_t *stats = lv_obj_create(content);
    s_stats = stats;
    lv_obj_set_size(stats, LV_PCT(100), desk_theme_stat_height());
    lv_obj_set_style_bg_opa(stats, 0, 0);
    lv_obj_set_style_border_width(stats, 0, 0);
    lv_obj_set_style_pad_all(stats, 0, 0);
    lv_obj_set_style_pad_column(stats, 10, 0);
    lv_obj_set_flex_flow(stats, LV_FLEX_FLOW_ROW);
    lv_obj_set_scrollable(stats, false);
    stat_card_create(stats, 0, "存储", &s_storage_value);
    stat_card_create(stats, 1, "待同步", &s_pending_value);

    // 弹性空隙把最近录音压到底部（原型 .recent margin-top auto）
    lv_obj_t *spacer = lv_obj_create(content);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_set_style_bg_opa(spacer, 0, 0);
    lv_obj_set_style_border_width(spacer, 0, 0);
    lv_obj_set_style_pad_all(spacer, 0, 0);
    lv_obj_set_scrollable(spacer, false);

    recent_create(content);

    lv_timer_create(clock_timer_cb, 1000, NULL); // 时钟 1Hz 渲染
    clock_timer_cb(NULL); // 立即填充一次（不等首个 1s 周期）
}

static void home_card_style(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, D_CARD, 0);
    lv_obj_set_style_border_color(obj, D_LINE, 0);
    lv_obj_set_style_border_width(obj, D_CARD_BORDER ? 1 : 0, 0);
}

static void home_icons_update(void)
{
    if (s_charge_icon != NULL) {
        desk_icon_recolor(s_charge_icon, D_SUCCESS);
    }
    if (s_record_icon_circle == NULL) {
        return;
    }
    if (s_record_icon == NULL) {
        s_record_icon = desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22, D_ON_ACTION);
    } else {
        desk_icon_recolor(s_record_icon, D_ON_ACTION);
    }
    if (s_record_icon_white == NULL) {
        s_record_icon_white = desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22, D_ON_DANGER);
    } else {
        desk_icon_recolor(s_record_icon_white, D_ON_DANGER);
    }
    if (s_record_icon_gray == NULL) {
        s_record_icon_gray = desk_icon_create(s_record_icon_circle, DESK_ICON_MIC, 22, D_TEXT2);
    } else {
        desk_icon_recolor(s_record_icon_gray, D_TEXT2);
    }
    lv_obj_center(s_record_icon);
    lv_obj_center(s_record_icon_white);
    lv_obj_center(s_record_icon_gray);
}

void desk_home_apply_theme(void)
{
    if (s_time_label == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_clock, desk_theme_clock_height());
    lv_obj_set_style_pad_top(s_clock, modern ? 4 : 10, 0);
    lv_obj_set_style_pad_row(s_clock, modern ? 16 : 10, 0);
    ui_theme_apply_text(s_time_label, modern ? FONT_DISPLAY : FONT_TIMER, D_TEXT);
    ui_theme_apply_text(s_date_label, modern ? FONT_DESK_BODY : FONT_BODY, D_TEXT2);

    lv_obj_set_height(s_notice, desk_theme_notice_height());
    ui_theme_apply_text(s_notice_label, modern ? FONT_BODY : FONT_CALLOUT,
                        s_notice_danger ? D_DANGER_TEXT : D_NOTICE_TEXT);
    lv_obj_set_style_text_color(s_notice_icon, s_notice_danger ? D_DANGER_TEXT : D_NOTICE_TEXT, 0);

    lv_obj_set_height(s_record_btn, desk_theme_record_button_height());
    ui_theme_apply_text(s_record_title, FONT_PAGE_TITLE, D_ON_ACTION);
    ui_theme_apply_text(s_record_sub, modern ? FONT_BODY : FONT_CAPTION, D_ON_ACTION);
    ui_theme_apply_text(s_record_arrow, FONT_PAGE_TITLE, D_ON_ACTION);

    lv_obj_set_height(s_stats, desk_theme_stat_height());
    for (uint8_t i = 0; i < 2; i++) {
        lv_obj_set_height(s_stat_cards[i], desk_theme_stat_height());
        home_card_style(s_stat_cards[i]);
        ui_theme_apply_text(s_stat_labels[i], modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    }
    ui_theme_apply_text(s_storage_value, modern ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);
    ui_theme_apply_text(s_pending_value, modern ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);

    lv_obj_set_height(s_recent, desk_theme_recent_height());
    home_card_style(s_recent);
    lv_obj_set_style_text_color(s_recent_icon, D_TEXT2, 0);
    ui_theme_apply_text(s_recent_name, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT);
    ui_theme_apply_text(s_recent_meta, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    ui_theme_apply_text(s_ble_label, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
    ui_theme_apply_text(s_pct_label, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_style_border_color(s_batt_shell, D_TEXT2, 0);
    lv_obj_set_style_bg_color(s_batt_nub, D_TEXT2, 0);
    home_icons_update();

    desk_home_render(desk_shell_device_snapshot());
}

void desk_home_render(const device_snapshot_t *snapshot)
{
    // 提示条：低电优先于存储异常（原型 home() notice 分支）
    const uint8_t pct = desk_shell_power_pct();
    const bool low = pct != 0xFFu && pct < 15u;
    const bool storage_notice = snapshot->storage_state != DEVICE_STORAGE_MOUNTED;
    s_notice_danger = !low && storage_notice;
    if (low) {
        lv_label_set_text(s_notice_label, "电量偏低，请连接电源");
        lv_obj_set_style_bg_color(s_notice, D_NOTICE_BG, 0);
        lv_obj_set_style_text_color(s_notice_label, D_NOTICE_TEXT, 0);
        lv_obj_set_style_text_color(s_notice_icon, D_NOTICE_TEXT, 0);
        lv_obj_set_hidden(s_notice, false);
    } else if (storage_notice) {
        lv_label_set_text(s_notice_label,
                          snapshot->storage_state == DEVICE_STORAGE_UNAVAILABLE
                              ? "无存储卡，录音暂不可用"
                              : "存储卡需要检查，录音暂不可用");
        lv_obj_set_style_bg_color(s_notice, D_DANGER_BG, 0);
        lv_obj_set_style_text_color(s_notice_label, D_DANGER_TEXT, 0);
        lv_obj_set_style_text_color(s_notice_icon, D_DANGER_TEXT, 0);
        lv_obj_set_hidden(s_notice, false);
    } else {
        lv_obj_set_hidden(s_notice, true);
    }
    lv_obj_set_hidden(s_recent, desk_theme_is_modern() && (low || storage_notice));

    record_button_render(snapshot);

    // 存储卡：已挂载显可用百分比（四舍五入）；无卡/异常必须有文字（不只换色）
    char buf[24];
    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED &&
        snapshot->storage_total > 0u) {
        const uint64_t free_pct = snapshot->storage_free <= snapshot->storage_total
                                      ? (snapshot->storage_free * 100u +
                                         snapshot->storage_total / 2u) /
                                            snapshot->storage_total
                                      : 0u;
        snprintf(buf, sizeof(buf), "%" PRIu64 "%% 可用", free_pct);
        lv_obj_set_style_text_color(s_storage_value, D_TEXT, 0);
    } else {
        const char *text = "需检查";
        if (snapshot->storage_state == DEVICE_STORAGE_UNAVAILABLE) {
            text = "无存储卡";
        }
        snprintf(buf, sizeof(buf), "%s", text);
        lv_obj_set_style_text_color(s_storage_value, D_DANGER_TEXT, 0);
    }
    lv_label_set_text(s_storage_value, buf);

    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED) {
        snprintf(buf, sizeof(buf), "%u 条", (unsigned)snapshot->pending_count);
        lv_label_set_text(s_pending_value, buf);
    } else {
        lv_label_set_text(s_pending_value, "--");
    }

    // 最近录音
    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED && snapshot->file_count > 0u) {
        const device_file_t *file = &snapshot->files[0];
        lv_label_set_text(s_recent_name, file->id);
        char date[16];
        char dur[16];
        char meta[48];
        ui_format_duration(file->duration_ms, dur, sizeof(dur));
        if (ui_format_file_date(file->id, date, sizeof(date))) {
            snprintf(meta, sizeof(meta), "%s · %s", date, dur);
        } else {
            snprintf(meta, sizeof(meta), "%s", dur);
        }
        lv_label_set_text(s_recent_meta, meta);
        lv_label_set_text(s_recent_state, file->synced ? "✓ 已同步" : "待同步");
        const lv_font_t *state_font = desk_theme_is_modern()
                                          ? FONT_CALLOUT
                                          : (file->synced ? FONT_CALLOUT : FONT_TINY);
        ui_theme_apply_text(s_recent_state, state_font, file->synced ? D_SUCCESS : D_TEXT2);
    } else if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED) {
        lv_label_set_text(s_recent_name, "还没有录音");
        lv_label_set_text(s_recent_meta, "轻点上方按钮录下第一段");
        lv_label_set_text(s_recent_state, "");
    } else {
        lv_label_set_text(s_recent_name, "存储不可用");
        lv_label_set_text(s_recent_meta, "检查存储卡后可读取录音");
        lv_label_set_text(s_recent_state, "");
    }

    // 状态栏 BLE
    const bool filled = snapshot->ble_state == BUZZ_BLE_STATE_CONNECTED ||
                        snapshot->ble_state == BUZZ_BLE_STATE_DISCOVERABLE;
    const lv_color_t ble_color = snapshot->ble_state == BUZZ_BLE_STATE_CONNECTED
                                     ? D_SYNC
                                 : snapshot->ble_state == BUZZ_BLE_STATE_DISCOVERABLE
                                     ? D_WARNING
                                     : D_TEXT2;
    lv_label_set_text(s_ble_label, desk_ble_status_text(snapshot));
    lv_obj_set_style_bg_color(s_ble_dot, ble_color, 0);
    lv_obj_set_style_bg_opa(s_ble_dot, filled ? LV_OPA_COVER : 0, 0);
    lv_obj_set_style_border_color(s_ble_dot, ble_color, 0);
}
