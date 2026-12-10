// Beecord 录音页实现（scr_rec.c，M5.3；2026-12-10 按已评审原型对齐，issue #24）。
// 布局基准：docs/prototype/watch.html 录音页（.rec-wrap 垂直居中列，gap 14）——
//   状态行：REC 点（10px，1200ms 呼吸脉冲）+ "REC"/"PAUSED" 文案（暂停时停闪弱化）
//   大计时（timer 56，居中）
//   电平条（24 根 w6 r3 间距 3，区高 56，录音红 85%）：RMS 历史带，右端=当前电平，
//     向左为近 24 次采样历史——单值 RMS 不做假频谱；暂停时归零（最小高度）
//   标记点（琥珀 10px "◆ mm:ss" 文字行，gap 6 换行；取代旧 4px 刻度轨道）
//   操作区（三并排等高 55px，gap 12）：暂停/继续、标记（均带功能键提示小字）、
//     按住停止（深红底红边，800ms 进度填充，提前松开不触发，§3 按住确认）
//   底部提示：自动熄屏说明 + 功能键停止路径
// 页面 padding 20/24/30（DESIGN_SYSTEM v1.7 安全区实测修订）。
#include "scr_rec.h"

#include <stdio.h>
#include <string.h>

#include "board.h"
#include "lvgl.h"

#include "storage/buzz_sdcard.h"
#include "audio/rec_meter.h"
#include "screen_pwr.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"

// ---------- 原型度量（watch.html 录音页 CSS；非 4 倍数值为原型组件规格） ----------
#define REC_BARS 24u            // §3 电平条：24 根
#define REC_BAR_W 6u            // §3 w6 r3
#define REC_BAR_GAP 3u          // 原型 #rec-bars gap 3px
#define REC_BAR_AREA_H 56u      // 原型 #rec-bars height 56px
#define REC_BAR_MIN_H 3u        // §3 高 6%~100%：6%×56≈3px（暂停/静默归零到此）
#define REC_BAR_OPA ((lv_opa_t)217) // 原型 #rec-bars i opacity .85
#define REC_DOT_SIZE 10u        // 原型 .rec-dot i 10px
#define REC_DOT_PAUSED_OPA ((lv_opa_t)102) // 原型 .rec-dot.paused opacity .4
#define REC_MARK_GAP 6u         // 原型 #rec-marks gap 6px
#define REC_MARK_MIN_H 14u      // 原型 #rec-marks min-height 14px（无标记也占位）
#define REC_WRAP_GAP 14u        // 原型 .rec-wrap gap 14px
#define REC_OPS_GAP 12u         // 原型 .rec-ops gap 12px
#define REC_OPS_MARGIN_TOP 6u   // 原型 .rec-ops margin-top 6px
#define REC_HINT_MARGIN_TOP 8u  // 原型 .rec-hint margin-top 8px
#define REC_OP_PAD_HOR 18u      // 原型 .rop padding 12px 18px
#define REC_OP_PAD_VER 12u
#define REC_OP_TEXT_GAP 2u      // 原型 .rop small margin-top 2px
// 三操作统一固定高度（2026-12-10 评审定案）：取左两钮实际内容高度
//（padding 12×2 + 主文案 14 行高 17 + 间距 2 + 提示 10 行高 12 = 55），
// 满足 §3 触控目标 ≥48×48 且三钮视觉等高；仅等高对齐，不改变原型其他设计
#define REC_OP_H 55u
#define REC_HOLD_STOP_MS 800u   // §3 按住确认时长
#define REC_HOLD_MIN_W 104u     // 原型 #stop-hold min-width 104px
#define REC_HOLD_FILL_OPA ((lv_opa_t)115) // 原型 #stop-fill rgba(229,72,77,.45)
#define REC_POLL_MS 200u
#define REC_HISTORY_N REC_BARS

static lv_obj_t *s_screen;
static lv_obj_t *s_prev_screen;
static bool s_shown;
static lv_obj_t *s_rec_dot;
static lv_obj_t *s_rec_label;   // "REC"/"PAUSED"
static lv_obj_t *s_timer_lab;
static lv_obj_t *s_pause_btn;   // 暂停/继续
static lv_obj_t *s_pause_lab;
static lv_obj_t *s_mark_btn;    // 标记
static lv_obj_t *s_hold_area;   // 按住停止
static lv_obj_t *s_hold_fill;
static lv_obj_t *s_marks_box;   // 标记点文字行
static lv_obj_t *s_no_card_bar;
static lv_obj_t *s_bars[REC_BARS];

