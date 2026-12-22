// Beecord 2.16 桌面录音会话页实现（desk_rec.c）。
// 电平历史带为真实 RMS 历史（右端=当前），暂停/异常归零置灰，不绘制伪频谱。
#include "desk_rec.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio/rec_meter.h"
#include "board.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "screen_pwr.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"

#define REC_POLL_MS 200u
#define REC_HISTORY_N DESK_REC_BARS

static int32_t rec_level_height(void);

static lv_obj_t *s_screen;
static lv_obj_t *s_prev_screen;
static bool s_screen_active;
static bool s_failed;

static lv_obj_t *s_back_icon;
static lv_obj_t *s_title;
static lv_obj_t *s_hint;
static lv_obj_t *s_controls;
static lv_obj_t *s_level;
static lv_obj_t *s_line;
static lv_obj_t *s_head_status;
static lv_obj_t *s_state_dot;
static lv_obj_t *s_state_label;
static lv_obj_t *s_timer_label;
static lv_obj_t *s_format_label;
static lv_obj_t *s_bars[DESK_REC_BARS];
static lv_obj_t *s_mark_track;
static lv_obj_t *s_mark_label;
static lv_obj_t *s_pause_btn;
static lv_obj_t *s_pause_icon;
static lv_obj_t *s_pause_label;
static lv_obj_t *s_mark_btn;
static lv_obj_t *s_mark_icon;
static lv_obj_t *s_stop_btn;
static lv_obj_t *s_stop_icon;

static lv_timer_t *s_poll_timer;
static uint8_t s_history[REC_HISTORY_N];
static uint8_t s_hist_head;
static uint32_t s_last_mark_count = UINT32_MAX;
static bool s_pulse_started;

// ---------- 电平历史带 ----------

static void push_history(uint8_t level)
{
    s_history[s_hist_head] = level;
    s_hist_head = (uint8_t)((s_hist_head + 1u) % REC_HISTORY_N);
}

static void bars_render(bool flat)
{
    for (uint8_t i = 0; i < DESK_REC_BARS; i++) {
        if (flat) {
            lv_obj_set_height(s_bars[i], 5); // 暂停/异常：归零置灰（§4.2）
            lv_obj_set_style_bg_color(s_bars[i], D_CARD2, 0);
            continue;
        }
        const uint8_t idx = (uint8_t)((s_hist_head + REC_HISTORY_N - 1u -
                                       (DESK_REC_BARS - 1u - i)) %
                                      REC_HISTORY_N);
        const uint8_t lvl = s_history[idx];
        const uint32_t h = 5u + (uint32_t)lvl * (uint32_t)(rec_level_height() - 5) /
                                REC_METER_LEVEL_MAX;
        lv_obj_set_height(s_bars[i], (int32_t)h);
        lv_obj_set_style_bg_color(s_bars[i], D_RECORDING, 0);
    }
}

// ---------- 标记刻度 ----------

static void marks_render(void)
{
    // 保留 line（child 0）与 label（child 1），删除旧刻度（child >=2）
    while (lv_obj_get_child_count(s_mark_track) > 2u) {
        lv_obj_delete(lv_obj_get_child(s_mark_track, 2));
    }
    const uint32_t elapsed = buzz_recorder_elapsed_ms();
    const uint32_t count = buzz_recorder_mark_count();
    char label[96];
    if (count == 0u || elapsed == 0u) {
        lv_label_set_text(s_mark_label, "轻点“标记”记录重点");
        return;
    }
    const int32_t track_w = lv_obj_get_width(s_mark_track);
    label[0] = '\0';
    strncat(label, "◆ ", sizeof(label) - strlen(label) - 1u);
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t mark = buzz_recorder_mark_ms(k);
        const int32_t x =
            (int32_t)((uint64_t)mark * (uint64_t)(track_w - 3) / (uint64_t)elapsed);
        lv_obj_t *tick = lv_obj_create(s_mark_track);
        lv_obj_set_size(tick, 3, 9); // 原型 .mark-tick 3×9 r2
        lv_obj_align(tick, LV_ALIGN_TOP_LEFT, x, 0);
        lv_obj_set_style_bg_color(tick, D_ACTION, 0);
        lv_obj_set_style_radius(tick, 2, 0);
        lv_obj_set_style_border_width(tick, 0, 0);
        lv_obj_set_style_pad_all(tick, 0, 0);
        lv_obj_set_scrollable(tick, false);
        lv_obj_set_clickable(tick, false);
        char dur[16];
        char part[20];
        ui_format_duration(mark, dur, sizeof(dur));
        snprintf(part, sizeof(part), "%s%s", k == 0u ? "" : " · ", dur);
        strncat(label, part, sizeof(label) - strlen(label) - 1u);
    }
    lv_label_set_text(s_mark_label, label);
}

