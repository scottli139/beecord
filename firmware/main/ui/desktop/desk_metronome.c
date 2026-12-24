// Beecord 2.16 W5 机械风节拍器详情页与入口卡模型实现（对齐 prototype/desktop-2.16.html 节拍器 W5 场景、
// ux-desktop-2.16.md §4.9 与 DESIGN_SYSTEM.md §3A.3）。仅 2.16 与桌面 sim 编译。
#include "desk_metronome.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio/buzz_recorder.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "metronome_runtime.h"
#include "ota_overlay.h"
#include "screen_pwr.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_toast.h"
#include "widget_icons.h"
#ifdef BEECORD_HAS_MED
#include "desk_med.h"
#endif
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

#define METRO_PI_F 3.14159265358979323846f
#define METRO_STEP_PERIOD_MS 33u
#define METRO_BLOCKED_OPA ((lv_opa_t)122)
#define METRO_DIS_OPA ((lv_opa_t)107)

static lv_obj_t *s_root;
static lv_obj_t *s_head;
static lv_obj_t *s_back_btn;
static lv_obj_t *s_back_icon;
static lv_obj_t *s_back_label;
static lv_obj_t *s_head_right;
static lv_obj_t *s_vol_btn;
static lv_obj_t *s_vol_pill;
static lv_obj_t *s_vol_label;
static lv_obj_t *s_rec_btn;
static lv_obj_t *s_rec_pill;
static lv_obj_t *s_rec_pill_icon;
static lv_obj_t *s_rec_pill_label;

static lv_obj_t *s_wrap;
static lv_obj_t *s_stage;
static lv_obj_t *s_window;
static lv_obj_t *s_plate;
static lv_obj_t *s_slot;
static lv_obj_t *s_ticks[METRONOME_SCALE_COUNT];
static lv_obj_t *s_rod;
static lv_obj_t *s_weight;
static lv_obj_t *s_pivot_cap;

static lv_obj_t *s_readout;
static lv_obj_t *s_bpm_box;
static lv_obj_t *s_bpm_label;
static lv_obj_t *s_term_row;
static lv_obj_t *s_unit_label;
static lv_obj_t *s_term_label;
static lv_obj_t *s_dots_row;
static lv_obj_t *s_bell_icon;
static lv_obj_t *s_dots_box;
static lv_obj_t *s_dots[6];

static lv_obj_t *s_crown_btn;
static lv_obj_t *s_crown_ring;
static lv_obj_t *s_crown_spokes[12];
static lv_obj_t *s_crown_cap;
static lv_obj_t *s_crown_label;

static lv_obj_t *s_fb;
static lv_obj_t *s_run_dot;
static lv_obj_t *s_fb_label;
static lv_obj_t *s_bpm_row;
static lv_obj_t *s_bpm_btns[4];
static lv_obj_t *s_bpm_labels[4];
static lv_obj_t *s_meter_row;
static lv_obj_t *s_meter_btns[5];
static lv_obj_t *s_meter_labels[5];

static lv_timer_t *s_step_timer;
static bool s_created;
static uint32_t s_step_calls;

static lv_point_precise_t s_rod_pts[2];
static lv_point_precise_t s_spoke_pts[12][2];

// 脏检查缓存（0xFF / -1 作强制刷新哨兵）
static int16_t s_win_y_cache = -1;
static int16_t s_crown_y_cache = -1;
static int32_t s_rod_x_cache = -1;
static int32_t s_rod_y_cache = -1;
static int32_t s_wt_x_cache = -1;
static int32_t s_wt_y_cache = -1;
static uint8_t s_bpm_dis_cache[4] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu };
static uint8_t s_meter_on_cache[5] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu };
static uint8_t s_dot_key_cache[6] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu };
static int16_t s_bell_on_cache = -1;
static int16_t s_crown_key_cache = -1; // bit0 running、bit1 blocked
static int16_t s_crown_text_cache = -1;
static uint8_t s_fb_cls_cache = 0xFFu;
static uint8_t s_run_dot_vis_cache = 0xFFu;

#ifndef ESP_PLATFORM
static bool s_sim_frozen_phase;
static float s_sim_frozen_value;
#endif

static void render_now(bool force);