static lv_timer_t *s_poll_timer;
static uint8_t s_history[REC_HISTORY_N];
static uint8_t s_hist_head; // 下写入位（环形）
static bool s_paused;       // 当前已应用的暂停视觉态
static bool s_pulse_started;
static bool s_hold_active;
static uint32_t s_hold_start_ms;
static bool s_hold_fired;
static uint32_t s_last_mark_count = UINT32_MAX;

// ---------- 电平历史带 ----------

static void push_history(uint8_t level)
{
    s_history[s_hist_head] = level;
    s_hist_head = (uint8_t)((s_hist_head + 1u) % REC_HISTORY_N);
}

static void bars_render(void)
{
    for (uint8_t i = 0; i < REC_BARS; i++) {
        // 最右 = 最新：偏移 (BARS-1-i) 回找
        uint8_t idx = (uint8_t)((s_hist_head + REC_HISTORY_N - 1u -
                                 (REC_BARS - 1u - i)) % REC_HISTORY_N);
        uint8_t lvl = s_history[idx];
        uint32_t h = REC_BAR_MIN_H +
                     (uint32_t)lvl * (REC_BAR_AREA_H - REC_BAR_MIN_H) / REC_METER_LEVEL_MAX;
        lv_obj_set_height(s_bars[i], (int32_t)h);
    }
}

// 暂停：电平归零（原型 renderRec：全部降至最小高度，颜色保持录音红）
static void bars_render_flat(void)
{
    for (uint8_t i = 0; i < REC_BARS; i++) {
        lv_obj_set_height(s_bars[i], REC_BAR_MIN_H);
    }
}

// ---------- 标记点（原型 #rec-marks：琥珀 "◆ mm:ss" 文字行，换行不合并） ----------

static void marks_render(void)
{
    uint32_t n = lv_obj_get_child_count(s_marks_box);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_delete(lv_obj_get_child(s_marks_box, 0));
    }
    uint32_t count = buzz_recorder_mark_count();
    for (uint32_t k = 0; k < count; k++) {
        char dur[16];
        ui_format_duration(buzz_recorder_mark_ms(k), dur, sizeof(dur));
        char text[24];
        snprintf(text, sizeof(text), "◆ %s", dur);
        lv_obj_t *lab = lv_label_create(s_marks_box);
        ui_theme_apply_text(lab, FONT_TINY, UI_COLOR_BRAND);
        lv_label_set_text(lab, text);
    }
}

// ---------- REC 状态行（录音中：红点呼吸 + REC；暂停：停闪弱化 + PAUSED） ----------

static void pulse_cb(void *obj, int32_t v)
{
    lv_obj_set_style_bg_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void rec_state_apply(bool paused)
{
    s_paused = paused;
    if (paused) {
        lv_anim_delete(s_rec_dot, pulse_cb);
        s_pulse_started = false;
        lv_obj_set_style_bg_opa(s_rec_dot, REC_DOT_PAUSED_OPA, 0);
        ui_theme_apply_text(s_rec_label, FONT_SUBTITLE, UI_COLOR_TEXT_SECONDARY);
        lv_label_set_text(s_rec_label, "PAUSED");
    } else {
        lv_obj_set_style_bg_opa(s_rec_dot, LV_OPA_COVER, 0);
        ui_theme_apply_text(s_rec_label, FONT_SUBTITLE, UI_COLOR_RECORDING);
        lv_label_set_text(s_rec_label, "REC");
        if (!s_pulse_started) {
            s_pulse_started = true;
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, s_rec_dot);
            lv_anim_set_values(&a, LV_OPA_COVER, 64);
            // §1.4 pulse 1200ms 循环（1→0.25→1）：去程/回程各 600ms 平滑往返，
            // 对齐原型 @keyframes pulse（旧实现单程后跳变回 1，有顿挫）
            lv_anim_set_duration(&a, UI_REC_PULSE_MS / 2);
            lv_anim_set_playback_duration(&a, UI_REC_PULSE_MS / 2);
            lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
            lv_anim_set_exec_cb(&a, pulse_cb);
            lv_anim_start(&a);
        }
    }
}

// ---------- 轮询（计时/状态行/电平/暂停标签/标记/无卡） ----------

