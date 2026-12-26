// Beecord 2.16 桌面主页实现（desk_home.c）——H1 视觉基线。
#include "desk_home.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio/buzz_recorder.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "ota_overlay.h"
#include "screen_pwr.h"
#include "sys/rtc_pcf.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"
#include "ui_toast.h"
#ifdef BEECORD_HAS_MED
#include "desk_med.h"
#endif

#define HOME_METER_BARS 20u
#define HOME_METER_STEP_MS 200u

// ---------- 状态栏 ----------

static lv_obj_t *s_ble_icon;
static lv_obj_t *s_ble_label;
static lv_obj_t *s_pct_label;
static lv_obj_t *s_batt_fill;
static lv_obj_t *s_batt_shell;
static lv_obj_t *s_batt_nub;
static lv_obj_t *s_charge_icon;
static uint32_t s_ble_color_rgb;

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
static lv_obj_t *s_record_icon;        // 墨黑麦克风（空闲）
static lv_obj_t *s_record_icon_white;  // 白麦克风（录音中红圆底）
static lv_obj_t *s_record_icon_pause;  // 暂停双竖线（暂停琥珀圆底）
static lv_obj_t *s_record_icon_gray;   // 灰色麦克风（无卡不可用）
static lv_obj_t *s_record_title;
static lv_obj_t *s_record_sub;
static lv_obj_t *s_meter;
static lv_obj_t *s_meter_bars[HOME_METER_BARS];
static lv_obj_t *s_record_arrow;
static uint8_t s_rec_style_state; // 0 空闲 1 无卡不可用 2 录音中 3 暂停；0xFF 待全量应用

static uint8_t s_bar_h[HOME_METER_BARS];
static uint8_t s_meter_hist[HOME_METER_BARS];
static uint8_t s_meter_head;
static uint32_t s_bar_color_rgb;
static uint32_t s_meter_last_ms;
static bool s_meter_primed;
static bool s_meter_sampled;

static lv_obj_t *s_stats;
static lv_obj_t *s_stat_cards[2];
static lv_obj_t *s_stat_labels[2];
static lv_obj_t *s_storage_value;
static lv_obj_t *s_pending_value;
static lv_obj_t *s_stat_badges[2];
static lv_obj_t *s_st0_sd;
static lv_obj_t *s_st0_alert;
static lv_obj_t *s_st1_sync_info;
static lv_obj_t *s_st1_sync_amber;
static lv_obj_t *s_st1_check;
static uint8_t s_stat_badge_kind[2]; // 0xFF 未应用
static lv_obj_t *s_storage_bar_track;
static lv_obj_t *s_storage_bar_fill;
static uint8_t s_storage_fill_pct;

static lv_obj_t *s_recent;
static lv_obj_t *s_recent_badge;
static lv_obj_t *s_recent_wave;
static lv_obj_t *s_recent_alert;
static lv_obj_t *s_recent_name;
static lv_obj_t *s_recent_meta;
static lv_obj_t *s_recent_pill;
static lv_obj_t *s_recent_state;
static uint8_t s_recent_pill_kind; // 0 无 1 已同步 2 待同步；0xFF 未应用

typedef struct {
    desk_icon_t icon;
    uint32_t rgb;
} home_icon_cache_t;

static home_icon_cache_t s_cache_ble;
static home_icon_cache_t s_cache_mic_idle;
static home_icon_cache_t s_cache_mic_rec;
static home_icon_cache_t s_cache_pause;
static home_icon_cache_t s_cache_mic_gray;
static home_icon_cache_t s_cache_st0_sd;
static home_icon_cache_t s_cache_st0_alert;
static home_icon_cache_t s_cache_st1_sync_info;
static home_icon_cache_t s_cache_st1_sync_amber;
static home_icon_cache_t s_cache_st1_check;
static home_icon_cache_t s_cache_wave;
static home_icon_cache_t s_cache_alert;
static home_icon_cache_t s_cache_charge;
static uint8_t s_last_power_pct = 0xFEu;

static uint32_t color_rgb(lv_color_t c)
{
    return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | (uint32_t)c.blue;
}