// ---------- 轮询 ----------

// REC 点呼吸（§1.4：1200ms 透明度 1→0.25 循环）
static void pulse_cb(void *obj, int32_t v)
{
    lv_obj_set_style_bg_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void rec_poll(lv_timer_t *timer)
{
    (void)timer;
    if (!s_screen_active) {
        return;
    }
    char buf[16];
    ui_format_duration(buzz_recorder_elapsed_ms(), buf, sizeof(buf));
    lv_label_set_text(s_timer_label, buf);

    const buzz_rec_state_t st = buzz_recorder_state();
    if (s_failed) {
        bars_render(true);
    } else {
        const uint8_t lvl = st == BUZZ_REC_STATE_RECORDING ? buzz_recorder_level_peak() : 0;
        push_history(lvl);
        bars_render(st == BUZZ_REC_STATE_PAUSED);
    }
    // 状态行：录音中（红+呼吸）/ 已暂停（琥珀静止）/ 已停止（灰，failed_render）
    if (!s_failed) {
        if (st == BUZZ_REC_STATE_PAUSED) {
            if (s_pulse_started) {
                lv_anim_delete(s_state_dot, pulse_cb);
                s_pulse_started = false;
            }
            lv_obj_set_style_bg_opa(s_state_dot, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(s_state_dot, D_WARNING, 0);
            ui_theme_apply_text(s_state_label, FONT_BODY_STRONG, D_WARNING);
            lv_label_set_text(s_state_label, "已暂停");
        } else {
            lv_obj_set_style_bg_color(s_state_dot, D_RECORDING, 0);
            ui_theme_apply_text(s_state_label, FONT_BODY_STRONG, D_RECORDING);
            lv_label_set_text(s_state_label, "录音中");
            if (!s_pulse_started) {
                s_pulse_started = true;
                lv_anim_t a;
                lv_anim_init(&a);
                lv_anim_set_var(&a, s_state_dot);
                lv_anim_set_values(&a, LV_OPA_COVER, 64);
                lv_anim_set_duration(&a, UI_REC_PULSE_MS);
                lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
                lv_anim_set_exec_cb(&a, pulse_cb);
                lv_anim_start(&a);
            }
        }
    }
    lv_label_set_text(s_pause_label, st == BUZZ_REC_STATE_PAUSED ? "继续" : "暂停");
    lv_label_set_text(s_pause_icon,
                      st == BUZZ_REC_STATE_PAUSED ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);

    const uint32_t mc = buzz_recorder_mark_count();
    if (mc != s_last_mark_count) {
        s_last_mark_count = mc;
        marks_render();
    }
}

// ---------- 操作 ----------

static void pause_clicked(lv_event_t *e)
{
    (void)e;
    if (!s_failed) {
        (void)ui_rec_request_pause_toggle();
    }
}

static void mark_clicked(lv_event_t *e)
{
    (void)e;
    if (!s_failed) {
        (void)ui_rec_request_mark();
    }
}

static void stop_clicked(lv_event_t *e)
{
    (void)e;
    if (!s_failed) {
        desk_overlay_show_stop(buzz_recorder_elapsed_ms());
    }
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    desk_rec_show(false); // 返回桌面不停止录音（§4.2）
}

// ---------- 构建 ----------

typedef enum {
    CTRL_ICON_PAUSE = 0, // 暂停/继续（符号随状态切换）
    CTRL_ICON_FLAG,      // 标记（线性旗）
    CTRL_ICON_STOP,      // 停止（符号）
} ctrl_icon_t;

static lv_obj_t *control_btn_create(lv_obj_t *parent, const char *label, bool danger,
                                    ctrl_icon_t icon_kind, lv_event_cb_t cb,
                                    lv_obj_t **icon_out, lv_obj_t **label_out)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_size(btn, 0, DESK_REC_CONTROL_H);
    lv_obj_set_flex_grow(btn, 1); // 三枚等高等宽（§3A）
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_style_pad_row(btn, 5, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    if (danger) {
        lv_obj_set_style_bg_color(btn, D_DANGER_BG, 0);
        lv_obj_set_style_border_color(btn, D_RECORDING, 0);
        lv_obj_set_style_border_width(btn, 1, 0);
    } else {
        lv_obj_set_style_bg_color(btn, D_CARD, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
    }
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *icon = NULL;
    if (icon_kind == CTRL_ICON_FLAG) {
        icon = desk_icon_create(btn, DESK_ICON_FLAG, 20, D_TEXT);
    } else {
        const char *symbol = icon_kind == CTRL_ICON_STOP ? LV_SYMBOL_STOP : LV_SYMBOL_PAUSE;
        icon = desk_symbol_create(btn, symbol, &lv_font_montserrat_20,
                                  danger ? D_DANGER_TEXT : D_TEXT);
    }
    lv_obj_t *lab = lv_label_create(btn);
    ui_theme_apply_text(lab, FONT_BODY,
                        danger ? D_DANGER_TEXT : D_TEXT);
    lv_label_set_text(lab, label);
    if (icon_out != NULL) {
        *icon_out = icon;
    }
    if (label_out != NULL) {
        *label_out = lab;
    }
    return btn;
}

void desk_rec_create(void)
{
    s_screen = lv_obj_create(NULL);
    ui_theme_apply_screen(s_screen);

    lv_obj_t *page = lv_obj_create(s_screen);
    lv_obj_set_size(page, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_opa(page, 0, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_pad_hor(page, DESK_SAFE_HOR, 0);
    lv_obj_set_style_pad_top(page, DESK_SAFE_TOP, 0);
    lv_obj_set_style_pad_bottom(page, DESK_SAFE_BOTTOM, 0);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 0, 0);
    lv_obj_set_scrollable(page, false);

    // 页头：返回桌面 / 标题 / 状态
    lv_obj_t *head = lv_obj_create(page);
    lv_obj_set_size(head, LV_PCT(100), DESK_REC_HEAD_H);
    lv_obj_set_style_bg_opa(head, 0, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(head, 0, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(head, false);

    lv_obj_t *back = lv_obj_create(head);
    lv_obj_set_size(back, DESK_REC_HEAD_SIDE_W, DESK_TOUCH_MIN);
    lv_obj_set_style_bg_opa(back, 0, 0);
    lv_obj_set_style_border_width(back, 0, 0);
    lv_obj_set_style_pad_all(back, 0, 0);
    lv_obj_set_style_pad_column(back, 3, 0);
    lv_obj_set_flex_flow(back, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(back, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(back, false);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, back_clicked, LV_EVENT_CLICKED, NULL);
    s_back_icon = desk_symbol_create(back, LV_SYMBOL_LEFT, &lv_font_montserrat_16, D_ACCENT);
    lv_obj_t *back_lab = lv_label_create(back);
    ui_theme_apply_text(back_lab, FONT_CALLOUT, D_ACCENT);
    lv_label_set_text(back_lab, "桌面");

    lv_obj_t *title = lv_label_create(head);
    s_title = title;
    ui_theme_apply_text(title, FONT_TITLE, D_TEXT);
    lv_label_set_text(title, "录音");

    s_head_status = lv_label_create(head);
    ui_theme_apply_text(s_head_status, FONT_CAPTION, D_TEXT2);
    lv_obj_set_width(s_head_status, DESK_REC_HEAD_SIDE_W);
    lv_obj_set_style_text_align(s_head_status, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(s_head_status, "");

    // 主体
    lv_obj_t *body = lv_obj_create(page);
    lv_obj_set_size(body, LV_PCT(100), 0);
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_bg_opa(body, 0, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_style_pad_top(body, 5, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 0, 0);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(body, false);

    // 状态行：REC 点 + 文案
    lv_obj_t *state = lv_obj_create(body);
    lv_obj_set_size(state, LV_SIZE_CONTENT, DESK_REC_STATE_H);
    lv_obj_set_style_bg_opa(state, 0, 0);
    lv_obj_set_style_border_width(state, 0, 0);
    lv_obj_set_style_pad_all(state, 0, 0);
    lv_obj_set_style_pad_column(state, 8, 0);
    lv_obj_set_flex_flow(state, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(state, false);
    s_state_dot = lv_obj_create(state);
    lv_obj_set_size(s_state_dot, 9, 9); // 原型 .rec-state i 9px
    lv_obj_set_style_radius(s_state_dot, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_color(s_state_dot, D_RECORDING, 0);
    lv_obj_set_style_border_width(s_state_dot, 0, 0);
    lv_obj_set_style_pad_all(s_state_dot, 0, 0);
    s_state_label = lv_label_create(state);
    ui_theme_apply_text(s_state_label, FONT_BODY_STRONG, D_RECORDING);
    lv_obj_set_style_text_letter_space(s_state_label, 1, 0); // 原型 letter-spacing 1
    lv_label_set_text(s_state_label, "录音中");

    s_timer_label = lv_label_create(body);
    ui_theme_apply_text(s_timer_label, FONT_TIMER, D_TEXT);
    lv_obj_set_style_margin_top(s_timer_label, 8, 0);
    lv_label_set_text(s_timer_label, "00:00");

    s_format_label = lv_label_create(body);
    ui_theme_apply_text(s_format_label, FONT_CAPTION, D_TEXT2);
    // 原型 .rec-format margin-top 3 外加 .rec-time line-height 66 行框下留白（实机原型视觉间距 14px）；
    // LVGL 大数字 label 紧贴字形无 CSS 行框余量，margin_top=12 补偿后实测视觉间距同为 14px
    lv_obj_set_style_margin_top(s_format_label, 12, 0);
    lv_label_set_text(s_format_label, "Ogg Opus · 16 kHz · 单声道 · 标准 44kbps");

    // 电平历史带（28 根 w7 r4，垂直居中）
    lv_obj_t *level = lv_obj_create(body);
    s_level = level;
    lv_obj_set_size(level, LV_PCT(100), DESK_REC_LEVEL_H);
    lv_obj_set_style_margin_top(level, 14, 0);
    lv_obj_set_style_bg_opa(level, 0, 0);
    lv_obj_set_style_border_width(level, 0, 0);
    lv_obj_set_style_pad_all(level, 0, 0);
    lv_obj_set_style_pad_column(level, DESK_REC_BAR_GAP, 0);
    lv_obj_set_flex_flow(level, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(level, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(level, false);
    for (uint8_t i = 0; i < DESK_REC_BARS; i++) {
        s_bars[i] = lv_obj_create(level);
        lv_obj_set_size(s_bars[i], DESK_REC_BAR_W, 5);
        lv_obj_set_style_bg_color(s_bars[i], D_RECORDING, 0);
        lv_obj_set_style_radius(s_bars[i], 4, 0); // §3A r4
        lv_obj_set_style_border_width(s_bars[i], 0, 0);
        lv_obj_set_style_pad_all(s_bars[i], 0, 0);
        lv_obj_set_scrollable(s_bars[i], false);
        lv_obj_set_clickable(s_bars[i], false);
    }

    // 标记刻度轨道：3px 线 + 刻度 + 标签
    s_mark_track = lv_obj_create(body);
    lv_obj_set_size(s_mark_track, LV_PCT(100), DESK_REC_MARK_TRACK_H);
    lv_obj_set_style_margin_top(s_mark_track, 5, 0);
    lv_obj_set_style_bg_opa(s_mark_track, 0, 0);
    lv_obj_set_style_border_width(s_mark_track, 0, 0);
    lv_obj_set_style_pad_all(s_mark_track, 0, 0);
    lv_obj_set_scrollable(s_mark_track, false);
    lv_obj_t *line = lv_obj_create(s_mark_track);
    s_line = line;
    lv_obj_set_size(line, LV_PCT(100), 3); // 原型 border-top 3px card2
    lv_obj_align(line, LV_ALIGN_TOP_LEFT, 0, 3);
    lv_obj_set_style_bg_color(line, D_CARD2, 0);
    lv_obj_set_style_radius(line, 2, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_set_scrollable(line, false);
    lv_obj_set_clickable(line, false);
    s_mark_label = lv_label_create(s_mark_track);
    ui_theme_apply_text(s_mark_label, FONT_TINY, D_ACTION);
    lv_obj_align(s_mark_label, LV_ALIGN_TOP_MID, 0, 8); // 原型 .mark-label top 5（含 3px 线）
    lv_obj_set_width(s_mark_label, LV_PCT(100));
    lv_obj_set_style_text_align(s_mark_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_mark_label, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_mark_label, "轻点“标记”记录重点");

    // 三操作
    lv_obj_t *controls = lv_obj_create(body);
    s_controls = controls;
    lv_obj_set_size(controls, LV_PCT(100), DESK_REC_CONTROL_H);
    lv_obj_set_style_margin_top(controls, 16, 0);
    lv_obj_set_style_bg_opa(controls, 0, 0);
    lv_obj_set_style_border_width(controls, 0, 0);
    lv_obj_set_style_pad_all(controls, 0, 0);
    lv_obj_set_style_pad_column(controls, 12, 0);
    lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_scrollable(controls, false);
    s_pause_btn = control_btn_create(controls, "暂停", false, CTRL_ICON_PAUSE,
                                     pause_clicked, &s_pause_icon, &s_pause_label);
    s_mark_btn = control_btn_create(controls, "标记", false, CTRL_ICON_FLAG,
                                    mark_clicked, &s_mark_icon, NULL);
    s_stop_btn = control_btn_create(controls, "停止", true, CTRL_ICON_STOP,
                                    stop_clicked, &s_stop_icon, NULL);

    lv_obj_t *hint = lv_label_create(body);
    s_hint = hint;
    ui_theme_apply_text(hint, FONT_TINY, D_TEXT2);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_obj_set_style_margin_top(hint, 12, 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(hint, 6, 0); // 原型 line-height 1.6
    lv_label_set_text(hint, "返回桌面不会停止录音 · 触屏停止需确认\n"
                            "录音键：单击停止 · 双击暂停 · 长按标记");

    s_poll_timer = lv_timer_create(rec_poll, REC_POLL_MS, NULL);
    lv_timer_pause(s_poll_timer);
}

// ---------- 显隐与事件 ----------

static int32_t rec_level_height(void)
{
    return desk_theme_is_modern() ? 62 : DESK_REC_LEVEL_H;
}

void desk_rec_apply_theme(void)
{
    if (s_screen == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_style_bg_color(s_screen, D_BG, 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_back_icon, D_ACCENT, 0);
    lv_obj_t *back_lab = lv_obj_get_child(lv_obj_get_parent(s_back_icon), 1);
    if (back_lab != NULL) {
        ui_theme_apply_text(back_lab, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    }
    ui_theme_apply_text(s_title, modern ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);
    ui_theme_apply_text(s_head_status, modern ? FONT_CALLOUT : FONT_CAPTION, D_TEXT2);
    const buzz_rec_state_t st = buzz_recorder_state();
    const lv_color_t state_color = s_failed ? D_TEXT2
                                   : st == BUZZ_REC_STATE_PAUSED ? D_WARNING : D_RECORDING;
    ui_theme_apply_text(s_state_label, modern ? FONT_DESK_BODY_STRONG : FONT_BODY_STRONG,
                        state_color);
    ui_theme_apply_text(s_timer_label, modern ? FONT_DISPLAY : FONT_TIMER, D_TEXT);
    ui_theme_apply_text(s_format_label, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    lv_obj_set_height(s_level, rec_level_height());
    lv_obj_set_style_bg_color(s_line, D_CARD2, 0);
    ui_theme_apply_text(s_mark_label, modern ? FONT_CALLOUT : FONT_TINY, D_ACTION);
    lv_obj_set_height(s_controls, modern ? 68 : DESK_REC_CONTROL_H);
    lv_obj_set_style_margin_top(s_controls, modern ? 12 : 16, 0);
    lv_obj_t *buttons[] = {s_pause_btn, s_mark_btn, s_stop_btn};
    for (uint8_t i = 0; i < 3; i++) {
        const bool danger = i == 2;
        lv_obj_set_height(buttons[i], modern ? 68 : DESK_REC_CONTROL_H);
        lv_obj_set_style_bg_color(buttons[i], danger ? D_DANGER_BG : D_CARD, 0);
        lv_obj_set_style_border_color(buttons[i], D_RECORDING, 0);
        lv_obj_set_style_border_width(buttons[i], danger ? 1 : 0, 0);
        lv_obj_t *label = lv_obj_get_child(buttons[i], 1);
        if (label != NULL) {
            ui_theme_apply_text(label, modern ? FONT_DESK_BODY : FONT_BODY,
                                danger ? D_DANGER_TEXT : D_TEXT);
        }
    }
    lv_obj_set_style_text_color(s_pause_icon, D_TEXT, 0);
    lv_obj_set_style_text_color(s_stop_icon, D_DANGER_TEXT, 0);
    desk_icon_recolor(s_mark_icon, D_TEXT);
    ui_theme_apply_text(s_hint, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    bars_render(s_failed || st == BUZZ_REC_STATE_PAUSED);
    marks_render();
    desk_rec_render(desk_shell_device_snapshot());
}

static void failed_render(void)
{
    lv_label_set_text(s_state_label, "已停止");
    ui_theme_apply_text(s_state_label, FONT_BODY_STRONG, D_TEXT2);
    lv_obj_set_style_bg_color(s_state_dot, D_TEXT2, 0);
    lv_obj_set_style_bg_opa(s_state_dot, LV_OPA_COVER, 0);
    lv_anim_delete(s_state_dot, pulse_cb);
    bars_render(true);
    lv_obj_add_state(s_pause_btn, LV_STATE_DISABLED);
    lv_obj_add_state(s_mark_btn, LV_STATE_DISABLED);
    lv_obj_add_state(s_stop_btn, LV_STATE_DISABLED);
}

void desk_rec_show(bool show)
{
    if (s_screen == NULL) {
        return;
    }
    board_display_lock(0);
    if (show) {
        screen_pwr_set_on(true); // 熄屏开始录音先点亮（与手表一致）
        s_prev_screen = lv_screen_active();
        s_screen_active = true;
        s_failed = false;
        memset(s_history, 0, sizeof(s_history));
        s_hist_head = 0;
        s_last_mark_count = UINT32_MAX;
        s_pulse_started = false;
        ui_theme_apply_text(s_state_label, FONT_BODY_STRONG, D_RECORDING);
        lv_label_set_text(s_state_label, "录音中");
        lv_obj_set_style_bg_color(s_state_dot, D_RECORDING, 0);
        lv_obj_clear_state(s_pause_btn, LV_STATE_DISABLED);
        lv_obj_clear_state(s_mark_btn, LV_STATE_DISABLED);
        lv_obj_clear_state(s_stop_btn, LV_STATE_DISABLED);
        marks_render();
        lv_screen_load(s_screen);
        lv_timer_resume(s_poll_timer);
    } else {
        s_screen_active = false;
        lv_timer_pause(s_poll_timer);
        if (s_prev_screen != NULL) {
            lv_screen_load(s_prev_screen);
        }
    }
    desk_shell_refresh_theme();
    board_display_unlock();
}

bool desk_rec_is_active(void)
{
    return s_screen_active;
}

void desk_rec_on_rec_event(buzz_rec_evt_t evt)
{
    switch (evt) {
    case BUZZ_REC_EVT_STARTED:
        desk_rec_show(true);
        break;
    case BUZZ_REC_EVT_STOPPED:
    case BUZZ_REC_EVT_AUTO_STOPPED:
        desk_rec_show(false);
        break;
    case BUZZ_REC_EVT_ERROR:
        // 会话中写卡失败：会话页转异常态 + 确认浮层（§4.2 说明实际原因）；
        // 开录即失败（会话页未起）只走 toast，不进会话页。
        if (s_screen_active) {
            s_failed = true;
            failed_render();
            desk_overlay_show_rec_error();
        }
        break;
    default:
        break;
    }
}

void desk_rec_dismiss_error(void)
{
    desk_rec_show(false);
    desk_shell_navigate(DESK_PAGE_LIST);
}

void desk_rec_render(const device_snapshot_t *snapshot)
{
    if (!s_screen_active) {
        return;
    }
    char buf[64];
    if (desk_shell_power_pct() == 0xFFu) {
        snprintf(buf, sizeof(buf), "--%% · %s",
                 snapshot->rec_quality == 0u ? "标准" : "省空间");
    } else {
        snprintf(buf, sizeof(buf), "%u%% · %s", (unsigned)desk_shell_power_pct(),
                 snapshot->rec_quality == 0u ? "标准" : "省空间");
    }
    lv_label_set_text(s_head_status, buf);
    snprintf(buf, sizeof(buf), "Ogg Opus · 16 kHz · 单声道 · %s",
             snapshot->rec_quality == 0u ? "标准 44kbps" : "省空间 24kbps");
    lv_label_set_text(s_format_label, buf);
}