static void rec_poll(lv_timer_t *timer)
{
    (void)timer;
    if (!lv_obj_is_visible(s_screen)) {
        return; // 页面隐藏即停更（timer 只在显示时 resume）
    }
    char buf[16];
    ui_format_duration(buzz_recorder_elapsed_ms(), buf, sizeof(buf));
    lv_label_set_text(s_timer_lab, buf);

    buzz_rec_state_t st = buzz_recorder_state();
    bool paused = (st == BUZZ_REC_STATE_PAUSED);
    if (paused != s_paused) {
        rec_state_apply(paused);
    }
    if (paused) {
        bars_render_flat();
    } else {
        // 窗口峰值采样（M5.3 定标）：200ms 窗口取块目标峰值，保留语音包络动态
        uint8_t lvl = (st == BUZZ_REC_STATE_RECORDING) ? buzz_recorder_level_peak() : 0;
        push_history(lvl);
        bars_render();
    }
    lv_label_set_text(s_pause_lab, paused ? "继续" : "暂停");

    uint32_t mc = buzz_recorder_mark_count();
    if (mc != s_last_mark_count) {
        s_last_mark_count = mc;
        marks_render();
    }

    // 无卡红条（录音中拔卡由写错误事件走 toast/退出；此处覆盖开始即无卡与状态翻转）
    static bool s_last_mounted = true;
    bool mounted = buzz_sdcard_mounted();
    if (mounted != s_last_mounted) {
        s_last_mounted = mounted;
        lv_obj_set_hidden(s_no_card_bar, mounted);
    }
}

// ---------- 按住停止（§3 按住确认：800ms 进度填充） ----------

static void hold_reset(void)
{
    s_hold_active = false;
    s_hold_fired = false;
    lv_obj_set_width(s_hold_fill, 0);
}

static void hold_area_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (s_hold_fired) {
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        if (!s_hold_active) {
            s_hold_active = true;
            s_hold_start_ms = (uint32_t)(lv_tick_get());
        }
        uint32_t held = lv_tick_get() - s_hold_start_ms;
        if (held >= REC_HOLD_STOP_MS) {
            s_hold_fired = true;
            lv_obj_set_width(s_hold_fill, LV_PCT(100));
            (void)ui_rec_request_toggle(); // 录音中 toggle=停止
            return;
        }
        // 进度填充按按钮宽度百分比（原型 #stop-fill width = p×100%）
        lv_obj_set_width(s_hold_fill, LV_PCT((int32_t)(held * 100u / REC_HOLD_STOP_MS)));
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        hold_reset(); // 未按满 800ms 松开：进度清零，不触发
    }
}

// ---------- 操作区事件 ----------

static void pause_btn_event(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        (void)ui_rec_request_pause_toggle();
    }
}

static void mark_btn_event(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        (void)ui_rec_request_mark();
    }
}

// ---------- 构建 ----------