static void set_hidden(lv_obj_t *o, bool hidden)
{
    if (o != NULL && lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

static void set_text(lv_obj_t *l, const char *s)
{
    if (l != NULL && strcmp(lv_label_get_text(l), s) != 0) {
        lv_label_set_text(l, s);
    }
}

static void set_text_color_if(lv_obj_t *l, lv_color_t c)
{
    if (l != NULL && !lv_color_eq(lv_obj_get_style_text_color(l, 0), c)) {
        lv_obj_set_style_text_color(l, c, 0);
    }
}

static void update_canvas_icon(lv_obj_t *canvas, desk_icon_t icon, uint16_t size,
                               lv_color_t color, home_icon_cache_t *cache)
{
    const uint32_t rgb = color_rgb(color);
    if (canvas == NULL || (cache->icon == icon && cache->rgb == rgb)) {
        return;
    }
    desk_icon_update(canvas, icon, size, color);
    cache->icon = icon;
    cache->rgb = rgb;
}

static void plain_box(lv_obj_t *o)
{
    lv_obj_set_style_bg_opa(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
}

static void status_bar_create(lv_obj_t *page)
{
    lv_obj_t *bar = lv_obj_create(page);
    lv_obj_set_size(bar, LV_PCT(100), DESK_STATUSBAR_H);
    lv_obj_set_style_bg_opa(bar, 0, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, 4, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 0, 0);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bar, false);

    // 左：14px 线性蓝牙图标 + 状态文案（H1）
    lv_obj_t *ble = lv_obj_create(bar);
    lv_obj_set_size(ble, LV_SIZE_CONTENT, DESK_STATUSBAR_H);
    plain_box(ble);
    lv_obj_set_style_pad_column(ble, 4, 0);
    lv_obj_set_flex_flow(ble, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ble, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_ble_icon = desk_icon_create(ble, DESK_ICON_BT, 14, D_TEXT2);
    s_ble_label = lv_label_create(ble);
    lv_label_set_text(s_ble_label, "BLE");
    ui_theme_apply_text(s_ble_label, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_clickable(s_ble_label, false);

    // 右：电量 %（固定宽度右对齐防跳动）+ 电池壳
    lv_obj_t *pwr = lv_obj_create(bar);
    lv_obj_set_size(pwr, LV_SIZE_CONTENT, DESK_STATUSBAR_H);
    plain_box(pwr);
    lv_obj_set_style_pad_column(pwr, 6, 0);
    lv_obj_set_flex_flow(pwr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pwr, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_pct_label = lv_label_create(pwr);
    lv_label_set_text(s_pct_label, "--%");
    lv_obj_set_width(s_pct_label, 34);
    lv_obj_set_style_text_align(s_pct_label, LV_TEXT_ALIGN_RIGHT, 0);
    ui_theme_apply_text(s_pct_label, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_clickable(s_pct_label, false);

    lv_obj_t *batt = lv_obj_create(pwr);
    lv_obj_set_size(batt, 25, 11);
    plain_box(batt);
    lv_obj_t *shell = lv_obj_create(batt);
    s_batt_shell = shell;
    lv_obj_set_size(shell, 21, 11);
    lv_obj_align(shell, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(shell, 3, 0);
    lv_obj_set_style_bg_opa(shell, 0, 0);
    lv_obj_set_style_border_color(shell, D_TEXT2, 0);
    lv_obj_set_style_border_width(shell, 2, 0);
    lv_obj_set_style_pad_all(shell, 2, 0);
    lv_obj_set_clickable(shell, false);
    s_batt_fill = lv_obj_create(shell);
    lv_obj_set_size(s_batt_fill, 0, 5);
    lv_obj_align(s_batt_fill, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(s_batt_fill, 1, 0);
    lv_obj_set_style_bg_color(s_batt_fill, D_SUCCESS, 0);
    lv_obj_set_style_border_width(s_batt_fill, 0, 0);
    lv_obj_set_style_pad_all(s_batt_fill, 0, 0);
    lv_obj_set_clickable(s_batt_fill, false);
    lv_obj_t *nub = lv_obj_create(batt);
    s_batt_nub = nub;
    lv_obj_set_size(nub, 2, 4);
    lv_obj_align(nub, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_set_style_radius(nub, 1, 0);
    lv_obj_set_style_bg_color(nub, D_TEXT2, 0);
    lv_obj_set_style_border_width(nub, 0, 0);
    lv_obj_set_style_pad_all(nub, 0, 0);
    lv_obj_set_clickable(nub, false);
    s_charge_icon = desk_icon_create(pwr, DESK_ICON_CHARGE, 14, D_SUCCESS);
    lv_obj_set_hidden(s_charge_icon, true);
}

void desk_home_set_power(uint8_t pct, bool charging)
{
    set_hidden(s_charge_icon, !charging);
    if (s_last_power_pct == pct && pct != 0xFEu) {
        return;
    }
    s_last_power_pct = pct;
    if (pct == 0xFFu) {
        set_text(s_pct_label, "--%");
        lv_obj_set_width(s_batt_fill, 0);
        return;
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    set_text(s_pct_label, buf);
    lv_obj_set_width(s_batt_fill, (int32_t)((13u * pct) / 100u));
    lv_obj_set_style_bg_color(s_batt_fill, pct < 15u ? D_WARNING : D_SUCCESS, 0);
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
        set_text(s_time_label, "--:--:--");
        set_text(s_date_label, "未对时 · 连接 Studio 自动对时");
        return;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", (unsigned)dt.hour, (unsigned)dt.minute,
             (unsigned)dt.second);
    set_text(s_time_label, buf);
    snprintf(buf, sizeof(buf), "%u月%u日 %s", (unsigned)dt.month,
             (unsigned)dt.day, s_weekday_cn[rtc_weekday(&dt)]);
    set_text(s_date_label, buf);
}

// ---------- 录音主按钮与 H1 电平微柱 ----------

static void record_btn_clicked(lv_event_t *e)
{
    (void)e;
    if (buzz_recorder_state() != BUZZ_REC_STATE_IDLE) {
        desk_rec_show(true); // 录音/暂停中：回到会话页（查看/暂停/标记）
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

static lv_obj_t *center_icon(lv_obj_t *parent, desk_icon_t icon, uint16_t size,
                             lv_color_t color)
{
    lv_obj_t *c = desk_icon_create(parent, icon, size, color);
    if (c != NULL) {
        lv_obj_center(c);
    }
    return c;
}

static void meter_bars_create(lv_obj_t *parent)
{
    s_meter = lv_obj_create(parent);
    lv_obj_set_size(s_meter, 98, 20);
    plain_box(s_meter);

    for (uint8_t i = 0; i < HOME_METER_BARS; i++) {
        lv_obj_t *bar = lv_obj_create(s_meter);
        lv_obj_set_size(bar, 3, 3);
        lv_obj_set_pos(bar, (int32_t)(i * 5u), 17);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, D_RECORDING, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(bar, 0, 0);
        lv_obj_set_style_pad_all(bar, 0, 0);
        lv_obj_set_scrollable(bar, false);
        lv_obj_set_clickable(bar, false);
        s_meter_bars[i] = bar;
        s_bar_h[i] = 3;
    }
}

static void record_button_create(lv_obj_t *parent)
{
    s_record_btn = lv_obj_create(parent);
    lv_obj_set_size(s_record_btn, LV_PCT(100), desk_theme_record_button_height());
    lv_obj_set_style_radius(s_record_btn, 16, 0);
    lv_obj_set_style_border_width(s_record_btn, 1, 0); // H1 固定 1px 边，切态不跳宽度
    lv_obj_set_style_pad_all(s_record_btn, 0, 0);
    lv_obj_set_style_pad_hor(s_record_btn, 16, 0);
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
    lv_obj_set_style_bg_opa(s_record_icon_circle, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_record_icon_circle, 0, 0);
    lv_obj_set_style_pad_all(s_record_icon_circle, 0, 0);
    lv_obj_set_scrollable(s_record_icon_circle, false);
    lv_obj_set_clickable(s_record_icon_circle, false);

    s_record_icon = center_icon(s_record_icon_circle, DESK_ICON_MIC, 22, D_ON_ACTION);
    s_record_icon_white = center_icon(s_record_icon_circle, DESK_ICON_MIC, 22, D_ON_DANGER);
    s_record_icon_pause = center_icon(s_record_icon_circle, DESK_ICON_PAUSE, 22, D_ON_ACTION);
    s_record_icon_gray = center_icon(s_record_icon_circle, DESK_ICON_MIC, 22, D_TEXT2);
    lv_obj_set_hidden(s_record_icon_white, true);
    lv_obj_set_hidden(s_record_icon_pause, true);
    lv_obj_set_hidden(s_record_icon_gray, true);

    lv_obj_t *texts = lv_obj_create(s_record_btn);
    lv_obj_set_size(texts, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(texts, 1);
    plain_box(texts);
    lv_obj_set_style_pad_row(texts, 4, 0);
    lv_obj_set_flex_flow(texts, LV_FLEX_FLOW_COLUMN);
    s_record_title = lv_label_create(texts);
    lv_label_set_long_mode(s_record_title, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(s_record_title, LV_PCT(100));
    lv_obj_set_clickable(s_record_title, false);
    ui_theme_apply_text(s_record_title, FONT_PAGE_TITLE, D_ON_ACTION);
    lv_label_set_text(s_record_title, "开始录音");
    s_record_sub = lv_label_create(texts);
    lv_label_set_long_mode(s_record_sub, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(s_record_sub, LV_PCT(100));
    lv_obj_set_clickable(s_record_sub, false);
    ui_theme_apply_text(s_record_sub, FONT_CAPTION, D_ON_ACTION);
    lv_label_set_text(s_record_sub, "轻点开始，或按录音键");

    meter_bars_create(s_record_btn);
    lv_obj_set_hidden(s_meter, true);

    s_record_arrow = lv_label_create(s_record_btn);
    lv_obj_set_clickable(s_record_arrow, false);
    ui_theme_apply_text(s_record_arrow, FONT_PAGE_TITLE, D_ON_ACTION);
    lv_obj_set_style_margin_left(s_record_arrow, 8, 0); // HTML .h1-meter + .h1-rec-arrow
    lv_label_set_text(s_record_arrow, "›");
    s_rec_style_state = 0xFFu;
}

static void record_button_render(const device_snapshot_t *snapshot)
{
    const buzz_rec_state_t st = buzz_recorder_state();
    const bool unavailable = snapshot->storage_state != DEVICE_STORAGE_MOUNTED;
    uint8_t rstate;
    if (st == BUZZ_REC_STATE_RECORDING) {
        rstate = 2u;
    } else if (st == BUZZ_REC_STATE_PAUSED) {
        rstate = 3u;
    } else {
        rstate = unavailable ? 1u : 0u;
    }

    if (rstate != s_rec_style_state) {
        lv_color_t bg, pressed_bg, border, fg, circle_bg;
        lv_opa_t circle_opa = LV_OPA_COVER;
        lv_opa_t circle_pressed_opa = LV_OPA_COVER;
        if (rstate == 2u) {
            bg = D_DANGER_BG;
            pressed_bg = D_DANGER_CARD_PRESSED;
            border = D_RECORDING;
            fg = D_DANGER_TEXT;
            circle_bg = D_RECORDING;
        } else if (rstate == 3u) {
            bg = D_NOTICE_BG;
            pressed_bg = D_NOTICE_CARD_PRESSED;
            border = D_ACCENT;
            fg = D_NOTICE_TEXT;
            circle_bg = D_ACTION;
        } else if (rstate == 1u) {
            bg = D_CARD2;
            pressed_bg = D_CARD2;
            border = D_CARD2;
            fg = D_TEXT2;
            circle_bg = D_CARD;
        } else {
            bg = D_ACTION;
            pressed_bg = D_ACTION_PRESSED;
            border = D_ACTION;
            fg = D_ON_ACTION;
            circle_bg = D_ON_ACTION;
            circle_opa = (lv_opa_t)31;
            circle_pressed_opa = (lv_opa_t)51; // rgba(16,16,20,.2)
        }
        lv_obj_set_style_bg_color(s_record_btn, bg, 0);
        lv_obj_set_style_bg_color(s_record_btn, pressed_bg, LV_STATE_PRESSED);
        lv_obj_set_style_border_color(s_record_btn, border, 0);
        lv_obj_set_style_border_color(s_record_btn, pressed_bg, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(s_record_btn, 1, 0);
        lv_obj_set_style_bg_color(s_record_icon_circle, circle_bg, 0);
        lv_obj_set_style_bg_opa(s_record_icon_circle, circle_opa, 0);
        lv_obj_set_style_bg_opa(s_record_icon_circle, circle_pressed_opa, LV_STATE_PRESSED);

        set_hidden(s_record_icon, rstate != 0u);
        set_hidden(s_record_icon_gray, rstate != 1u);
        set_hidden(s_record_icon_white, rstate != 2u);
        set_hidden(s_record_icon_pause, rstate != 3u);

        lv_obj_set_style_text_color(s_record_title, fg, 0);
        lv_obj_set_style_text_color(s_record_sub, fg, 0);
        lv_obj_set_style_text_color(s_record_arrow, fg, 0);
        lv_obj_set_style_text_opa(s_record_title, LV_OPA_COVER, 0);
        lv_obj_set_style_text_opa(s_record_sub, LV_OPA_COVER, 0);
        lv_obj_set_style_text_opa(s_record_arrow, LV_OPA_COVER, 0);
        set_hidden(s_meter, rstate < 2u);
        s_rec_style_state = rstate;
    }

    if (rstate == 2u || rstate == 3u) {
        char dur[16];
        char title[32];
        ui_format_duration(buzz_recorder_elapsed_ms(), dur, sizeof(dur));
        snprintf(title, sizeof(title), rstate == 3u ? "已暂停 · %s" : "录音中 · %s", dur);
        set_text(s_record_title, title);
        set_text(s_record_sub, rstate == 3u ? "双击录音键继续" : "返回录音页查看、暂停或标记");
    } else {
        set_text(s_record_title, "开始录音");
        set_text(s_record_sub, rstate == 1u ? "请先检查存储卡" : "轻点开始，或按录音键");
    }
}

static uint8_t meter_height_for(uint8_t lvl)
{
    if (lvl > 24u) {
        lvl = 24u;
    }
    return (uint8_t)(3u + ((uint32_t)lvl * 17u) / 24u);
}

static bool home_meter_foreground(void)
{
    if (desk_shell_current() != DESK_PAGE_HOME || desk_rec_is_active() ||
        screen_pwr_is_off() || desk_overlay_is_blocking() ||
        ui_ota_overlay_is_visible() || ui_toast_is_visible()) {
        return false;
    }
#ifdef BEECORD_HAS_MED
    if (desk_med_overlay_is_visible()) {
        return false;
    }
#endif
    return true;
}

static void home_meter_apply_color(lv_color_t c)
{
    const uint32_t rgb = color_rgb(c);
    if (rgb == s_bar_color_rgb) {
        return;
    }
    for (uint8_t i = 0; i < HOME_METER_BARS; i++) {
        lv_obj_set_style_bg_color(s_meter_bars[i], c, 0);
    }
    s_bar_color_rgb = rgb;
}

// 由 desk_home_render（100ms model_timer 泵）调用，内部按 200ms 节流；不新建定时器/任务。
static void home_meter_update(buzz_rec_state_t st)
{
    const bool active = st == BUZZ_REC_STATE_RECORDING && home_meter_foreground();
    if (st != BUZZ_REC_STATE_RECORDING && st != BUZZ_REC_STATE_PAUSED) {
        s_meter_primed = false;
        s_meter_sampled = false;
        return;
    }

    if (!active) {
        // 暂停或不在前台：全部压平为 3px 灰线并停刷（幂等脏检查，后续 0 LVGL 调用）
        home_meter_apply_color(D_CONTROL_BORDER);
        for (uint8_t i = 0; i < HOME_METER_BARS; i++) {
            if (s_bar_h[i] != 3u) {
                lv_obj_set_pos(s_meter_bars[i], (int32_t)(i * 5u), 17);
                lv_obj_set_height(s_meter_bars[i], 3);
                s_bar_h[i] = 3;
            }
        }
        s_meter_primed = false;
        s_meter_sampled = false;
        s_meter_last_ms = lv_tick_get();
        return;
    }

    home_meter_apply_color(D_RECORDING);
    const uint32_t now = lv_tick_get();
    if (s_meter_sampled && (uint32_t)(now - s_meter_last_ms) < HOME_METER_STEP_MS) {
        return;
    }
    const uint8_t h = meter_height_for(buzz_recorder_level_peak());
    if (!s_meter_primed) {
        for (uint8_t i = 0; i < HOME_METER_BARS; i++) {
            s_meter_hist[i] = h;
        }
        s_meter_head = 0;
        s_meter_primed = true;
    } else {
        s_meter_hist[s_meter_head] = h;
        s_meter_head = (uint8_t)((s_meter_head + 1u) % HOME_METER_BARS);
    }
    for (uint8_t i = 0; i < HOME_METER_BARS; i++) {
        const uint8_t nh = s_meter_hist[(s_meter_head + i) % HOME_METER_BARS];
        if (nh != s_bar_h[i]) {
            lv_obj_set_pos(s_meter_bars[i], (int32_t)(i * 5u), (int32_t)(20u - nh));
            lv_obj_set_height(s_meter_bars[i], nh);
            s_bar_h[i] = nh;
        }
    }
    s_meter_last_ms = now;
    s_meter_sampled = true;
}

// ---------- 状态卡 / 最近录音 ----------

static lv_obj_t *stat_card_create(lv_obj_t *parent, uint8_t index, const char *label,
                                  lv_obj_t **value_out)
{
    lv_obj_t *card = lv_obj_create(parent);
    s_stat_cards[index] = card;
    lv_obj_set_size(card, 0, desk_theme_stat_height());
    lv_obj_set_flex_grow(card, 1);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_pad_hor(card, 12, 0);
    lv_obj_set_style_pad_top(card, 8, 0);
    lv_obj_set_style_pad_bottom(card, 8, 0);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_clickable(card, false);

    lv_obj_t *lab = lv_label_create(card);
    s_stat_labels[index] = lab;
    lv_label_set_text(lab, label);
    lv_obj_set_pos(lab, 0, 0);
    lv_obj_set_size(lab, 148, 16);
    lv_label_set_long_mode(lab, LV_LABEL_LONG_DOT);
    lv_obj_set_clickable(lab, false);
    ui_theme_apply_text(lab, FONT_CALLOUT, D_TEXT2);

    lv_obj_t *val = lv_label_create(card);
    lv_label_set_text(val, "--");
    lv_obj_set_pos(val, 0, 20);
    lv_obj_set_size(val, 148, 18);
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
    lv_obj_set_clickable(val, false);
    ui_theme_apply_text(val, FONT_DESK_BODY_STRONG, D_TEXT);
    *value_out = val;

    lv_obj_t *badge = lv_obj_create(card);
    lv_obj_set_size(badge, 28, 28);
    lv_obj_set_style_radius(badge, 10, 0);
    plain_box(badge);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, 0, 0);
    s_stat_badges[index] = badge;

    if (index == 0u) {
        s_st0_sd = center_icon(badge, DESK_ICON_SD, 16, D_INFO_TEXT);
        s_st0_alert = center_icon(badge, DESK_ICON_ALERT, 16, D_NOTICE_TEXT);
        lv_obj_set_hidden(s_st0_alert, true);

        lv_obj_t *track = lv_obj_create(card);
        s_storage_bar_track = track;
        lv_obj_set_size(track, LV_PCT(100), 4);
        lv_obj_set_style_radius(track, 2, 0);
        plain_box(track);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_align(track, LV_ALIGN_BOTTOM_LEFT, 0, 0);

        s_storage_bar_fill = lv_obj_create(track);
        lv_obj_set_size(s_storage_bar_fill, LV_PCT(38), LV_PCT(100));
        lv_obj_set_pos(s_storage_bar_fill, 0, 0);
        lv_obj_set_style_radius(s_storage_bar_fill, 2, 0);
        lv_obj_set_style_bg_color(s_storage_bar_fill, D_SYNC, 0);
        lv_obj_set_style_bg_opa(s_storage_bar_fill, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_storage_bar_fill, 0, 0);
        lv_obj_set_style_pad_all(s_storage_bar_fill, 0, 0);
        lv_obj_set_scrollable(s_storage_bar_fill, false);
        lv_obj_set_clickable(s_storage_bar_fill, false);
    } else {
        s_st1_sync_info = center_icon(badge, DESK_ICON_NAV_SYNC, 16, D_INFO_TEXT);
        s_st1_sync_amber = center_icon(badge, DESK_ICON_NAV_SYNC, 16, D_NOTICE_TEXT);
        s_st1_check = center_icon(badge, DESK_ICON_CHECK, 16, D_SUCCESS);
        lv_obj_set_hidden(s_st1_sync_amber, true);
        lv_obj_set_hidden(s_st1_check, true);
    }
    s_stat_badge_kind[index] = 0xFFu;
    return card;
}

static void recent_create(lv_obj_t *parent)
{
    lv_obj_t *recent = lv_obj_create(parent);
    s_recent = recent;
    lv_obj_set_size(recent, LV_PCT(100), desk_theme_recent_height());
    lv_obj_set_style_radius(recent, 14, 0);
    lv_obj_set_style_border_width(recent, D_CARD_BORDER ? 1 : 0, 0);
    lv_obj_set_style_pad_all(recent, 0, 0);
    lv_obj_set_style_pad_hor(recent, 12, 0);
    lv_obj_set_style_pad_ver(recent, 8, 0);
    lv_obj_set_style_pad_column(recent, 12, 0);
    lv_obj_set_flex_flow(recent, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(recent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(recent, false);
    lv_obj_set_clickable(recent, false);

    s_recent_badge = lv_obj_create(recent);
    lv_obj_set_size(s_recent_badge, 32, 32);
    lv_obj_set_style_radius(s_recent_badge, 10, 0);
    plain_box(s_recent_badge);
    lv_obj_set_style_bg_color(s_recent_badge, D_CARD2, 0);
    lv_obj_set_style_bg_opa(s_recent_badge, LV_OPA_COVER, 0);
    s_recent_wave = center_icon(s_recent_badge, DESK_ICON_WAVE, 18, D_TEXT2);
    s_recent_alert = center_icon(s_recent_badge, DESK_ICON_ALERT, 18, D_TEXT2);
    lv_obj_set_hidden(s_recent_alert, true);

    lv_obj_t *main = lv_obj_create(recent);
    lv_obj_set_size(main, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(main, 1);
    plain_box(main);
    lv_obj_set_style_pad_row(main, 4, 0);
    lv_obj_set_flex_flow(main, LV_FLEX_FLOW_COLUMN);
    s_recent_name = lv_label_create(main);
    ui_theme_apply_text(s_recent_name, FONT_SUBTITLE, D_TEXT);
    lv_obj_set_width(s_recent_name, LV_PCT(100));
    lv_label_set_long_mode(s_recent_name, LV_LABEL_LONG_DOT);
    lv_obj_set_clickable(s_recent_name, false);
    s_recent_meta = lv_label_create(main);
    ui_theme_apply_text(s_recent_meta, FONT_BODY, D_TEXT2);
    lv_obj_set_width(s_recent_meta, LV_PCT(100));
    lv_label_set_long_mode(s_recent_meta, LV_LABEL_LONG_DOT);
    lv_obj_set_clickable(s_recent_meta, false);

    s_recent_pill = lv_obj_create(recent);
    lv_obj_set_size(s_recent_pill, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_radius(s_recent_pill, UI_RADIUS_FULL, 0);
    plain_box(s_recent_pill);
    lv_obj_set_style_pad_hor(s_recent_pill, 8, 0);
    lv_obj_set_style_bg_opa(s_recent_pill, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(s_recent_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_recent_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_recent_state = lv_label_create(s_recent_pill);
    lv_obj_set_clickable(s_recent_state, false);
    ui_theme_apply_text(s_recent_state, FONT_CALLOUT, D_SUCCESS);
    lv_label_set_text(s_recent_state, "");
    s_recent_pill_kind = 0xFFu;
}

// ---------- 提示条 ----------

static void notice_create(lv_obj_t *parent)
{
    s_notice = lv_obj_create(parent);
    lv_obj_set_size(s_notice, LV_PCT(100), desk_theme_notice_height());
    lv_obj_set_style_bg_color(s_notice, D_NOTICE_BG, 0);
    lv_obj_set_style_radius(s_notice, 10, 0);
    lv_obj_set_style_border_width(s_notice, 0, 0);
    lv_obj_set_style_pad_all(s_notice, 0, 0);
    lv_obj_set_style_pad_hor(s_notice, 11, 0);
    lv_obj_set_style_pad_column(s_notice, 8, 0);
    lv_obj_set_flex_flow(s_notice, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_notice, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_notice, false);
    lv_obj_set_clickable(s_notice, false);
    s_notice_icon = desk_symbol_create(s_notice, LV_SYMBOL_WARNING, &lv_font_montserrat_16,
                                       D_NOTICE_TEXT);
    lv_obj_set_clickable(s_notice_icon, false);
    s_notice_label = lv_label_create(s_notice);
    lv_obj_set_clickable(s_notice_label, false);
    ui_theme_apply_text(s_notice_label, FONT_CALLOUT, D_NOTICE_TEXT);
    lv_obj_set_hidden(s_notice, true);
}

// ---------- 构建与渲染 ----------

void desk_home_create(lv_obj_t *page)
{
    memset(&s_cache_ble, 0xFF, sizeof(s_cache_ble));
    memset(&s_cache_mic_idle, 0xFF, sizeof(s_cache_mic_idle));
    memset(&s_cache_mic_rec, 0xFF, sizeof(s_cache_mic_rec));
    memset(&s_cache_pause, 0xFF, sizeof(s_cache_pause));
    memset(&s_cache_mic_gray, 0xFF, sizeof(s_cache_mic_gray));
    memset(&s_cache_st0_sd, 0xFF, sizeof(s_cache_st0_sd));
    memset(&s_cache_st0_alert, 0xFF, sizeof(s_cache_st0_alert));
    memset(&s_cache_st1_sync_info, 0xFF, sizeof(s_cache_st1_sync_info));
    memset(&s_cache_st1_sync_amber, 0xFF, sizeof(s_cache_st1_sync_amber));
    memset(&s_cache_st1_check, 0xFF, sizeof(s_cache_st1_check));
    memset(&s_cache_wave, 0xFF, sizeof(s_cache_wave));
    memset(&s_cache_alert, 0xFF, sizeof(s_cache_alert));
    memset(&s_cache_charge, 0xFF, sizeof(s_cache_charge));

    status_bar_create(page);

    lv_obj_t *content = lv_obj_create(page);
    lv_obj_set_size(content, LV_PCT(100), 0);
    lv_obj_set_flex_grow(content, 1);
    plain_box(content);
    // 用子项 margin_top 精确复现原型 gap:10px（1～2 卡外框几何与 margin-top:auto 等价，零溢出）
    lv_obj_set_style_pad_row(content, 0, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *clock = lv_obj_create(content);
    s_clock = clock;
    lv_obj_set_size(clock, LV_PCT(100), desk_theme_clock_height());
    plain_box(clock);
    lv_obj_set_style_pad_top(clock, 4, 0);
    lv_obj_set_style_margin_top(clock, 0, 0);
    lv_obj_set_flex_flow(clock, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(clock, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(clock, 16, 0);
    s_time_label = lv_label_create(clock);
    lv_obj_set_clickable(s_time_label, false);
    ui_theme_apply_text(s_time_label, FONT_DISPLAY, D_TEXT);
    lv_label_set_text(s_time_label, "--:--:--");
    s_date_label = lv_label_create(clock);
    lv_obj_set_clickable(s_date_label, false);
    ui_theme_apply_text(s_date_label, FONT_BODY, D_TEXT2);
    lv_label_set_text(s_date_label, "未对时 · 连接 Studio 自动对时");

    notice_create(content);
    record_button_create(content);

    lv_obj_t *stats = lv_obj_create(content);
    s_stats = stats;
    lv_obj_set_size(stats, LV_PCT(100), desk_theme_stat_height());
    plain_box(stats);
    lv_obj_set_style_pad_column(stats, 10, 0);
    lv_obj_set_flex_flow(stats, LV_FLEX_FLOW_ROW);
    stat_card_create(stats, 0, "存储", &s_storage_value);
    stat_card_create(stats, 1, "待同步", &s_pending_value);

    // 弹性空隙（基础高度 0，吃掉 margin-top:auto 对应的剩余空间）
    lv_obj_t *spacer = lv_obj_create(content);
    lv_obj_set_size(spacer, 1, 0);
    lv_obj_set_flex_grow(spacer, 1);
    plain_box(spacer);

    recent_create(content);

    // 子项 margin_top = 原型 gap:10px（content pad_row 恒为 0）
    lv_obj_set_style_margin_top(s_notice, 10, 0);
    lv_obj_set_style_margin_top(s_record_btn, 10, 0);
    lv_obj_set_style_margin_top(s_stats, 10, 0);
    lv_obj_set_style_margin_top(s_recent, 10, 0);

    s_last_power_pct = 0xFEu;
    lv_timer_create(clock_timer_cb, 1000, NULL);
    clock_timer_cb(NULL);
}

static void home_card_style(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, D_CARD, 0);
    lv_obj_set_style_border_color(obj, D_LINE, 0);
    lv_obj_set_style_border_width(obj, D_CARD_BORDER ? 1 : 0, 0);
}

static void home_icons_update(void)
{
    update_canvas_icon(s_charge_icon, DESK_ICON_CHARGE, 14, D_SUCCESS, &s_cache_charge);
    update_canvas_icon(s_record_icon, DESK_ICON_MIC, 22, D_ON_ACTION, &s_cache_mic_idle);
    update_canvas_icon(s_record_icon_white, DESK_ICON_MIC, 22, D_ON_DANGER, &s_cache_mic_rec);
    update_canvas_icon(s_record_icon_pause, DESK_ICON_PAUSE, 22, D_ON_ACTION, &s_cache_pause);
    update_canvas_icon(s_record_icon_gray, DESK_ICON_MIC, 22, D_TEXT2, &s_cache_mic_gray);
    update_canvas_icon(s_st0_sd, DESK_ICON_SD, 16, D_INFO_TEXT, &s_cache_st0_sd);
    update_canvas_icon(s_st0_alert, DESK_ICON_ALERT, 16, D_NOTICE_TEXT, &s_cache_st0_alert);
    update_canvas_icon(s_st1_sync_info, DESK_ICON_NAV_SYNC, 16, D_INFO_TEXT,
                       &s_cache_st1_sync_info);
    update_canvas_icon(s_st1_sync_amber, DESK_ICON_NAV_SYNC, 16, D_NOTICE_TEXT,
                       &s_cache_st1_sync_amber);
    update_canvas_icon(s_st1_check, DESK_ICON_CHECK, 16, D_SUCCESS, &s_cache_st1_check);
    update_canvas_icon(s_recent_wave, DESK_ICON_WAVE, 18, D_TEXT2, &s_cache_wave);
    update_canvas_icon(s_recent_alert, DESK_ICON_ALERT, 18, D_TEXT2, &s_cache_alert);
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
    ui_theme_apply_text(s_record_title, FONT_PAGE_TITLE, D_TEXT);
    ui_theme_apply_text(s_record_sub, FONT_CAPTION, D_TEXT);
    ui_theme_apply_text(s_record_arrow, FONT_PAGE_TITLE, D_TEXT);
    lv_obj_set_style_margin_left(s_record_arrow, 8, 0);
    s_rec_style_state = 0xFFu;

    lv_obj_set_height(s_stats, desk_theme_stat_height());
    for (uint8_t i = 0; i < 2; i++) {
        lv_obj_t *card = s_stat_cards[i];
        lv_obj_set_height(card, desk_theme_stat_height());
        lv_obj_set_style_radius(card, 14, 0);
        home_card_style(card);
        lv_obj_set_style_pad_hor(card, 12, 0);
        lv_obj_set_style_pad_top(card, 8, 0);
        lv_obj_set_style_pad_bottom(card, modern ? 8 : 4, 0);
        ui_theme_apply_text(s_stat_labels[i], FONT_CALLOUT, D_TEXT2);
        ui_theme_apply_text(i == 0u ? s_storage_value : s_pending_value,
                            FONT_DESK_BODY_STRONG, D_TEXT);
        lv_obj_set_style_bg_color(s_stat_badges[i], D_INFO_BG, 0);
        lv_obj_align(s_stat_badges[i], LV_ALIGN_TOP_RIGHT, 0, 0);
        s_stat_badge_kind[i] = 0xFFu;
    }
    lv_obj_set_style_bg_color(s_storage_bar_track, D_CARD2, 0);
    lv_obj_align(s_storage_bar_track, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(s_storage_bar_fill, D_SYNC, 0);
    s_storage_fill_pct = 0xFFu;

    lv_obj_set_height(s_recent, desk_theme_recent_height());
    home_card_style(s_recent);
    lv_obj_set_style_radius(s_recent, 14, 0);
    lv_obj_set_style_pad_hor(s_recent, 12, 0);
    lv_obj_set_style_pad_ver(s_recent, 8, 0);
    lv_obj_set_style_pad_column(s_recent, 12, 0);
    lv_obj_set_style_bg_color(s_recent_badge, D_CARD2, 0);
    ui_theme_apply_text(s_recent_name, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT);
    ui_theme_apply_text(s_recent_meta, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    ui_theme_apply_text(s_recent_state, FONT_CALLOUT, D_SUCCESS);
    s_recent_pill_kind = 0xFFu;

    ui_theme_apply_text(s_ble_label, FONT_CALLOUT, D_TEXT2);
    ui_theme_apply_text(s_pct_label, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_style_border_color(s_batt_shell, D_TEXT2, 0);
    lv_obj_set_style_bg_color(s_batt_nub, D_TEXT2, 0);

    s_bar_color_rgb = 0xFFFFFFFFu; // 强制电平柱颜色按当前主题重刷
    s_last_power_pct = 0xFEu;
    s_ble_color_rgb = 0xFFFFFFFFu;
    home_icons_update();

    desk_home_render(desk_shell_device_snapshot());
}

void desk_home_render(const device_snapshot_t *snapshot)
{
    if (s_record_btn == NULL || snapshot == NULL) {
        return;
    }
    // 提示条：低电优先于存储异常（原型 home() notice 分支）
    const uint8_t pct = desk_shell_power_pct();
    const bool low = pct != 0xFFu && pct < 15u;
    const bool storage_notice = snapshot->storage_state != DEVICE_STORAGE_MOUNTED;
    s_notice_danger = !low && storage_notice;
    if (low) {
        set_text(s_notice_label, "电量偏低，请连接电源");
        lv_obj_set_style_bg_color(s_notice, D_NOTICE_BG, 0);
        lv_obj_set_style_text_color(s_notice_label, D_NOTICE_TEXT, 0);
        lv_obj_set_style_text_color(s_notice_icon, D_NOTICE_TEXT, 0);
        set_hidden(s_notice, false);
    } else if (storage_notice) {
        set_text(s_notice_label,
                 snapshot->storage_state == DEVICE_STORAGE_UNAVAILABLE
                     ? "无存储卡，录音暂不可用"
                     : "存储卡需要检查，录音暂不可用");
        lv_obj_set_style_bg_color(s_notice, D_DANGER_BG, 0);
        lv_obj_set_style_text_color(s_notice_label, D_DANGER_TEXT, 0);
        lv_obj_set_style_text_color(s_notice_icon, D_DANGER_TEXT, 0);
        set_hidden(s_notice, false);
    } else {
        set_hidden(s_notice, true);
    }
    set_hidden(s_recent, desk_theme_is_modern() && (low || storage_notice));

    record_button_render(snapshot);
    home_meter_update(buzz_recorder_state());

    // 存储卡：已挂载显可用百分比（四舍五入）；无卡/异常必须有文字（不只换色）
    char buf[24];
    uint8_t free_pct_u8 = 0;
    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED &&
        snapshot->storage_total > 0u) {
        const uint64_t free_pct = snapshot->storage_free <= snapshot->storage_total
                                      ? (snapshot->storage_free * 100u +
                                         snapshot->storage_total / 2u) /
                                            snapshot->storage_total
                                      : 0u;
        snprintf(buf, sizeof(buf), "%" PRIu64 "%% 可用", free_pct);
        set_text_color_if(s_storage_value, D_TEXT);
        free_pct_u8 = free_pct > 100u ? 100u : (uint8_t)free_pct;
    } else {
        const char *text = "需检查";
        if (snapshot->storage_state == DEVICE_STORAGE_UNAVAILABLE) {
            text = "无存储卡";
        }
        snprintf(buf, sizeof(buf), "%s", text);
        set_text_color_if(s_storage_value, D_DANGER_TEXT);
    }
    set_text(s_storage_value, buf);
    if (s_storage_fill_pct != free_pct_u8) {
        lv_obj_set_width(s_storage_bar_fill, LV_PCT((int32_t)free_pct_u8));
        set_hidden(s_storage_bar_fill, free_pct_u8 == 0u);
        s_storage_fill_pct = free_pct_u8;
    }

    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED) {
        snprintf(buf, sizeof(buf), "%u 条", (unsigned)snapshot->pending_count);
        set_text(s_pending_value, buf);
        set_text_color_if(s_pending_value, D_TEXT);
    } else {
        set_text(s_pending_value, "--");
        set_text_color_if(s_pending_value, D_DANGER_TEXT);
    }

    // 统计卡右上徽章（存储：info/sd 或 amber/alert；待同步：pending==0 绿勾，>0 amber 同步，未挂载 info 同步）
    const bool mounted = snapshot->storage_state == DEVICE_STORAGE_MOUNTED;
    if (s_stat_badge_kind[0] != (mounted ? 0u : 1u)) {
        s_stat_badge_kind[0] = mounted ? 0u : 1u;
        lv_obj_set_style_bg_color(s_stat_badges[0], mounted ? D_INFO_BG : D_AMBER_SOFT, 0);
        set_hidden(s_st0_sd, !mounted);
        set_hidden(s_st0_alert, mounted);
    }
    const uint8_t pb_kind = !mounted ? 0u : (snapshot->pending_count == 0u ? 2u : 1u);
    if (s_stat_badge_kind[1] != pb_kind) {
        s_stat_badge_kind[1] = pb_kind;
        lv_obj_set_style_bg_color(s_stat_badges[1],
                                  pb_kind == 2u ? D_SUCCESS_BG
                                                : (pb_kind == 1u ? D_AMBER_SOFT : D_INFO_BG),
                                  0);
        set_hidden(s_st1_sync_info, pb_kind != 0u);
        set_hidden(s_st1_sync_amber, pb_kind != 1u);
        set_hidden(s_st1_check, pb_kind != 2u);
    }

    // 最近录音
    set_hidden(s_recent_wave, !mounted);
    set_hidden(s_recent_alert, mounted);
    uint8_t pill_kind = 0u;
    const char *state_txt = "";
    if (mounted && snapshot->file_count > 0u) {
        const device_file_t *file = &snapshot->files[0];
        set_text(s_recent_name, file->id);
        char date[16];
        char dur[16];
        char meta[48];
        ui_format_duration(file->duration_ms, dur, sizeof(dur));
        if (ui_format_file_date(file->id, date, sizeof(date))) {
            snprintf(meta, sizeof(meta), "%s · %s", date, dur);
        } else {
            snprintf(meta, sizeof(meta), "%s", dur);
        }
        set_text(s_recent_meta, meta);
        pill_kind = file->synced ? 1u : 2u;
        state_txt = file->synced ? "✓ 已同步" : "待同步";
    } else if (mounted) {
        set_text(s_recent_name, "还没有录音");
        set_text(s_recent_meta, "轻点上方按钮录下第一段");
    } else {
        set_text(s_recent_name, "存储不可用");
        set_text(s_recent_meta, "检查存储卡后可读取录音");
    }
    if (pill_kind != s_recent_pill_kind) {
        s_recent_pill_kind = pill_kind;
        set_hidden(s_recent_pill, pill_kind == 0u);
        if (pill_kind != 0u) {
            lv_obj_set_style_bg_color(s_recent_pill,
                                      pill_kind == 1u ? D_SUCCESS_BG : D_CARD2, 0);
            lv_obj_set_style_text_color(s_recent_state,
                                        pill_kind == 1u ? D_SUCCESS : D_TEXT2, 0);
        }
    }
    set_text(s_recent_state, state_txt);

    // 状态栏 BLE：14px 线性 BT 图标 + 原状态文字
    const lv_color_t ble_color = snapshot->ble_state == BUZZ_BLE_STATE_CONNECTED
                                     ? D_SYNC
                                 : (snapshot->ble_state == BUZZ_BLE_STATE_DISCOVERABLE
                                        ? D_ACCENT
                                        : D_TEXT2);
    set_text(s_ble_label, desk_ble_status_text(snapshot));
    if (color_rgb(ble_color) != s_ble_color_rgb) {
        update_canvas_icon(s_ble_icon, DESK_ICON_BT, 14, ble_color, &s_cache_ble);
        lv_obj_set_style_text_color(s_ble_label, ble_color, 0);
        s_ble_color_rgb = color_rgb(ble_color);
    }
}

#ifndef ESP_PLATFORM
lv_obj_t *desk_home_sim_record_btn(void)
{
    return s_record_btn;
}

lv_obj_t *desk_home_sim_record_title_label(void)
{
    return s_record_title;
}

lv_obj_t *desk_home_sim_meter_obj(void)
{
    return s_meter;
}

lv_obj_t *desk_home_sim_meter_bar(uint8_t index)
{
    return index < HOME_METER_BARS ? s_meter_bars[index] : NULL;
}

lv_obj_t *desk_home_sim_storage_bar_track(void)
{
    return s_storage_bar_track;
}

lv_obj_t *desk_home_sim_storage_value_label(void)
{
    return s_storage_value;
}

lv_obj_t *desk_home_sim_recent_obj(void)
{
    return s_recent;
}
#endif