static uint64_t metro_now_us(void)
{
#ifdef ESP_PLATFORM
    return (uint64_t)esp_timer_get_time();
#else
    return (uint64_t)lv_tick_get() * 1000ULL;
#endif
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

static void plain_box(lv_obj_t *o)
{
    lv_obj_set_style_bg_opa(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
}

// 统一守卫：任一非允许条件成立返回非 NONE 的停止原因（录音优先于其他打断原因）。
static metronome_stop_reason_t metro_guard_block_reason(void)
{
    if (metronome_app_rec_busy()) {
        return METRONOME_STOP_RECORDING;
    }
    if (screen_pwr_is_off()) {
        return METRONOME_STOP_SCREEN_OFF;
    }
    if (desk_shell_current() != DESK_PAGE_METRONOME || desk_rec_is_active()) {
        return METRONOME_STOP_LEAVE_PAGE;
    }
#ifdef BEECORD_HAS_MED
    if (desk_med_overlay_is_visible()) {
        return METRONOME_STOP_MED_REMINDER;
    }
#endif
    if (desk_overlay_is_blocking() || ui_ota_overlay_is_visible() || ui_toast_is_visible()) {
        return METRONOME_STOP_OVERLAY;
    }
    const uint8_t pct = desk_shell_power_pct();
    if (pct != 0xFFu && pct < 10u) {
        return METRONOME_STOP_OVERLAY;
    }
    return METRONOME_STOP_NONE;
}

static void sync_step_timer(bool want_run)
{
    if (s_step_timer == NULL) {
        return;
    }
    if (want_run) {
        if (lv_timer_get_paused(s_step_timer)) {
            lv_timer_resume(s_step_timer);
            lv_timer_reset(s_step_timer);
        }
    } else if (!lv_timer_get_paused(s_step_timer)) {
        lv_timer_pause(s_step_timer);
    }
}

static void reset_caches(void)
{
    for (uint8_t i = 0; i < 4u; i++) s_bpm_dis_cache[i] = 0xFFu;
    for (uint8_t i = 0; i < 5u; i++) s_meter_on_cache[i] = 0xFFu;
    for (uint8_t i = 0; i < 6u; i++) s_dot_key_cache[i] = 0xFFu;
    s_bell_on_cache = -1;
    s_crown_key_cache = -1;
    s_crown_text_cache = -1;
    s_fb_cls_cache = 0xFFu;
    s_run_dot_vis_cache = 0xFFu;
}

// ---------- 动态帧绘制（33ms 步进与普通 render 共用；零对象增删） ----------

static void compute_visual(const metronome_model_t *m, float *phase, float *angle,
                           uint8_t *bidx)
{
    float ph = 0.0f, ang = 0.0f;
    uint8_t b = 0u;
    if (m->state == METRONOME_STATE_RUNNING) {
        (void)metronome_app_get_visual(metro_now_us(), &ph, &b, &ang);
#ifndef ESP_PLATFORM
        if (s_sim_frozen_phase) {
            ph = s_sim_frozen_value;
            ang = metronome_pendulum_angle_deg(ph);
            b = metronome_beat_index_at_phase(ph, 0u, m->beats_per_bar);
        }
#endif
    }
    if (phase != NULL) *phase = ph;
    if (angle != NULL) *angle = ang;
    if (bidx != NULL) *bidx = b;
}

static void paint_pendulum_and_dots(const metronome_model_t *m, float angle, uint8_t bidx,
                                    bool force)
{
    if (s_window == NULL) {
        return;
    }
    if (force) {
        s_rod_x_cache = -1;
        s_wt_x_cache = -1;
        for (uint8_t i = 0; i < 6u; i++) s_dot_key_cache[i] = 0xFFu;
    }

    const float rad = angle * METRO_PI_F / 180.0f;
    const float sn = sinf(rad);
    const float cs = cosf(rad);
    const float win_y = metronome_scale_window_y(m->bpm);
    const float r = METRONOME_PIVOT_Y - win_y;

    const int32_t tx = (int32_t)lrintf(METRONOME_PIVOT_X + METRONOME_ROD_LEN * sn);
    const int32_t ty = (int32_t)lrintf(METRONOME_PIVOT_Y - METRONOME_ROD_LEN * cs);
    if (s_rod != NULL && (s_rod_x_cache != tx || s_rod_y_cache != ty)) {
        s_rod_pts[0].x = METRONOME_PIVOT_X;
        s_rod_pts[0].y = METRONOME_PIVOT_Y;
        s_rod_pts[1].x = (lv_value_precise_t)tx;
        s_rod_pts[1].y = (lv_value_precise_t)ty;
        lv_line_set_points_mutable(s_rod, s_rod_pts, 2);
        lv_obj_set_pos(s_rod, 0, 0);
        s_rod_x_cache = tx;
        s_rod_y_cache = ty;
    }

    const int32_t wx = (int32_t)lrintf(METRONOME_PIVOT_X + r * sn) - 10;
    const int32_t wy = (int32_t)lrintf(METRONOME_PIVOT_Y - r * cs) - 6;
    if (s_weight != NULL && (s_wt_x_cache != wx || s_wt_y_cache != wy)) {
        lv_obj_set_pos(s_weight, wx, wy);
        s_wt_x_cache = wx;
        s_wt_y_cache = wy;
    }

    // 拍点圆：accent_first 首拍 14px 大圆其余 10px；无铃全 10px。当前拍点亮实心，其余空心灰环。
    const bool running = m->state == METRONOME_STATE_RUNNING;
    const uint8_t n = m->beats_per_bar > 6u ? 6u : m->beats_per_bar;
    for (uint8_t i = 0; i < 6u; i++) {
        if (i >= n) {
            if (s_dot_key_cache[i] != 0xFEu) {
                set_hidden(s_dots[i], true);
                s_dot_key_cache[i] = 0xFEu;
            }
            continue;
        }
        const uint8_t big = (m->accent_first != 0u && i == 0u) ? 1u : 0u;
        const uint8_t cur = (running && i == bidx) ? 1u : 0u;
        const uint8_t key = (uint8_t)(big | (cur << 1));
        if (s_dot_key_cache[i] == key) {
            continue; // 拍序号未变时零样式写
        }
        lv_obj_t *dot = s_dots[i];
        const int32_t d = big ? 14 : 10;
        lv_obj_set_size(dot, d, d);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(dot, 2, 0);
        lv_obj_set_style_border_color(dot, cur ? D_ACCENT : D_CONTROL_BORDER, 0);
        lv_obj_set_style_bg_color(dot, D_ACCENT, 0);
        lv_obj_set_style_bg_opa(dot, cur ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        set_hidden(dot, false);
        s_dot_key_cache[i] = key;
    }
}

static void paint_feedback(const metronome_model_t *m, bool rec_busy, uint8_t bidx)
{
    char txt[160];
    uint8_t cls = 0u; // 0 normal, 1 warn, 2 danger
    const bool running = m->state == METRONOME_STATE_RUNNING;

    if (rec_busy) {
        snprintf(txt, sizeof(txt), "%s", "录音中不可使用节拍器");
        cls = 1u;
    } else if (m->audio_error != 0u) {
        snprintf(txt, sizeof(txt), "%s", "音频打开失败，请重试");
        cls = 2u;
    } else if (running) {
        snprintf(txt, sizeof(txt), "运行中 · 第 %u 拍，共 %u 拍 · 熄屏即停",
                 (unsigned)(bidx + 1u), (unsigned)m->beats_per_bar);
        cls = 0u;
    } else if (m->stop_reason == METRONOME_STOP_RECORDING) {
        snprintf(txt, sizeof(txt), "%s", "已停止 · 因录音中断，未自动恢复");
    } else if (m->stop_reason == METRONOME_STOP_SCREEN_OFF) {
        snprintf(txt, sizeof(txt), "%s", "已停止 · 因熄屏中断");
    } else if (m->stop_reason == METRONOME_STOP_MED_REMINDER) {
        snprintf(txt, sizeof(txt), "%s", "已停止 · 因提醒中断");
    } else if (m->stop_reason == METRONOME_STOP_BEEP_PREEMPT ||
               m->stop_reason == METRONOME_STOP_OVERLAY) {
        snprintf(txt, sizeof(txt), "%s", "已停止 · 打断后未自动恢复");
    } else {
        snprintf(txt, sizeof(txt), "%s",
                 m->accent_first != 0u ? "拖刻度调速 · 首拍敲铃 · 录音时不可用"
                                       : "拖刻度调速 · 无铃纯拍 · 录音时不可用");
    }

    if (s_fb_cls_cache != cls) {
        lv_obj_set_style_bg_color(s_fb, cls == 1u ? D_NOTICE_BG
                                      : (cls == 2u ? D_DANGER_BG : D_CARD),
                                  0);
        lv_obj_set_style_bg_opa(s_fb, cls == 0u ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        ui_theme_apply_text(s_fb_label, FONT_MED_PLAN,
                            cls == 1u ? D_NOTICE_TEXT : (cls == 2u ? D_DANGER_TEXT : D_TEXT2));
        s_fb_cls_cache = cls;
    }
    const uint8_t run_vis = running ? 1u : 0u;
    if (s_run_dot_vis_cache != run_vis) {
        set_hidden(s_run_dot, !running);
        s_run_dot_vis_cache = run_vis;
    }
    set_text(s_fb_label, txt);
}

static void render_now(bool force)
{
    if (!s_created || s_root == NULL || s_stage == NULL) {
        return;
    }
    if (force) {
        reset_caches();
        s_rod_x_cache = -1;
        s_wt_x_cache = -1;
    }

    const metronome_model_t m = metronome_app_model();
    const bool rec_busy = metronome_app_rec_busy();
    const bool running = m.state == METRONOME_STATE_RUNNING;
    float phase = 0.0f, angle = 0.0f;
    uint8_t bidx = 0u;
    compute_visual(&m, &phase, &angle, &bidx);
    (void)phase;

    // 页头录音胶囊（与汉诺塔相同样式：点击只看会话不停录）
    const buzz_rec_state_t rst = buzz_recorder_state();
    set_hidden(s_rec_btn, rst == BUZZ_REC_STATE_IDLE);
    if (rst != BUZZ_REC_STATE_IDLE) {
        char dur[16];
        ui_format_duration(buzz_recorder_elapsed_ms(), dur, sizeof(dur));
        char rb[24];
        snprintf(rb, sizeof(rb), rst == BUZZ_REC_STATE_PAUSED ? "暂停 %s" : "录音 %s", dur);
        set_text(s_rec_pill_label, rb);
    }

    // 页头音量胶囊（视觉 34px、热区 48px）
    char vb[32];
    snprintf(vb, sizeof(vb), "音量 %s", metronome_model_vol_label(m.vol));
    set_text(s_vol_label, vb);

    // 大号 BPM 读数与速度术语
    char nb[16];
    snprintf(nb, sizeof(nb), "%u", (unsigned)m.bpm);
    set_text(s_bpm_label, nb);
    set_text(s_term_label, metronome_model_tempo_term(m.bpm));

    // 小铃图标颜色（accent_first=false 时转灰）
    const int16_t bell_on = m.accent_first != 0u ? 1 : 0;
    if (s_bell_on_cache != bell_on || force) {
        desk_icon_update(s_bell_icon, DESK_ICON_BELL, 18,
                         bell_on ? D_ACCENT : D_CONTROL_BORDER);
        s_bell_on_cache = bell_on;
    }

    // 发条旋钮主钮：开始/重试 亮琥珀；停止 浅底＋琥珀描边；录音阻断降透明但仍可点击解释
    const int16_t ck = (running ? 1 : 0) | ((rec_busy && !running) ? 2 : 0);
    if (s_crown_key_cache != ck || force) {
        if (running) {
            lv_obj_set_style_bg_color(s_crown_cap, D_NOTICE_BG, 0);
            lv_obj_set_style_border_color(s_crown_cap, D_ACCENT, 0);
            lv_obj_set_style_border_width(s_crown_cap, 2, 0);
            lv_obj_set_style_text_color(s_crown_label, D_NOTICE_TEXT, 0);
        } else {
            lv_obj_set_style_bg_color(s_crown_cap, D_ACTION, 0);
            lv_obj_set_style_border_width(s_crown_cap, 0, 0);
            lv_obj_set_style_text_color(s_crown_label, D_ON_ACTION, 0);
        }
        lv_obj_set_style_opa(s_crown_btn, ck & 2 ? METRO_BLOCKED_OPA : LV_OPA_COVER, 0);
        s_crown_key_cache = ck;
    }
    const int16_t ctext = running ? 1 : (m.audio_error != 0u ? 2 : 0);
    if (s_crown_text_cache != ctext || force) {
        set_text(s_crown_label, running ? "停止" : (m.audio_error != 0u ? "重试" : "开始"));
        s_crown_text_cache = ctext;
    }

    // BPM 微调按钮：原生 LV_STATE_DISABLED（lv_obj_set_disabled），不派点击
    static const int8_t deltas[4] = { -10, -1, 1, 10 };
    for (uint8_t i = 0; i < 4u; i++) {
        const bool dis = (deltas[i] < 0 && m.bpm <= METRONOME_BPM_MIN) ||
                         (deltas[i] > 0 && m.bpm >= METRONOME_BPM_MAX);
        if (lv_obj_is_disabled(s_bpm_btns[i]) != dis) {
            lv_obj_set_disabled(s_bpm_btns[i], dis);
        }
        const uint8_t dk = dis ? 1u : 0u;
        if (s_bpm_dis_cache[i] != dk) {
            lv_obj_set_style_opa(s_bpm_btns[i], dis ? METRO_DIS_OPA : LV_OPA_COVER, 0);
            s_bpm_dis_cache[i] = dk;
        }
    }

    // 铃拉杆五档按钮：选中态恒恰好 1 个
    static const uint8_t levers[5] = { 0, 2, 3, 4, 6 };
    for (uint8_t i = 0; i < 5u; i++) {
        const bool active = (i == 0u) ? (m.accent_first == 0u)
                                      : (m.accent_first != 0u && m.beats_per_bar == levers[i]);
        const uint8_t ak = active ? 1u : 0u;
        if (s_meter_on_cache[i] != ak || force) {
            lv_obj_set_style_bg_color(s_meter_btns[i], active ? D_ACTION : D_CARD2, 0);
            lv_obj_set_style_bg_opa(s_meter_btns[i], LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(s_meter_labels[i],
                                        active ? D_ON_ACTION : D_TEXT, 0);
            s_meter_on_cache[i] = ak;
        }
    }

    paint_pendulum_and_dots(&m, angle, bidx, force);
    paint_feedback(&m, rec_busy, bidx);
}

// ---------- 交互事件 ----------

static void back_clicked(lv_event_t *e)
{
    (void)e;
    if (screen_pwr_is_off()) {
        return;
    }
    metronome_app_leave_page();
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void rec_cap_clicked(lv_event_t *e)
{
    (void)e;
    if (screen_pwr_is_off()) {
        return;
    }
    metronome_app_leave_page(); // 离开详情页即停；不在胶囊上停录
    desk_rec_show(true);        // 仅查看录音会话
}

static void vol_clicked(lv_event_t *e)
{
    (void)e;
    if (screen_pwr_is_off()) {
        return;
    }
    metronome_app_cycle_vol();
    render_now(false);
}

static void crown_clicked(lv_event_t *e)
{
    (void)e;
    if (screen_pwr_is_off()) {
        return;
    }
    const metronome_model_t m = metronome_app_model();
    if (m.state == METRONOME_STATE_RUNNING) {
        metronome_app_stop(METRONOME_STOP_USER);
        sync_step_timer(false);
    } else {
        (void)metronome_app_start();
#ifndef ESP_PLATFORM
        metronome_app_sim_pump(metro_now_us());
#endif
        // 录音阻断或开前取消时模型未运行，不恢复步进定时器
        const metronome_model_t after = metronome_app_model();
        sync_step_timer(after.state == METRONOME_STATE_RUNNING &&
                        metro_guard_block_reason() == METRONOME_STOP_NONE);
    }
    render_now(false);
}

static void bpm_btn_clicked(lv_event_t *e)
{
    if (screen_pwr_is_off()) {
        return;
    }
    lv_obj_t *btn = lv_event_get_current_target(e);
    if (btn != NULL && lv_obj_is_disabled(btn)) {
        return; // 原生禁用双保险：不派点击
    }
    const int32_t delta = (int32_t)(intptr_t)lv_event_get_user_data(e);
    metronome_app_adjust_bpm(delta);
    render_now(false);
}

static void meter_btn_clicked(lv_event_t *e)
{
    if (screen_pwr_is_off()) {
        return;
    }
    const uint8_t lever = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    metronome_app_set_meter_button(lever);
    render_now(false);
}

static void window_touch_cb(lv_event_t *e)
{
    if (screen_pwr_is_off()) {
        return;
    }
    lv_indev_t *indev = lv_event_get_indev(e);
    if (indev == NULL) {
        indev = lv_indev_active();
    }
    if (indev == NULL || s_window == NULL) {
        return;
    }
    lv_point_t pt = { 0, 0 };
    lv_indev_get_point(indev, &pt);
    lv_area_t wa;
    lv_obj_get_coords(s_window, &wa); // s_window border=0 pad=0：wa.y1 即窗内容顶
    const float win_y = (float)((int32_t)pt.y - (int32_t)wa.y1);
    const uint16_t bpm = metronome_bpm_from_window_y(win_y);
    const metronome_model_t m = metronome_app_model();
    if (bpm != m.bpm) {
        metronome_app_set_bpm((int32_t)bpm);
        render_now(false);
    }
}

// ---------- 33ms 步进定时器（平时恒 paused，停止/离页/熄屏/浮层/换肤即暂停） ----------

static void step_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    s_step_calls++;
#ifndef ESP_PLATFORM
    metronome_app_sim_pump(metro_now_us());
#endif
    const metronome_model_t m = metronome_app_model();
    const metronome_stop_reason_t block = metro_guard_block_reason();
    if (m.state != METRONOME_STATE_RUNNING || block != METRONOME_STOP_NONE) {
        if (m.state == METRONOME_STATE_RUNNING) {
            if (block == METRONOME_STOP_LEAVE_PAGE) {
                metronome_app_leave_page();
            } else {
                metronome_app_stop(block);
            }
        }
        sync_step_timer(false);
        render_now(false);
        return;
    }
    float phase = 0.0f, angle = 0.0f;
    uint8_t bidx = 0u;
    compute_visual(&m, &phase, &angle, &bidx);
    (void)phase;
    paint_pendulum_and_dots(&m, angle, bidx, false);
    paint_feedback(&m, false, bidx);
}

// ---------- 入口五槽贴纸卡模型 ----------

void desk_metronome_fill_wcard_model(wcard_model_t *m, char *state, size_t state_cap,
                                     char *sub, size_t sub_cap,
                                     char *pill, size_t pill_cap,
                                     char *desc, size_t desc_cap)
{
    if (m == NULL) {
        return;
    }
    const metronome_model_t cur = metronome_app_model();
    const bool rec_busy = metronome_app_rec_busy();
    snprintf(pill, pill_cap, "%s", cur.accent_first != 0u ? "" : "无铃");
    if (cur.accent_first != 0u) {
        snprintf(pill, pill_cap, "%u 拍", (unsigned)cur.beats_per_bar);
    }
    snprintf(state, state_cap, "%u", (unsigned)cur.bpm);
    snprintf(sub, sub_cap, "%s", "BPM");
    if (rec_busy) {
        snprintf(desc, desc_cap, "%s", "录音中不可使用 · 可调参数");
    } else if (cur.accent_first != 0u) {
        snprintf(desc, desc_cap, "%s", "首拍敲铃 · 录音时不可用");
    } else {
        snprintf(desc, desc_cap, "%s", "无铃纯拍 · 录音时不可用");
    }

    memset(m, 0, sizeof(*m));
    m->badge = WCARD_BADGE_MINT;
    m->icon = &wicon_st_metro_40;
    m->title = "节拍器";
    m->pill = pill;
    m->big = state;
    m->sub = sub;
    m->desc = desc;
    m->visual.kind = WCARD_VIS_BEATS;
    m->visual.beat_count = cur.beats_per_bar;
    m->visual.beat_accent = cur.accent_first;
}

uint32_t desk_metronome_card_sig(void)
{
    const metronome_model_t cur = metronome_app_model();
    uint32_t h = 2166136261u;
    const uint8_t bytes[5] = {
        (uint8_t)(cur.bpm & 0xFFu), (uint8_t)((cur.bpm >> 8) & 0xFFu), cur.beats_per_bar,
        (uint8_t)(cur.accent_first | (metronome_app_rec_busy() ? 0x80u : 0u)), 0u,
    };
    for (uint32_t i = 0; i < 4u; i++) {
        h ^= bytes[i];
        h *= 16777619u;
    }
    return h;
}

// ---------- 创建、主题与模型泵 ----------

static lv_obj_t *make_text_btn(lv_obj_t *parent, const char *txt, lv_obj_t **label_out,
                               lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_size(btn, 0, DESK_TOUCH_MIN);
    lv_obj_set_flex_grow(btn, 1);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *l = lv_label_create(btn);
    lv_obj_set_style_pad_all(l, 0, 0);
    lv_obj_set_clickable(l, false);
    lv_label_set_text(l, txt);
    ui_theme_apply_text(l, FONT_BODY_STRONG, D_TEXT);
    *label_out = l;
    return btn;
}

static lv_obj_t *plain_child(lv_obj_t *parent, int32_t w, int32_t h, int32_t x, int32_t y)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    plain_box(o);
    return o;
}

void desk_metronome_create(lv_obj_t *page)
{
    if (s_created) {
        return;
    }
    metronome_app_init();
    s_root = page;

    // ---------- 页头：左返回，右音量胶囊＋（录音时）红色录音胶囊 ----------
    s_head = lv_obj_create(page);
    lv_obj_set_size(s_head, LV_PCT(100), desk_theme_page_head_height());
    plain_box(s_head);
    lv_obj_set_style_pad_hor(s_head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_column(s_head, 8, 0);
    lv_obj_set_flex_flow(s_head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    s_back_btn = lv_obj_create(s_head);
    lv_obj_set_size(s_back_btn, LV_SIZE_CONTENT, desk_theme_page_head_height());
    plain_box(s_back_btn);
    lv_obj_set_style_pad_column(s_back_btn, 3, 0);
    lv_obj_set_flex_flow(s_back_btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_back_btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(s_back_btn, true);
    lv_obj_add_event_cb(s_back_btn, back_clicked, LV_EVENT_CLICKED, NULL);
    s_back_icon = desk_symbol_create(s_back_btn, LV_SYMBOL_LEFT, &lv_font_montserrat_16, D_ACCENT);
    lv_obj_set_width(s_back_icon, 16);
    lv_obj_set_style_text_align(s_back_icon, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_clickable(s_back_icon, false);
    s_back_label = lv_label_create(s_back_btn);
    lv_obj_set_clickable(s_back_label, false);
    lv_label_set_text(s_back_label, "小组件");
    ui_theme_apply_text(s_back_label, FONT_SUBTITLE, D_ACCENT);

    s_head_right = lv_obj_create(s_head);
    lv_obj_set_size(s_head_right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    plain_box(s_head_right);
    lv_obj_set_style_pad_column(s_head_right, 8, 0);
    lv_obj_set_flex_flow(s_head_right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_head_right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    s_vol_btn = lv_obj_create(s_head_right);
    lv_obj_set_size(s_vol_btn, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
    plain_box(s_vol_btn);
    lv_obj_set_style_radius(s_vol_btn, 0, 0);
    lv_obj_set_flex_flow(s_vol_btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_vol_btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(s_vol_btn, true);
    lv_obj_add_event_cb(s_vol_btn, vol_clicked, LV_EVENT_CLICKED, NULL);

    s_vol_pill = lv_obj_create(s_vol_btn);
    lv_obj_set_size(s_vol_pill, LV_SIZE_CONTENT, 34);
    plain_box(s_vol_pill);
    lv_obj_set_style_radius(s_vol_pill, 10, 0);
    lv_obj_set_style_bg_color(s_vol_pill, D_CARD2, 0);
    lv_obj_set_style_bg_opa(s_vol_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(s_vol_pill, 10, 0);
    lv_obj_set_flex_flow(s_vol_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_vol_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_vol_label = lv_label_create(s_vol_pill);
    lv_obj_set_style_pad_all(s_vol_label, 0, 0);
    lv_obj_set_clickable(s_vol_label, false);
    lv_label_set_text(s_vol_label, "音量 中");
    ui_theme_apply_text(s_vol_label, FONT_BODY_STRONG, D_TEXT);

    s_rec_btn = lv_obj_create(s_head_right);
    lv_obj_set_size(s_rec_btn, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
    plain_box(s_rec_btn);
    lv_obj_set_flex_flow(s_rec_btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_rec_btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(s_rec_btn, true);
    lv_obj_add_event_cb(s_rec_btn, rec_cap_clicked, LV_EVENT_CLICKED, NULL);

    s_rec_pill = lv_obj_create(s_rec_btn);
    lv_obj_set_size(s_rec_pill, LV_SIZE_CONTENT, 34);
    plain_box(s_rec_pill);
    lv_obj_set_style_radius(s_rec_pill, 10, 0);
    lv_obj_set_style_bg_color(s_rec_pill, D_DANGER_BG, 0);
    lv_obj_set_style_bg_opa(s_rec_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(s_rec_pill, 9, 0);
    lv_obj_set_style_pad_column(s_rec_pill, 5, 0);
    lv_obj_set_flex_flow(s_rec_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_rec_pill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_rec_pill_icon = desk_icon_create(s_rec_pill, DESK_ICON_MIC, 14, D_DANGER_TEXT);
    s_rec_pill_label = lv_label_create(s_rec_pill);
    lv_obj_set_clickable(s_rec_pill_label, false);
    lv_obj_set_style_pad_all(s_rec_pill_label, 0, 0);
    ui_theme_apply_text(s_rec_pill_label, FONT_CALLOUT, D_DANGER_TEXT);
    lv_label_set_text(s_rec_pill_label, "录音 00:00");
    set_hidden(s_rec_btn, true);

    // ---------- 内容列：主仪表卡 → 反馈条(32) → BPM 微调行(48) → 铃拉杆行(48)，间距 8 ----------
    s_wrap = lv_obj_create(page);
    lv_obj_set_size(s_wrap, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_wrap, 1);
    plain_box(s_wrap);
    lv_obj_set_style_pad_row(s_wrap, 8, 0);
    lv_obj_set_flex_flow(s_wrap, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_wrap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);

    s_stage = lv_obj_create(s_wrap);
    lv_obj_set_size(s_stage, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_stage, 1);
    plain_box(s_stage);
    lv_obj_set_style_pad_hor(s_stage, 12, 0);
    lv_obj_set_style_pad_ver(s_stage, 0, 0);

    // 左：摆杆刻度窗 144×140（整窗可点按/拖动调速，内部全部装饰零吞点击）
    s_window = lv_obj_create(s_stage);
    lv_obj_set_size(s_window, 144, 140);
    lv_obj_set_pos(s_window, 0, 0);
    plain_box(s_window);
    lv_obj_set_style_radius(s_window, 0, 0);
    lv_obj_set_clickable(s_window, true);
    lv_obj_set_scrollable(s_window, false);
    lv_obj_add_event_cb(s_window, window_touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_window, window_touch_cb, LV_EVENT_PRESSING, NULL);

    s_plate = plain_child(s_window, 76, 112, 34, 4);
    lv_obj_set_style_radius(s_plate, 6, 0);
    lv_obj_set_style_bg_color(s_plate, D_AMBER_SOFT, 0);
    lv_obj_set_style_bg_opa(s_plate, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_plate, 1, 0);
    lv_obj_set_style_border_color(s_plate, D_LINE, 0);

    // 中缝槽（HTML left:37/top:4 相对牌内 padding-box：窗内 x=35+37=72、y=5+4=9）
    s_slot = plain_child(s_window, 2, 104, 72, 9);
    lv_obj_set_style_bg_color(s_slot, D_CONTROL_BORDER, 0);
    lv_obj_set_style_bg_opa(s_slot, (lv_opa_t)128, 0);
    lv_obj_set_style_radius(s_slot, 1, 0);

    // 39 档双排刻度线（与 HTML metScaleMarksHtml 同公式；整数像素 crisp 1px 线）
    for (uint32_t i = 0; i < METRONOME_SCALE_COUNT; i++) {
        const float yf = 13.5f + (float)i * ((float)(METRONOME_SCALE_Y1 - METRONOME_SCALE_Y0) /
                                             (float)(METRONOME_SCALE_COUNT - 1u));
        const int32_t y = (int32_t)floorf(yf + 0.5f);
        const int32_t w = (i % 5u == 0u) ? 14 : (i % 2u == 0u ? 11 : 8);
        const int32_t x = (i % 2u == 0u) ? (69 - w) : 75;
        lv_obj_t *tk = plain_child(s_window, w, 1, x, y);
        lv_obj_set_style_bg_color(tk, D_NOTICE_TEXT, 0);
        lv_obj_set_style_bg_opa(tk, (lv_opa_t)153, 0); // CSS opacity .6
        s_ticks[i] = tk;
    }

    s_rod = lv_line_create(s_window);
    lv_obj_set_size(s_rod, 144, 140);
    lv_obj_set_pos(s_rod, 0, 0);
    lv_obj_set_scrollable(s_rod, false);
    lv_obj_set_clickable(s_rod, false);
    lv_obj_set_style_line_width(s_rod, 3, 0);
    lv_obj_set_style_line_color(s_rod, D_TEXT, 0);
    lv_obj_set_style_line_rounded(s_rod, true, 0);
    s_rod_pts[0].x = METRONOME_PIVOT_X;
    s_rod_pts[0].y = METRONOME_PIVOT_Y;
    s_rod_pts[1].x = METRONOME_PIVOT_X;
    s_rod_pts[1].y = METRONOME_PIVOT_Y - METRONOME_ROD_LEN;
    lv_line_set_points_mutable(s_rod, s_rod_pts, 2);

    s_weight = plain_child(s_window, 20, 12, 62, 71);
    lv_obj_set_style_radius(s_weight, 3, 0);
    lv_obj_set_style_bg_color(s_weight, D_ACTION, 0);
    lv_obj_set_style_bg_opa(s_weight, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_weight, 2, 0);
    lv_obj_set_style_border_color(s_weight, D_TEXT, 0);

    s_pivot_cap = plain_child(s_window, 10, 10, 67, 129);
    lv_obj_set_style_radius(s_pivot_cap, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_pivot_cap, D_TEXT, 0);
    lv_obj_set_style_bg_opa(s_pivot_cap, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_pivot_cap, 2, 0);
    lv_obj_set_style_border_color(s_pivot_cap, D_AMBER_SOFT, 0);

    // 中：BPM 大读数＋速度术语＋小铃/拍点列（136×140，子槽 y=14/74/102 垂直居中）
    s_readout = plain_child(s_stage, 136, 140, 152, 0);

    s_bpm_box = plain_child(s_readout, 136, 56, 0, 14);
    s_bpm_label = lv_label_create(s_bpm_box);
    lv_obj_set_style_pad_all(s_bpm_label, 0, 0);
    lv_obj_set_clickable(s_bpm_label, false);
    lv_label_set_text(s_bpm_label, "120");
    ui_theme_apply_text(s_bpm_label, FONT_TIMER, D_TEXT);
    lv_obj_center(s_bpm_label);

    s_term_row = plain_child(s_readout, 136, 20, 0, 74);
    lv_obj_set_flex_flow(s_term_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_term_row, 8, 0);
    lv_obj_set_flex_align(s_term_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_unit_label = lv_label_create(s_term_row);
    lv_obj_set_style_pad_all(s_unit_label, 0, 0);
    lv_obj_set_clickable(s_unit_label, false);
    lv_label_set_text(s_unit_label, "BPM");
    ui_theme_apply_text(s_unit_label, FONT_BODY_STRONG, D_TEXT2);
    s_term_label = lv_label_create(s_term_row);
    lv_obj_set_style_pad_all(s_term_label, 0, 0);
    lv_obj_set_clickable(s_term_label, false);
    lv_label_set_text(s_term_label, "Allegro");
    ui_theme_apply_text(s_term_label, FONT_BODY_STRONG, D_NOTICE_TEXT);

    s_dots_row = plain_child(s_readout, 136, 24, 0, 102);
    lv_obj_set_flex_flow(s_dots_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_dots_row, 8, 0);
    lv_obj_set_flex_align(s_dots_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_bell_icon = desk_icon_create(s_dots_row, DESK_ICON_BELL, 18, D_ACCENT);

    s_dots_box = plain_child(s_dots_row, LV_SIZE_CONTENT, 24, 0, 0);
    lv_obj_set_flex_flow(s_dots_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_dots_box, 8, 0);
    lv_obj_set_flex_align(s_dots_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    for (uint8_t i = 0; i < 6u; i++) {
        lv_obj_t *dot = lv_obj_create(s_dots_box);
        lv_obj_set_size(dot, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_all(dot, 0, 0);
        lv_obj_set_style_border_width(dot, 2, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_TRANSP, 0);
        lv_obj_set_scrollable(dot, false);
        lv_obj_set_clickable(dot, false);
        s_dots[i] = dot;
    }

    // 右：发条旋钮主钮 110×110（外圆 100×100 + 12 辐条 + 82 内圆盖）
    s_crown_btn = plain_child(s_stage, 110, 110, 296, 0);
    lv_obj_set_style_radius(s_crown_btn, 0, 0);
    lv_obj_set_clickable(s_crown_btn, true);
    lv_obj_add_event_cb(s_crown_btn, crown_clicked, LV_EVENT_CLICKED, NULL);

    s_crown_ring = plain_child(s_crown_btn, 100, 100, 5, 5);
    lv_obj_set_style_radius(s_crown_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_crown_ring, D_AMBER_SOFT, 0);
    lv_obj_set_style_bg_opa(s_crown_ring, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_crown_ring, 1, 0);
    lv_obj_set_style_border_color(s_crown_ring, D_LINE, 0);

    for (uint8_t i = 0; i < 12u; i++) {
        const float a = (float)((int)i * 30 - 90) * METRO_PI_F / 180.0f;
        s_spoke_pts[i][0].x = 55.0f + 43.0f * cosf(a);
        s_spoke_pts[i][0].y = 55.0f + 43.0f * sinf(a);
        s_spoke_pts[i][1].x = 55.0f + 50.0f * cosf(a);
        s_spoke_pts[i][1].y = 55.0f + 50.0f * sinf(a);
        lv_obj_t *sp = lv_line_create(s_crown_btn);
        lv_obj_set_size(sp, 110, 110);
        lv_obj_set_pos(sp, 0, 0);
        lv_obj_set_scrollable(sp, false);
        lv_obj_set_clickable(sp, false);
        lv_obj_set_style_line_width(sp, 2, 0); // 2.5 四舍五入到偶数像素视觉近似在主题里可设 3
        lv_obj_set_style_line_rounded(sp, true, 0);
        lv_line_set_points(sp, s_spoke_pts[i], 2);
        s_crown_spokes[i] = sp;
    }

    s_crown_cap = plain_child(s_crown_btn, 82, 82, 14, 14);
    lv_obj_set_style_radius(s_crown_cap, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_crown_cap, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(s_crown_cap, 255, LV_STATE_PRESSED);
    lv_obj_set_flex_flow(s_crown_cap, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_crown_cap, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_crown_label = lv_label_create(s_crown_cap);
    lv_obj_set_style_pad_all(s_crown_label, 0, 0);
    lv_obj_set_clickable(s_crown_label, false);
    lv_label_set_text(s_crown_label, "开始");
    ui_theme_apply_text(s_crown_label, FONT_DESK_BODY_STRONG, D_ON_ACTION);

    // 反馈条（32px 单行内联、不弹 toast）
    s_fb = lv_obj_create(s_wrap);
    lv_obj_set_size(s_fb, LV_PCT(100), 32);
    plain_box(s_fb);
    lv_obj_set_style_radius(s_fb, 10, 0);
    lv_obj_set_style_pad_hor(s_fb, 10, 0);
    lv_obj_set_style_pad_column(s_fb, 6, 0); // 运行小圆点 margin-right:6px
    lv_obj_set_flex_flow(s_fb, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_fb, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    s_run_dot = plain_child(s_fb, 8, 8, 0, 0);
    lv_obj_set_style_radius(s_run_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_run_dot, D_ACTION, 0);
    lv_obj_set_style_bg_opa(s_run_dot, LV_OPA_COVER, 0);
    lv_obj_set_hidden(s_run_dot, true);

    s_fb_label = lv_label_create(s_fb);
    lv_obj_set_style_pad_all(s_fb_label, 0, 0);
    lv_label_set_long_mode(s_fb_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_fb_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_clickable(s_fb_label, false);
    ui_theme_apply_text(s_fb_label, FONT_MED_PLAN, D_TEXT2);
    lv_label_set_text(s_fb_label, "");

    s_bpm_row = plain_child(s_wrap, LV_PCT(100), DESK_TOUCH_MIN, 0, 0);
    lv_obj_set_style_pad_column(s_bpm_row, 8, 0);
    lv_obj_set_flex_flow(s_bpm_row, LV_FLEX_FLOW_ROW);
    static const char *const bpm_txt[4] = { "-10", "-1", "+1", "+10" };
    static const int8_t bpm_delta[4] = { -10, -1, 1, 10 };
    for (uint8_t i = 0; i < 4u; i++) {
        s_bpm_btns[i] = make_text_btn(s_bpm_row, bpm_txt[i], &s_bpm_labels[i],
                                      bpm_btn_clicked, (void *)(intptr_t)bpm_delta[i]);
    }

    s_meter_row = plain_child(s_wrap, LV_PCT(100), DESK_TOUCH_MIN, 0, 0);
    lv_obj_set_style_pad_column(s_meter_row, 8, 0);
    lv_obj_set_flex_flow(s_meter_row, LV_FLEX_FLOW_ROW);
    static const char *const meter_txt[5] = { "无铃", "2 拍", "3 拍", "4 拍", "6 拍" };
    static const uint8_t meter_lever[5] = { 0, 2, 3, 4, 6 };
    for (uint8_t i = 0; i < 5u; i++) {
        s_meter_btns[i] = make_text_btn(s_meter_row, meter_txt[i], &s_meter_labels[i],
                                        meter_btn_clicked,
                                        (void *)(intptr_t)meter_lever[i]);
    }

    s_step_timer = lv_timer_create(step_timer_cb, METRO_STEP_PERIOD_MS, NULL);
    lv_timer_pause(s_step_timer); // 单例步进定时器平时恒 paused，永不删除

    s_created = true;
    desk_metronome_apply_theme();
}

void desk_metronome_apply_theme(void)
{
    if (!s_created || s_head == NULL) {
        return;
    }
    // 换肤打断运行（离页导航则记 LEAVE_PAGE），任何打断均不自动恢复。
    const metronome_model_t m0 = metronome_app_model();
    if (m0.state == METRONOME_STATE_RUNNING) {
        if (desk_shell_current() != DESK_PAGE_METRONOME) {
            metronome_app_leave_page();
        } else {
            metronome_app_stop(METRONOME_STOP_OVERLAY);
        }
    }
    sync_step_timer(false);

    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_head, desk_theme_page_head_height());
    lv_obj_set_height(s_back_btn, desk_theme_page_head_height());
    ui_theme_apply_text(s_back_label, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    lv_obj_set_style_text_color(s_back_icon, D_ACCENT, 0);

    lv_obj_set_style_bg_color(s_vol_pill, D_CARD2, 0);
    ui_theme_apply_text(s_vol_label, FONT_BODY_STRONG, D_TEXT);
    lv_obj_set_style_bg_color(s_rec_pill, D_DANGER_BG, 0);
    desk_icon_update(s_rec_pill_icon, DESK_ICON_MIC, 14, D_DANGER_TEXT);
    ui_theme_apply_text(s_rec_pill_label, FONT_CALLOUT, D_DANGER_TEXT);

    lv_obj_set_style_bg_color(s_stage, D_CARD, 0);
    lv_obj_set_style_bg_opa(s_stage, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_stage, D_LINE, 0);
    lv_obj_set_style_border_width(s_stage, D_CARD_BORDER ? 1 : 0, 0);

    lv_obj_set_style_bg_color(s_plate, D_AMBER_SOFT, 0);
    lv_obj_set_style_border_color(s_plate, D_LINE, 0);
    lv_obj_set_style_bg_color(s_slot, D_CONTROL_BORDER, 0);
    for (uint32_t i = 0; i < METRONOME_SCALE_COUNT; i++) {
        lv_obj_set_style_bg_color(s_ticks[i], D_NOTICE_TEXT, 0);
    }
    lv_obj_set_style_line_color(s_rod, D_TEXT, 0);
    lv_obj_set_style_bg_color(s_weight, D_ACTION, 0);
    lv_obj_set_style_border_color(s_weight, D_TEXT, 0);
    lv_obj_set_style_bg_color(s_pivot_cap, D_TEXT, 0);
    lv_obj_set_style_border_color(s_pivot_cap, D_AMBER_SOFT, 0);

    ui_theme_apply_text(s_bpm_label, FONT_TIMER, D_TEXT);
    ui_theme_apply_text(s_unit_label, FONT_BODY_STRONG, D_TEXT2);
    ui_theme_apply_text(s_term_label, FONT_BODY_STRONG, D_NOTICE_TEXT);

    lv_obj_set_style_bg_color(s_crown_ring, D_AMBER_SOFT, 0);
    lv_obj_set_style_border_color(s_crown_ring, D_LINE, 0);
    for (uint8_t i = 0; i < 12u; i++) {
        lv_obj_set_style_line_color(s_crown_spokes[i], D_CONTROL_BORDER, 0);
        lv_obj_set_style_line_width(s_crown_spokes[i], 3, 0); // 2.5px 最近整数宽
    }
    ui_theme_apply_text(s_crown_label, FONT_DESK_BODY_STRONG, D_ON_ACTION);

    for (uint8_t i = 0; i < 4u; i++) {
        lv_obj_set_style_bg_color(s_bpm_btns[i], D_CARD2, 0);
        lv_obj_set_style_bg_opa(s_bpm_btns[i], LV_OPA_COVER, 0);
        ui_theme_apply_text(s_bpm_labels[i], FONT_BODY_STRONG, D_TEXT);
    }
    for (uint8_t i = 0; i < 5u; i++) {
        ui_theme_apply_text(s_meter_labels[i], FONT_BODY_STRONG, D_TEXT);
        lv_obj_set_style_bg_color(s_meter_btns[i], D_CARD2, 0);
    }

    // 布局完成后按真实内容高对齐三件纵向居中坐标（与设计规范 content 坐标一致）
    lv_obj_update_layout(s_stage);
    const int32_t ch = lv_obj_get_content_height(s_stage);
    s_win_y_cache = (int16_t)((ch - 140) / 2);
    s_crown_y_cache = (int16_t)((ch - 110) / 2);
    lv_obj_set_pos(s_window, 0, s_win_y_cache);
    lv_obj_set_pos(s_readout, 152, s_win_y_cache);
    lv_obj_set_pos(s_crown_btn, 296, s_crown_y_cache);

    render_now(true);
}

void desk_metronome_render(void)
{
    if (!s_created || s_head == NULL) {
        return;
    }
#ifndef ESP_PLATFORM
    metronome_app_sim_pump(metro_now_us());
#endif

    const metronome_model_t m = metronome_app_model();
    if (m.state == METRONOME_STATE_RUNNING) {
        const metronome_stop_reason_t block = metro_guard_block_reason();
        if (block != METRONOME_STOP_NONE) {
            if (block == METRONOME_STOP_LEAVE_PAGE) {
                metronome_app_leave_page();
            } else {
                metronome_app_stop(block);
            }
            sync_step_timer(false);
        }
    } else if (m.stop_reason == METRONOME_STOP_BEEP_PREEMPT) {
#ifdef BEECORD_HAS_MED
        if (desk_med_overlay_is_visible()) {
            // 用药提醒两声提示音先触发 BEEP_PREEMPT 抢占，提醒浮层可见后确认记为提醒打断。
            metronome_app_stop(METRONOME_STOP_MED_REMINDER);
        }
#endif
    }

    const metronome_model_t after = metronome_app_model();
    bool want_timer = after.state == METRONOME_STATE_RUNNING &&
                      metro_guard_block_reason() == METRONOME_STOP_NONE;
#ifndef ESP_PLATFORM
    if (s_sim_frozen_phase) {
        want_timer = false; // 对齐 HTML phaseFrozen：冻结截图场景不启动摆动定时器
    }
#endif
    sync_step_timer(want_timer);
    render_now(false);
}

#ifndef ESP_PLATFORM
lv_obj_t *desk_metronome_sim_fb_label(void) { return s_fb_label; }
lv_obj_t *desk_metronome_sim_fb_box(void) { return s_fb; }
lv_obj_t *desk_metronome_sim_crown_btn(void) { return s_crown_btn; }
lv_obj_t *desk_metronome_sim_crown_cap(void) { return s_crown_cap; }
lv_obj_t *desk_metronome_sim_crown_label(void) { return s_crown_label; }
lv_obj_t *desk_metronome_sim_window_obj(void) { return s_window; }
lv_obj_t *desk_metronome_sim_bpm_btn(uint8_t index)
{
    return index < 4u ? s_bpm_btns[index] : NULL;
}
lv_obj_t *desk_metronome_sim_meter_btn(uint8_t index)
{
    return index < 5u ? s_meter_btns[index] : NULL;
}
lv_obj_t *desk_metronome_sim_vol_btn(void) { return s_vol_btn; }
lv_obj_t *desk_metronome_sim_back_btn(void) { return s_back_btn; }
lv_obj_t *desk_metronome_sim_rec_btn(void) { return s_rec_btn; }
lv_obj_t *desk_metronome_sim_weight_obj(void) { return s_weight; }
lv_obj_t *desk_metronome_sim_dot_obj(uint8_t index)
{
    return index < 6u ? s_dots[index] : NULL;
}
lv_obj_t *desk_metronome_sim_rod_obj(void) { return s_rod; }
int32_t desk_metronome_sim_rod_end_x(void) { return (int32_t)s_rod_pts[1].x; }
lv_obj_t *desk_metronome_sim_bpm_label(void) { return s_bpm_label; }
lv_obj_t *desk_metronome_sim_bell_obj(void) { return s_bell_icon; }
bool desk_metronome_sim_step_timer_paused(void)
{
    return s_step_timer == NULL ? true : lv_timer_get_paused(s_step_timer);
}
uint32_t desk_metronome_sim_step_calls(void) { return s_step_calls; }

void desk_metronome_sim_set_params(uint16_t bpm, uint8_t bar, uint8_t accent_first,
                                  uint8_t vol)
{
    metronome_app_set_bpm(bpm);
    if (accent_first != 0u) {
        metronome_app_set_meter_button(bar);
    } else {
        metronome_app_set_meter_button(0u);
    }
    // 设置到指定音量档：最多循环 3 次
    for (uint8_t k = 0; k < 3u; k++) {
        if (metronome_app_model().vol == vol) break;
        metronome_app_cycle_vol();
    }
    metronome_app_flush_on_leave();
    render_now(true);
}

void desk_metronome_sim_set_running(bool running, float frozen_phase, bool freeze_phase)
{
    s_sim_frozen_phase = false;
    if (running) {
        metronome_app_start();
        metronome_app_sim_pump(metro_now_us());
    } else {
        metronome_app_stop(METRONOME_STOP_USER);
    }
    if (running && freeze_phase) {
        s_sim_frozen_value = frozen_phase;
        s_sim_frozen_phase = true;
    }
    sync_step_timer(running && !freeze_phase);
    render_now(true);
}

void desk_metronome_sim_stop_immediate(void)
{
    s_sim_frozen_phase = false;
    metronome_app_stop(METRONOME_STOP_USER);
    sync_step_timer(false);
    render_now(true);
}
#endif