// 操作区次按钮（原型 .rop：card 底 r14，padding 12/18，主文案 14 + 功能键提示小字 10；
// 三操作统一 REC_OP_H 固定高度，内容垂直居中）
static lv_obj_t *op_btn_create(lv_obj_t *parent, const char *label, const char *hint,
                               lv_event_cb_t cb, lv_obj_t **label_out)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_size(btn, LV_SIZE_CONTENT, REC_OP_H);
    lv_obj_set_style_bg_color(btn, UI_COLOR_CARD, 0);
    lv_obj_set_style_bg_color(btn, UI_COLOR_CARD2, LV_STATE_PRESSED); // 原型 .rop:active
    lv_obj_set_style_radius(btn, UI_RADIUS_LG, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_pad_hor(btn, REC_OP_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(btn, REC_OP_PAD_VER, 0);
    lv_obj_set_style_pad_row(btn, REC_OP_TEXT_GAP, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lab = lv_label_create(btn);
    ui_theme_apply_text(lab, FONT_SUBTITLE, UI_COLOR_TEXT_PRIMARY);
    lv_label_set_text(lab, label);
    lv_obj_t *small = lv_label_create(btn);
    ui_theme_apply_text(small, FONT_TINY, UI_COLOR_TEXT_SECONDARY);
    lv_label_set_text(small, hint);
    if (label_out != NULL) {
        *label_out = lab;
    }
    return btn;
}

void scr_rec_create(void)
{
    s_screen = lv_obj_create(NULL);
    ui_theme_apply_screen(s_screen);

    lv_obj_t *page = lv_obj_create(s_screen);
    lv_obj_set_size(page, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_style_bg_opa(page, 0, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_pad_hor(page, UI_SAFE_HOR, 0);
    lv_obj_set_style_pad_top(page, UI_SAFE_TOP, 0);
    lv_obj_set_style_pad_bottom(page, UI_PAGE_PAD_BOTTOM, 0);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 0, 0);
    lv_obj_set_scrollable(page, false);

    // 无卡红条（默认隐藏；ux-device §7）
    s_no_card_bar = lv_obj_create(page);
    lv_obj_set_size(s_no_card_bar, LV_PCT(100), 28);
    lv_obj_set_style_bg_color(s_no_card_bar, UI_COLOR_RECORDING, 0);
    lv_obj_set_style_bg_opa(s_no_card_bar, LV_OPA_20, 0);
    lv_obj_set_style_border_color(s_no_card_bar, UI_COLOR_RECORDING, 0);
    lv_obj_set_style_border_width(s_no_card_bar, 1, 0);
    lv_obj_set_style_radius(s_no_card_bar, UI_RADIUS_MD, 0);
    lv_obj_set_scrollable(s_no_card_bar, false);
    lv_obj_set_clickable(s_no_card_bar, false);
    lv_obj_set_hidden(s_no_card_bar, true);
    lv_obj_t *nc = lv_label_create(s_no_card_bar);
    lv_label_set_text(nc, "无存储卡");
    ui_theme_apply_text(nc, FONT_CAPTION, UI_COLOR_RECORDING);
    lv_obj_center(nc);

    // 内容列（原型 .rec-wrap：flex:1 垂直居中，gap 14）
    lv_obj_t *wrap = lv_obj_create(page);
    lv_obj_set_size(wrap, LV_PCT(100), 0);
    lv_obj_set_flex_grow(wrap, 1);
    lv_obj_set_style_bg_opa(wrap, 0, 0);
    lv_obj_set_style_border_width(wrap, 0, 0);
    lv_obj_set_style_pad_all(wrap, 0, 0);
    lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(wrap, REC_WRAP_GAP, 0);
    lv_obj_set_flex_align(wrap, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(wrap, false);

    // 状态行（原型 .rec-dot：红点 10 + "REC"，gap 8，14px 字距 2；
    // 字体取 subtitle 14/400——设计 600 档无 14px 字重，字号/字距优先）
    lv_obj_t *status = lv_obj_create(wrap);
    lv_obj_set_size(status, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(status, 0, 0);
    lv_obj_set_style_border_width(status, 0, 0);
    lv_obj_set_style_pad_all(status, 0, 0);
    lv_obj_set_style_pad_column(status, UI_SPACE_2, 0);
    lv_obj_set_flex_flow(status, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(status, false);
    s_rec_dot = lv_obj_create(status);
    lv_obj_set_size(s_rec_dot, REC_DOT_SIZE, REC_DOT_SIZE);
    lv_obj_set_style_radius(s_rec_dot, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_color(s_rec_dot, UI_COLOR_RECORDING, 0);
    lv_obj_set_style_border_width(s_rec_dot, 0, 0);
    lv_obj_set_style_pad_all(s_rec_dot, 0, 0);
    lv_obj_set_scrollable(s_rec_dot, false);
    lv_obj_set_clickable(s_rec_dot, false);
    s_rec_label = lv_label_create(status);
    ui_theme_apply_text(s_rec_label, FONT_SUBTITLE, UI_COLOR_RECORDING);
    lv_obj_set_style_text_letter_space(s_rec_label, 2, 0); // 原型 letter-spacing 2
    lv_label_set_text(s_rec_label, "REC");

    // 大计时（原型 #rec-time 56px，居中）
    s_timer_lab = lv_label_create(wrap);
    ui_theme_apply_text(s_timer_lab, FONT_TIMER, UI_COLOR_TEXT_PRIMARY);
    lv_label_set_text(s_timer_lab, "00:00");

    // 电平条（原型 #rec-bars：区高 56、间距 3、底对齐；宽度随内容整体居中）
    lv_obj_t *bars = lv_obj_create(wrap);
    lv_obj_set_size(bars, LV_SIZE_CONTENT, REC_BAR_AREA_H);
    lv_obj_set_style_bg_opa(bars, 0, 0);
    lv_obj_set_style_border_width(bars, 0, 0);
    lv_obj_set_style_pad_all(bars, 0, 0);
    lv_obj_set_flex_flow(bars, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bars, REC_BAR_GAP, 0);
    // cross 必须 END：基线固定在容器底，不随电平漂移（#21）
    lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_END);
    lv_obj_set_scrollable(bars, false);
    for (uint8_t i = 0; i < REC_BARS; i++) {
        s_bars[i] = lv_obj_create(bars);
        lv_obj_set_size(s_bars[i], REC_BAR_W, REC_BAR_MIN_H);
        lv_obj_set_style_bg_color(s_bars[i], UI_COLOR_RECORDING, 0);
        lv_obj_set_style_bg_opa(s_bars[i], REC_BAR_OPA, 0);
        lv_obj_set_style_radius(s_bars[i], 3, 0);
        lv_obj_set_style_border_width(s_bars[i], 0, 0);
        lv_obj_set_style_pad_all(s_bars[i], 0, 0);
        lv_obj_set_scrollable(s_bars[i], false);
        lv_obj_set_clickable(s_bars[i], false);
    }

    // 标记点文字行（原型 #rec-marks：琥珀 10px，gap 6 换行居中，min-height 14）
    s_marks_box = lv_obj_create(wrap);
    lv_obj_set_size(s_marks_box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(s_marks_box, REC_MARK_MIN_H, 0);
    lv_obj_set_style_bg_opa(s_marks_box, 0, 0);
    lv_obj_set_style_border_width(s_marks_box, 0, 0);
    lv_obj_set_style_pad_all(s_marks_box, 0, 0);
    lv_obj_set_flex_flow(s_marks_box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(s_marks_box, REC_MARK_GAP, 0);
    lv_obj_set_style_pad_row(s_marks_box, REC_MARK_GAP, 0);
    lv_obj_set_flex_align(s_marks_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_marks_box, false);

    // 操作区（原型 .rec-ops：暂停 / 标记 / 按住停止 三并排，gap 12）
    lv_obj_t *ops = lv_obj_create(wrap);
    lv_obj_set_size(ops, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(ops, REC_OPS_MARGIN_TOP, 0);
    lv_obj_set_style_bg_opa(ops, 0, 0);
    lv_obj_set_style_border_width(ops, 0, 0);
    lv_obj_set_style_pad_all(ops, 0, 0);
    lv_obj_set_style_pad_column(ops, REC_OPS_GAP, 0);
    lv_obj_set_flex_flow(ops, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ops, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(ops, false);

    s_pause_btn = op_btn_create(ops, "暂停", "或双击功能键", pause_btn_event, &s_pause_lab);
    s_mark_btn = op_btn_create(ops, "标记", "或长按功能键", mark_btn_event, NULL);

    // 按住停止（原型 #stop-hold：深红底红边浅红字，min-width 104，800ms 填充）。
    // 与左两钮同一 REC_OP_H 固定高 + 零 padding：进度填充须覆盖边框内整个按钮面
    //（原型 inset 0）——内容自适应高度会让填充的 LV_PCT(100) 高度循环求值而塌陷
    s_hold_area = lv_obj_create(ops);
    lv_obj_set_size(s_hold_area, LV_SIZE_CONTENT, REC_OP_H);
    lv_obj_set_style_min_width(s_hold_area, REC_HOLD_MIN_W, 0);
    lv_obj_set_style_bg_color(s_hold_area, UI_COLOR_REC_BANNER_BG, 0);
    lv_obj_set_style_bg_opa(s_hold_area, UI_OPA_REC_BANNER_BG, 0); // 深红底（§3 同横幅）
    lv_obj_set_style_border_color(s_hold_area, UI_COLOR_RECORDING, 0);
    lv_obj_set_style_border_width(s_hold_area, 1, 0);
    lv_obj_set_style_radius(s_hold_area, UI_RADIUS_LG, 0);
    lv_obj_set_style_pad_all(s_hold_area, 0, 0);
    lv_obj_set_scrollable(s_hold_area, false);
    lv_obj_set_clickable(s_hold_area, true);
    s_hold_fill = lv_obj_create(s_hold_area);
    lv_obj_set_size(s_hold_fill, 0, LV_PCT(100));
    lv_obj_align(s_hold_fill, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_hold_fill, UI_COLOR_RECORDING, 0);
    lv_obj_set_style_bg_opa(s_hold_fill, REC_HOLD_FILL_OPA, 0);
    lv_obj_set_style_border_width(s_hold_fill, 0, 0);
    lv_obj_set_style_radius(s_hold_fill, UI_RADIUS_LG, 0);
    lv_obj_set_style_pad_all(s_hold_fill, 0, 0);
    lv_obj_set_scrollable(s_hold_fill, false);
    lv_obj_set_clickable(s_hold_fill, false);
    lv_obj_t *hold_lab = lv_label_create(s_hold_area);
    ui_theme_apply_text(hold_lab, FONT_SUBTITLE, UI_COLOR_RECORDING_TEXT);
    lv_label_set_text(hold_lab, "按住停止");
    lv_obj_center(hold_lab);
    // LVGL 9 add_event_cb 过滤参为单个事件码：按位或会注册到不存在的码上
    // 导致事件永不触发（M5.3 实机按住停止无响应根因）——逐码注册
    lv_obj_add_event_cb(s_hold_area, hold_area_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_hold_area, hold_area_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_hold_area, hold_area_event, LV_EVENT_PRESS_LOST, NULL);

    // 底部提示（原型 .rec-hint：自动熄屏说明 + 功能键停止路径）
    lv_obj_t *hint = lv_label_create(wrap);
    ui_theme_apply_text(hint, FONT_TINY, UI_COLOR_TEXT_SECONDARY);
    lv_obj_set_style_margin_top(hint, REC_HINT_MARGIN_TOP, 0);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "10s 无操作自动熄屏，录音继续 · 停止 = 功能键单击 / 按住上方按钮");

    // 数据轮询（创建即暂停，show 时 resume）
    s_poll_timer = lv_timer_create(rec_poll, REC_POLL_MS, NULL);
    lv_timer_pause(s_poll_timer);
}

void scr_rec_show(bool show)
{
    if (s_screen == NULL) {
        return;
    }
    board_display_lock(0);
    if (show) {
        screen_pwr_set_on(true); // 熄屏直接开始录音时先点亮（ux-device §1 含熄屏）
        s_prev_screen = lv_screen_active();
        // 复位会话可视化状态并同步当前 recorder 状态（主页横幅进入时可能已暂停）
        memset(s_history, 0, sizeof(s_history));
        s_hist_head = 0;
        s_last_mark_count = UINT32_MAX;
        hold_reset();
        bars_render_flat();
        rec_state_apply(buzz_recorder_state() == BUZZ_REC_STATE_PAUSED);
        lv_label_set_text(s_pause_lab,
                          buzz_recorder_state() == BUZZ_REC_STATE_PAUSED ? "继续" : "暂停");
        marks_render();
        s_shown = true;
        lv_screen_load(s_screen);
        lv_timer_resume(s_poll_timer);
    } else {
        s_shown = false;
        lv_timer_pause(s_poll_timer);
        lv_anim_delete(s_rec_dot, pulse_cb);
        s_pulse_started = false;
        if (s_prev_screen != NULL) {
            lv_screen_load(s_prev_screen);
        }
    }
    board_display_unlock();
}

void scr_rec_on_rec_event(buzz_rec_evt_t evt)
{
    switch (evt) {
    case BUZZ_REC_EVT_STARTED:
        scr_rec_show(true);
        break;
    case BUZZ_REC_EVT_STOPPED:
    case BUZZ_REC_EVT_AUTO_STOPPED:
    case BUZZ_REC_EVT_ERROR:
        scr_rec_show(false);
        break;
    default:
        break;
    }
}

void scr_rec_set_no_card(bool no_card)
{
    if (s_no_card_bar != NULL) {
        board_display_lock(0);
        lv_obj_set_hidden(s_no_card_bar, !no_card);
        board_display_unlock();
    }
}

// 宿主仿真/调试：读操作区按钮中心（屏幕坐标），供脚本化指针经真实 indev 命中；
// 页面未显示返回 false。op：0=暂停/继续 1=标记 2=按住停止
bool scr_rec_debug_op_center(uint8_t op, int32_t *x, int32_t *y)
{
    lv_obj_t *obj = op == 0u ? s_pause_btn : op == 1u ? s_mark_btn : s_hold_area;
    if (!s_shown || obj == NULL || x == NULL || y == NULL) {
        return false;
    }
    board_display_lock(0);
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    *x = (area.x1 + area.x2) / 2;
    *y = (area.y1 + area.y2) / 2;
    board_display_unlock();
    return true;
}
