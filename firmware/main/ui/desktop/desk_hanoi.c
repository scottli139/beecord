// Beecord 2.16 汉诺塔小游戏实现（desk_hanoi.c）——对齐原型 hanoiPage / hanoiTapPeg 与 L3 FX 规范。
#include "desk_hanoi.h"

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
#include "theme.h"
#include "ui_format.h"
#include "ui_toast.h"
#include "widget_icons.h"
#ifdef BEECORD_HAS_MED
#include "desk_med.h"
#endif

#define H_FX_CONFETTI 20u
#define H_FX_PERIOD_MS 33u
#define H_FX_END_MS 1200u
#define H_FX_HANDOFF_MS 500u

#define H_NOTICE_NONE 0u
#define H_NOTICE_INVALID 1u
#define H_NOTICE_EMPTY 2u

static const uint32_t s_disk_hex[6] = {
    0x64D2FFu, 0x30D158u, 0xF5A623u, 0xBF5AF2u, 0xFF6B72u, 0x0A84FFu,
};
static const uint32_t s_conf_light_hex[6] = {
    0x83DBFFu, 0x59DA79u, 0xF7B84Fu, 0xCC7BF5u, 0xFF898Eu, 0x3B9DFFu,
};

static hanoi_model_t s_h;
static int8_t s_sel = -1;
static uint8_t s_notice;
static bool s_confirm_reset;
static bool s_created;

static lv_obj_t *s_root;
static lv_obj_t *s_head;
static lv_obj_t *s_back_btn;
static lv_obj_t *s_back_icon;
static lv_obj_t *s_back_label;
static lv_obj_t *s_head_right;
static lv_obj_t *s_meta_label;
static lv_obj_t *s_rec_btn;
static lv_obj_t *s_rec_pill;
static lv_obj_t *s_rec_pill_icon;
static lv_obj_t *s_rec_pill_label;
static lv_obj_t *s_wrap;
static lv_obj_t *s_board;
static lv_obj_t *s_pegs[3];
static lv_obj_t *s_rods[3];
static lv_obj_t *s_bases[3];
static lv_obj_t *s_peg_labels[3];
static lv_obj_t *s_disks[3][HANOI_MAX_DISKS];
static uint8_t s_slot_key_cache[3][HANOI_MAX_DISKS];
static lv_obj_t *s_fb;
static lv_obj_t *s_win_crown;
static lv_obj_t *s_fb_label;
static lv_obj_t *s_diff_row;
static lv_obj_t *s_diff_btns[4];
static lv_obj_t *s_diff_labels[4];
static lv_obj_t *s_act_row;
static lv_obj_t *s_undo_btn;
static lv_obj_t *s_undo_label;
static lv_obj_t *s_reset_btn;
static lv_obj_t *s_reset_label;

static uint8_t s_peg_sel_cache[3];
static uint8_t s_fb_cls_cache;
static uint8_t s_diff_style_cache[4];
static uint8_t s_undo_dis_cache;
static uint8_t s_reset_pri_cache;
static const lv_image_dsc_t *s_win_crown_src_cache;
static int16_t s_win_crown_opa_cache = -1; // -1 = 无效哨兵（uint8 的 0xFF 会撞 LV_OPA_COVER 255）

// ---------- 特效对象池与状态（定时器单例常驻，平时 paused） ----------

static lv_obj_t *s_fx_layer;
static lv_obj_t *s_confetti[H_FX_CONFETTI];
static lv_obj_t *s_fly_crown;
static lv_timer_t *s_fx_timer;
static bool s_fx_active;
static bool s_fx_handoff_done;
static bool s_fx_perfect;
static uint8_t s_fx_count;
static uint32_t s_fx_t0_ms;
static desk_theme_id_t s_fx_theme;
static uint8_t s_fx_crown_stage;
static int32_t s_fx_board_ox;
static int32_t s_fx_board_oy;
static uint32_t s_fx_board_w;
static uint32_t s_fx_board_h;
static int32_t s_conf_ox[H_FX_CONFETTI];
static int32_t s_conf_dx[H_FX_CONFETTI];
static uint8_t s_conf_rise[H_FX_CONFETTI];
static uint16_t s_conf_dur[H_FX_CONFETTI];
static uint16_t s_conf_delay[H_FX_CONFETTI];
static uint8_t s_conf_color_idx[H_FX_CONFETTI];
static uint8_t s_conf_flip_cache[H_FX_CONFETTI];
static int16_t s_c_bounce_dy[HANOI_MAX_DISKS];
static bool s_c_bounce_cleared;

static void render_hanoi_now(bool force);
static void stop_celebration(void);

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

static void set_win_crown_opa(uint8_t opa)
{
    if (s_win_crown != NULL && s_win_crown_opa_cache != (int16_t)opa) {
        lv_obj_set_style_opa(s_win_crown, opa, 0);
        s_win_crown_opa_cache = opa;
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

// ---------- 页面动作（与原型 hanoiTapPeg / 各 action handler 一致） ----------

static bool hanoi_fx_blocked_now(void)
{
    if (desk_shell_current() != DESK_PAGE_HANOI || desk_rec_is_active() ||
        screen_pwr_is_off()) {
        return true;
    }
    if (desk_overlay_is_blocking() ||
#ifdef BEECORD_HAS_MED
        desk_med_overlay_is_visible() ||
#endif
        ui_ota_overlay_is_visible() || ui_toast_is_visible()) {
        return true;
    }
    if (!hanoi_is_won(&s_h)) {
        return true;
    }
    const uint8_t pct = desk_shell_power_pct();
    if (pct != 0xFFu && pct < 15u) {
        return true;
    }
    return false;
}

static void clear_temp_state(void)
{
    s_sel = -1;
    s_notice = H_NOTICE_NONE;
    s_confirm_reset = false;
}

static void start_celebration(void);

static void hanoi_do_tap_peg(uint8_t p)
{
    if (p >= HANOI_PEGS) {
        return;
    }
    const bool was_won = hanoi_is_won(&s_h);
    s_confirm_reset = false;

    if (s_sel < 0) {
        if (s_h.peg_h[p] == 0u) {
            s_notice = H_NOTICE_EMPTY;
        } else {
            s_sel = (int8_t)p;
            s_notice = H_NOTICE_NONE;
        }
    } else if ((uint8_t)s_sel == p) {
        s_sel = -1;
        s_notice = H_NOTICE_NONE;
    } else {
        const hanoi_move_result_t r = hanoi_try_move(&s_h, (uint8_t)s_sel, (uint8_t)p);
        if (r == HANOI_MOVE_OK) {
            s_sel = -1;
            s_notice = H_NOTICE_NONE;
        } else if (r == HANOI_MOVE_ORDER) {
            s_notice = H_NOTICE_INVALID;
        } else {
            s_sel = -1;
            s_notice = H_NOTICE_NONE;
        }
    }

    const bool won_now = hanoi_is_won(&s_h);
    if (!was_won && won_now) {
        stop_celebration();
        render_hanoi_now(true);
        start_celebration(); // 内部自检允许条件；不允许时保持静态皇冠终态
        render_hanoi_now(false);
    } else {
        if (!won_now && s_fx_active) {
            stop_celebration();
        }
        render_hanoi_now(false);
    }
}

static void peg_clicked(lv_event_t *e)
{
    const uint8_t p = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    hanoi_do_tap_peg(p);
}

static void undo_action(void)
{
    stop_celebration();
    s_confirm_reset = false;
    if (hanoi_undo(&s_h)) {
        s_sel = -1;
        s_notice = H_NOTICE_NONE;
    }
    render_hanoi_now(false);
}

static void undo_clicked(lv_event_t *e)
{
    (void)e;
    undo_action();
}

static void reset_action(void)
{
    stop_celebration();
    if (s_h.moves > 0u && !hanoi_is_won(&s_h) && !s_confirm_reset) {
        // 首次点击只进入二次确认，棋局不动
        s_confirm_reset = true;
        s_sel = -1;
        s_notice = H_NOTICE_NONE;
        render_hanoi_now(false);
        return;
    }
    hanoi_reset(&s_h);
    clear_temp_state();
    render_hanoi_now(true);
}

static void reset_clicked(lv_event_t *e)
{
    (void)e;
    reset_action();
}

static void diff_action(uint8_t n)
{
    stop_celebration();
    const bool was_confirm = s_confirm_reset;
    s_confirm_reset = false;
    if (n < HANOI_UI_MIN_DISKS || n > HANOI_UI_MAX_DISKS ||
        !hanoi_can_change_level(&s_h)) {
        render_hanoi_now(false);
        return;
    }
    if (s_h.n == n && !was_confirm && s_h.moves == 0u) {
        render_hanoi_now(false);
        return;
    }
    (void)hanoi_init(&s_h, n);
    clear_temp_state();
    render_hanoi_now(true);
}

static void diff_clicked(lv_event_t *e)
{
    const uint8_t n = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    diff_action(n);
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void rec_cap_clicked(lv_event_t *e)
{
    (void)e;
    desk_rec_show(true); // 查看录音会话，不停录
}

// ---------- 棋盘子对象手动坐标布局（与原型 bottom 公式一致） ----------

static void layout_pegs(void)
{
    if (s_board == NULL) {
        return;
    }
    const uint8_t barH = s_h.n <= 4u ? 22u : (s_h.n == 5u ? 19u : 15u);
    const uint8_t gap = s_h.n <= 4u ? 5u : (s_h.n == 5u ? 4u : 3u);

    for (uint8_t p = 0u; p < HANOI_PEGS; p++) {
        const int32_t cw = lv_obj_get_content_width(s_pegs[p]);
        const int32_t ch = lv_obj_get_content_height(s_pegs[p]);
        if (cw < 40 || ch < 60) {
            continue;
        }

        const int32_t rh = ch - 27 > 0 ? ch - 27 : 1;
        lv_obj_set_size(s_rods[p], 5, rh);
        lv_obj_set_pos(s_rods[p], (cw - 5) / 2, 4);

        const int32_t bw = (cw * 72) / 100;
        lv_obj_set_size(s_bases[p], bw, 4);
        lv_obj_set_pos(s_bases[p], (cw - bw) / 2, ch - 24);

        lv_obj_set_size(s_peg_labels[p], cw, 18);
        lv_obj_set_pos(s_peg_labels[p], 0, ch - 18);

        for (uint8_t idx = 0u; idx < HANOI_MAX_DISKS; idx++) {
            lv_obj_t *d = s_disks[p][idx];
            if (idx >= s_h.peg_h[p]) {
                set_hidden(d, true);
                s_slot_key_cache[p][idx] = 0xFFu;
                continue;
            }
            const uint8_t size = s_h.pegs[p][idx];
            const bool lifted = (s_sel == (int8_t)p &&
                                 idx + 1u == s_h.peg_h[p]);
            const uint32_t bottom = 27u + (uint32_t)idx * (barH + gap) +
                                    (lifted ? 9u : 0u);
            const int32_t dw = 40 + 11 * (int32_t)size;
            const int32_t x = (cw - dw) / 2;
            int32_t y = ch - (int32_t)bottom - (int32_t)barH;
            if (p == 2u) {
                y += s_c_bounce_dy[idx];
            }
            lv_obj_set_size(d, dw, barH);
            lv_obj_set_pos(d, x, y);

            const uint8_t key = (uint8_t)(size | (lifted ? 0x10u : 0u));
            if (s_slot_key_cache[p][idx] != key) {
                lv_obj_set_style_bg_color(d, lv_color_hex(s_disk_hex[size - 1u]), 0);
                lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
                lv_obj_set_style_border_width(d, lifted ? 2 : 1, 0);
                lv_obj_set_style_border_color(d, lifted ? D_ACCENT : lv_color_hex(0x000000u), 0);
                lv_obj_set_style_border_opa(d, lifted ? LV_OPA_COVER : (lv_opa_t)41, 0);
                s_slot_key_cache[p][idx] = key;
            }
            set_hidden(d, false);
        }
    }
}

// ---------- 静态渲染 ----------

static void render_feedback(void)
{
    static const char names[3] = { 'A', 'B', 'C' };
    const uint32_t min = hanoi_min_moves(s_h.n);
    const bool won = hanoi_is_won(&s_h);
    const bool rec_on = buzz_recorder_state() != BUZZ_REC_STATE_IDLE;
    char txt[160];
    uint8_t cls; // 0 normal 1 info 2 warn 3 ok

    if (s_sel >= 0) {
        snprintf(txt, sizeof(txt), "已选 %c 柱 · 点目标柱移动（再点 %c 取消）",
                 names[s_sel], names[s_sel]);
        cls = 1u;
    } else if (rec_on) {
        snprintf(txt, sizeof(txt), "后台录音中 · 游戏静音，点柱移动");
        cls = 0u;
    } else {
        snprintf(txt, sizeof(txt), "点起点柱，再点目标柱 · 全部移到 C 柱");
        cls = 0u;
    }

    if (won) {
        if (s_h.moves == min) {
            snprintf(txt, sizeof(txt), "完美通关！%u 步", (unsigned)s_h.moves);
        } else {
            snprintf(txt, sizeof(txt), "已通关！%u 步（最少 %u 步）",
                     (unsigned)s_h.moves, (unsigned)min);
        }
        cls = 3u;
    } else if (s_confirm_reset) {
        snprintf(txt, sizeof(txt), "再点一次“确认重开”清空本局 · 其他操作取消");
        cls = 2u;
    } else if (s_notice == H_NOTICE_INVALID) {
        const uint8_t sp = (s_sel >= 0 && s_sel < 3) ? (uint8_t)s_sel : 0u;
        snprintf(txt, sizeof(txt), "大盘不能压小盘 · 未计步，仍选中 %c 柱", names[sp]);
        cls = 2u;
    } else if (s_notice == H_NOTICE_EMPTY) {
        snprintf(txt, sizeof(txt), "这根柱是空的 · 请点有圆盘的柱");
        cls = 2u;
    }

    if (s_fb_cls_cache != cls) {
        lv_obj_set_style_bg_color(s_fb, cls == 2u ? D_NOTICE_BG
                                  : (cls == 3u ? D_SUCCESS_BG : D_CARD),
                                  0);
        lv_obj_set_style_bg_opa(s_fb, (cls == 2u || cls == 3u) ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        const lv_color_t fg = cls == 1u ? D_ACCENT
                              : (cls == 2u ? D_NOTICE_TEXT
                                           : (cls == 3u ? D_SUCCESS : D_TEXT2));
        ui_theme_apply_text(s_fb_label,
                            (cls == 1u || cls == 3u) ? FONT_BODY_STRONG : FONT_MED_PLAN,
                            fg);
        s_fb_cls_cache = cls;
    }
    set_text(s_fb_label, txt);
}

static void render_hanoi_now(bool force)
{
    if (!s_created || s_board == NULL) {
        return;
    }
    if (force) {
        s_fb_cls_cache = 0xFFu;
        for (uint8_t i = 0; i < 3u; i++) {
            s_peg_sel_cache[i] = 0xFFu;
            for (uint8_t j = 0; j < HANOI_MAX_DISKS; j++) {
                s_slot_key_cache[i][j] = 0xFFu;
            }
        }
        for (uint8_t i = 0; i < 4u; i++) {
            s_diff_style_cache[i] = 0xFFu;
        }
        s_undo_dis_cache = 0xFFu;
        s_reset_pri_cache = 0xFFu;
        s_win_crown_src_cache = NULL;
        s_win_crown_opa_cache = -1;
    }

    layout_pegs();

    for (uint8_t p = 0u; p < HANOI_PEGS; p++) {
        const uint8_t on = (s_sel == (int8_t)p) ? 1u : 0u;
        if (s_peg_sel_cache[p] != on) {
            lv_obj_set_style_bg_color(s_pegs[p], D_AMBER_SOFT, 0);
            lv_obj_set_style_bg_opa(s_pegs[p], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_color(s_pegs[p], D_ACCENT, 0);
            lv_obj_set_style_border_opa(s_pegs[p], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(s_pegs[p], 2, 0);
            s_peg_sel_cache[p] = on;
        }
    }

    const bool won = hanoi_is_won(&s_h);
    const uint32_t min = hanoi_min_moves(s_h.n);
    char b[48];
    snprintf(b, sizeof(b), "步数 %u · 最少 %u", (unsigned)s_h.moves, (unsigned)min);
    set_text(s_meta_label, b);

    const buzz_rec_state_t rst = buzz_recorder_state();
    set_hidden(s_rec_btn, rst == BUZZ_REC_STATE_IDLE);
    if (rst != BUZZ_REC_STATE_IDLE) {
        char dur[16];
        ui_format_duration(buzz_recorder_elapsed_ms(), dur, sizeof(dur));
        char rb[24];
        snprintf(rb, sizeof(rb), rst == BUZZ_REC_STATE_PAUSED ? "暂停 %s" : "录音 %s", dur);
        set_text(s_rec_pill_label, rb);
    }

    if (won) {
        const bool perfect = (s_h.moves == min);
        const lv_image_dsc_t *src = perfect ? &wicon_st_crown_perfect_18 : &wicon_st_crown_18;
        if (s_win_crown_src_cache != src) {
            lv_image_set_src(s_win_crown, src);
            lv_obj_set_size(s_win_crown, 18, 18);
            s_win_crown_src_cache = src;
        }
        set_hidden(s_win_crown, false); // 常驻布局槽，飞行期只调 opa=0 防文字位移
        set_win_crown_opa((s_fx_active && !s_fx_handoff_done) ? 0u : 255u);
    } else {
        set_hidden(s_win_crown, true);
        set_win_crown_opa(255u);
    }

    render_feedback();

    const bool can_diff = hanoi_can_change_level(&s_h);
    for (uint8_t i = 0; i < 4u; i++) {
        const uint8_t n = (uint8_t)(i + HANOI_UI_MIN_DISKS);
        const uint8_t on = (s_h.n == n) ? 1u : 0u;
        const uint8_t dis = can_diff ? 0u : 1u;
        const uint8_t key = (uint8_t)(on | (dis << 1));
        if (s_diff_style_cache[i] != key) {
            lv_obj_t *btn = s_diff_btns[i];
            lv_obj_set_style_bg_color(btn, on ? D_ACTION : D_CARD2, 0);
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(s_diff_labels[i], on ? D_ON_ACTION : D_TEXT, 0);
            lv_obj_set_style_opa(btn, dis ? (lv_opa_t)107 : LV_OPA_COVER, 0);
            s_diff_style_cache[i] = key;
        }
    }

    const bool undo_dis = s_h.hist_count == 0u;
    if (s_undo_dis_cache != (uint8_t)undo_dis) {
        lv_obj_set_style_bg_color(s_undo_btn, D_CARD2, 0);
        lv_obj_set_style_bg_opa(s_undo_btn, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(s_undo_label, D_TEXT, 0);
        lv_obj_set_style_opa(s_undo_btn, undo_dis ? (lv_opa_t)107 : LV_OPA_COVER, 0);
        s_undo_dis_cache = (uint8_t)undo_dis;
    }

    const uint8_t reset_pri = (won || s_confirm_reset) ? 1u : 0u;
    if (s_reset_pri_cache != reset_pri) {
        lv_obj_set_style_bg_color(s_reset_btn, reset_pri ? D_ACTION : D_CARD2, 0);
        lv_obj_set_style_bg_opa(s_reset_btn, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(s_reset_label, reset_pri ? D_ON_ACTION : D_TEXT, 0);
        lv_obj_set_style_opa(s_reset_btn, LV_OPA_COVER, 0);
        s_reset_pri_cache = reset_pri;
    }
    set_text(s_reset_label, won ? "再来一局" : (s_confirm_reset ? "确认重开" : "重开"));
}

// ---------- L3 通关特效 ----------

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void stop_celebration(void)
{
    if (s_fx_timer != NULL) {
        lv_timer_pause(s_fx_timer);
    }
    s_fx_active = false;
    s_fx_handoff_done = false;
    s_fx_crown_stage = 0xFFu;
    for (uint8_t i = 0; i < HANOI_MAX_DISKS; i++) {
        s_c_bounce_dy[i] = 0;
    }
    s_c_bounce_cleared = true;
    set_hidden(s_fx_layer, true);
    set_hidden(s_fly_crown, true);
    for (uint8_t i = 0; i < H_FX_CONFETTI; i++) {
        set_hidden(s_confetti[i], true);
    }
    layout_pegs();
    s_win_crown_opa_cache = -1;
}

static void fx_step_cb(lv_timer_t *timer)
{
    (void)timer;
    if (!s_fx_active) {
        return;
    }
    const uint32_t t = (uint32_t)(lv_tick_get() - s_fx_t0_ms);
    if (t >= H_FX_END_MS || hanoi_fx_blocked_now() ||
        desk_theme_current() != s_fx_theme) {
        stop_celebration();
        render_hanoi_now(true);
        return;
    }

    // 1. C 柱各盘落定回弹（每盘 delay=idx*18、时长 160ms、上移 ≤3px）
    if (t < 260u || !s_c_bounce_cleared) {
        for (uint8_t idx = 0u; idx < HANOI_MAX_DISKS; idx++) {
            const uint32_t start = (uint32_t)idx * 18u;
            const uint32_t end = start + 160u;
            int32_t dy = 0;
            if (t >= start && t < end) {
                const uint32_t lt = t - start;
                if (lt <= 72u) {
                    dy = -((int32_t)(3u * lt) / 72);
                } else {
                    dy = -((int32_t)(3u * (160u - lt)) / 88);
                }
            }
            s_c_bounce_dy[idx] = (int16_t)dy;
        }
        layout_pegs();
        if (t >= 260u) {
            s_c_bounce_cleared = true;
        }
    }

    lv_area_t la;
    lv_obj_get_coords(s_fx_layer, &la);

    // 2. 纸屑对象池（纯由 t 决定位置/透明度/翻面色，末端安全夹紧到棋盘内接矩形）
    for (uint8_t i = 0u; i < H_FX_CONFETTI; i++) {
        lv_obj_t *piece = s_confetti[i];
        if (i >= s_fx_count) {
            set_hidden(piece, true);
            continue;
        }
        const int32_t lt_s = (int32_t)t - (int32_t)s_conf_delay[i];
        if (lt_s < 0 || (uint32_t)lt_s >= s_conf_dur[i]) {
            set_hidden(piece, true);
            continue;
        }
        const uint32_t lt = (uint32_t)lt_s;
        const uint32_t dur = s_conf_dur[i];
        const int32_t pw = (i % 3u == 0u) ? 10 : 8;
        const int32_t ph = (i % 3u == 0u) ? 10 : 12;
        const int32_t y_end_top = (int32_t)s_fx_board_h - 22 - ph;
        const int32_t y_peak_top = y_end_top - (int32_t)s_conf_rise[i];
        const int32_t x_start = s_conf_ox[i] - pw / 2;
        const int32_t x_mid = s_conf_ox[i] + s_conf_dx[i] / 2 - pw / 2;
        const int32_t x_end = s_conf_ox[i] + s_conf_dx[i] - pw / 2;

        int32_t x, y;
        if (lt * 2u < dur) {
            const uint32_t u = (lt * 1000u) / (dur / 2u);
            const uint32_t rem = 1000u - u;
            const uint32_t ue = 1000u - (rem * rem) / 1000u; // ease-out 上抛先快后缓
            x = x_start + ((x_mid - x_start) * (int32_t)u) / 1000;
            y = y_end_top + ((y_peak_top - y_end_top) * (int32_t)ue) / 1000;
        } else {
            const uint32_t lt2 = lt - dur / 2u;
            const uint32_t span2 = dur - dur / 2u;
            const uint32_t u = (lt2 * 1000u) / span2;
            x = x_mid + ((x_end - x_mid) * (int32_t)u) / 1000;
            y = y_peak_top + ((y_end_top - y_peak_top) * (int32_t)u) / 1000;
        }

        const int32_t max_x = (int32_t)s_fx_board_w - 18 - pw;
        const int32_t max_y = (int32_t)s_fx_board_h - 22 - ph;
        x = clamp_i32(x, 18, max_x);
        y = clamp_i32(y, 18, max_y);

        lv_obj_set_pos(piece, (int32_t)s_fx_board_ox + x, (int32_t)s_fx_board_oy + y);

        const uint32_t u_all = (lt * 1000u) / dur;
        uint32_t opa = 255u;
        if (u_all < 50u) {
            opa = (255u * u_all) / 50u;
        } else if (u_all >= 800u) {
            opa = (255u * (1000u - u_all)) / 200u;
        }
        lv_obj_set_style_bg_opa(piece, (lv_opa_t)opa, 0);

        const uint8_t flip = (uint8_t)((t / 100u) & 1u);
        if (s_conf_flip_cache[i] != flip) {
            const uint8_t ci = s_conf_color_idx[i];
            lv_obj_set_style_bg_color(piece,
                                      lv_color_hex(flip ? s_conf_light_hex[ci] : s_disk_hex[ci]),
                                      0);
            s_conf_flip_cache[i] = flip;
        }
        set_hidden(piece, false);
    }

    // 3. 皇冠入槽（离散源切换 40→28→18px，位置分段插值，不逐帧 scale）
    if (t >= H_FX_HANDOFF_MS) {
        if (!s_fx_handoff_done) {
            s_fx_handoff_done = true;
            set_hidden(s_fly_crown, true);
            set_win_crown_opa(255u);
        }
        return;
    }

    lv_area_t ba, ca;
    lv_obj_get_coords(s_board, &ba);
    lv_obj_get_coords(s_win_crown, &ca);

    uint8_t cw = 40;
    uint8_t stage = 0u;
    if (t < 380u) {
        cw = 40u;
        stage = 0u;
    } else if (t < 455u) {
        cw = 28u;
        stage = 1u;
    } else {
        cw = 18u;
        stage = 2u;
    }
    if (s_fx_crown_stage != stage) {
        const lv_image_dsc_t *src = s_fx_perfect
                                        ? (stage == 0u ? &wicon_st_crown_perfect_40
                                           : (stage == 1u ? &wicon_st_crown_perfect_28
                                                          : &wicon_st_crown_perfect_18))
                                        : (stage == 0u ? &wicon_st_crown_40
                                           : (stage == 1u ? &wicon_st_crown_28
                                                          : &wicon_st_crown_18));
        lv_image_set_src(s_fly_crown, src);
        lv_obj_set_size(s_fly_crown, cw, cw);
        s_fx_crown_stage = stage;
    }

    const int32_t start_cx = ((int32_t)ba.x1 + (int32_t)ba.x2 + 1) / 2;
    const int32_t start_cy = (int32_t)ba.y1 + (int32_t)((s_fx_board_h * 3u + 5u) / 10u) + 20;
    const int32_t target_cx = ((int32_t)ca.x1 + (int32_t)ca.x2 + 1) / 2;
    const int32_t target_cy = ((int32_t)ca.y1 + (int32_t)ca.y2 + 1) / 2;

    int32_t cx, cy;
    uint8_t opa;
    if (t < 239u) {
        const int32_t u = (int32_t)t;
        cx = start_cx;
        cy = (start_cy - 14) + (14 * u) / 239;
        opa = (uint8_t)((255u * t) / 239u);
    } else {
        const int32_t u = (int32_t)(t - 239u);
        cx = start_cx + ((target_cx - start_cx) * u) / 261;
        cy = start_cy + ((target_cy - start_cy) * u) / 261;
        opa = 255u;
    }

    const int32_t sx = cx - cw / 2 - la.x1;
    const int32_t sy = cy - cw / 2 - la.y1;
    lv_obj_set_pos(s_fly_crown, sx, sy);
    lv_obj_set_style_opa(s_fly_crown, opa, 0);
    set_hidden(s_fly_crown, false);
    set_win_crown_opa(0u);
}

static void start_celebration(void)
{
    stop_celebration();
    if (hanoi_fx_blocked_now() || s_fx_timer == NULL) {
        return;
    }

    // 布局刷新后取棋盘与反馈条真实屏幕坐标，把特效层精确覆盖到“棋盘＋反馈条”区域
    lv_obj_update_layout(s_board);
    lv_area_t la, ba, fa;
    lv_obj_get_coords(s_board, &ba);
    lv_obj_get_coords(s_fb, &fa);

    lv_obj_align(s_fx_layer, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_get_coords(s_fx_layer, &la);
    lv_obj_set_pos(s_fx_layer, lv_obj_get_x(s_fx_layer) + (ba.x1 - la.x1),
                   lv_obj_get_y(s_fx_layer) + (ba.y1 - la.y1));

    const int32_t bw = ba.x2 - ba.x1 + 1;
    const int32_t fh = (fa.y2 - ba.y1 + 1);
    lv_obj_set_size(s_fx_layer, bw, fh);
    lv_obj_update_layout(s_fx_layer);
    lv_obj_get_coords(s_fx_layer, &la);

    s_fx_board_w = (uint32_t)(ba.x2 - ba.x1 + 1);
    s_fx_board_h = (uint32_t)(ba.y2 - ba.y1 + 1);
    s_fx_board_ox = (int32_t)ba.x1 - (int32_t)la.x1;
    s_fx_board_oy = (int32_t)ba.y1 - (int32_t)la.y1;

    s_fx_perfect = (s_h.moves == hanoi_min_moves(s_h.n));
    s_fx_count = s_fx_perfect ? 20u : 16u;
    s_fx_theme = desk_theme_current();
    s_fx_t0_ms = lv_tick_get();
    s_fx_handoff_done = false;
    s_fx_crown_stage = 0xFFu;

    int32_t peg_cx[3];
    for (uint8_t p = 0u; p < HANOI_PEGS; p++) {
        lv_area_t pc;
        lv_obj_get_coords(s_pegs[p], &pc);
        peg_cx[p] = ((int32_t)pc.x1 + (int32_t)pc.x2 + 1) / 2;
    }

    for (uint8_t i = 0u; i < H_FX_CONFETTI; i++) {
        const uint32_t hash = ((uint32_t)(i + 11u)) * 2654435761u;
        const int32_t ox_screen = peg_cx[i % HANOI_PEGS];
        s_conf_ox[i] = ox_screen - (int32_t)ba.x1; // 棋盘局部中心 x（写位置时再加 board_ox 转层局部）
        s_conf_dx[i] = (((int32_t)((hash >> 8) & 255u) - 127) * 150) / 255;
        s_conf_rise[i] = (uint8_t)(55u + (hash % 45u));
        s_conf_dur[i] = (uint16_t)(840u + (hash % 5u) * 36u);
        s_conf_delay[i] = (uint16_t)((hash >> 4) % 140u);
        s_conf_color_idx[i] = (uint8_t)((hash >> 16) % 6u);
        s_conf_flip_cache[i] = 0xFFu;
        set_hidden(s_confetti[i], true);
    }

    s_c_bounce_cleared = false;
    s_fx_active = true;
    set_hidden(s_fx_layer, false);
    set_hidden(s_fly_crown, false);
    set_win_crown_opa(0u);
    lv_obj_set_style_opa(s_fly_crown, 0, 0);

    fx_step_cb(s_fx_timer); // 立即绘制 t=0 初始相位，避免首帧闪烁
    if (s_fx_active) {
        lv_timer_reset(s_fx_timer);
        lv_timer_resume(s_fx_timer);
    }
}

// ---------- 入口贴纸卡模型 ----------

void desk_hanoi_fill_wcard_model(wcard_model_t *m, char *state, size_t state_cap,
                                 char *sub, size_t sub_cap,
                                 char *pill, size_t pill_cap,
                                 char *desc, size_t desc_cap)
{
    if (m == NULL) {
        return;
    }
    const bool won = hanoi_is_won(&s_h);
    const uint8_t n = s_h.n;
    snprintf(pill, pill_cap, "%u 层", (unsigned)n);
    if (won) {
        snprintf(state, state_cap, "%s", "已通关");
        snprintf(sub, sub_cap, "%u 步", (unsigned)s_h.moves);
    } else if (s_h.moves > 0u) {
        snprintf(state, state_cap, "%u", (unsigned)s_h.moves);
        snprintf(sub, sub_cap, "%s", "步");
    } else {
        snprintf(state, state_cap, "%s", "未开始");
        snprintf(sub, sub_cap, "%s", "");
    }
    snprintf(desc, desc_cap, "最少 %u 步 · 全部移到 C 柱", (unsigned)hanoi_min_moves(n));

    memset(m, 0, sizeof(*m));
    m->badge = WCARD_BADGE_VIOLET;
    m->icon = won ? &wicon_st_hanoi_won_40 : &wicon_st_hanoi_40;
    m->title = "汉诺塔";
    m->pill = pill;
    m->big = state;
    m->sub = sub;
    m->desc = desc;
    m->visual.kind = WCARD_VIS_MINIPEGS;
    for (uint8_t p = 0u; p < 3u; p++) {
        m->visual.peg_h[p] = s_h.peg_h[p];
        for (uint8_t i = 0u; i < s_h.peg_h[p] && i < HANOI_MAX_DISKS; i++) {
            m->visual.peg_disks[p][i] = s_h.pegs[p][i];
        }
    }
}

uint32_t desk_hanoi_card_sig(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)&s_h;
    const size_t n = offsetof(hanoi_model_t, history);
    for (size_t i = 0u; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

// ---------- 创建与生命周期 ----------

static lv_obj_t *make_text_btn(lv_obj_t *parent, const char *txt, lv_obj_t **label_out,
                               lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_size(btn, 0, 48);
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
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    }
    lv_obj_t *l = lv_label_create(btn);
    lv_obj_set_style_pad_all(l, 0, 0);
    lv_obj_set_clickable(l, false);
    lv_label_set_text(l, txt);
    ui_theme_apply_text(l, FONT_BODY_STRONG, D_TEXT);
    *label_out = l;
    return btn;
}

void desk_hanoi_create(lv_obj_t *page)
{
    if (s_created) {
        return;
    }
    (void)hanoi_init(&s_h, 4u);
    s_root = page;
    s_sel = -1;
    s_notice = H_NOTICE_NONE;
    s_confirm_reset = false;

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
    lv_obj_set_width(s_back_icon, 16); // 对齐原型 16px 图标盒，左 chevron 在盒内居中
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

    s_meta_label = lv_label_create(s_head_right);
    lv_obj_set_clickable(s_meta_label, false);
    ui_theme_apply_text(s_meta_label, FONT_CALLOUT, D_TEXT2);
    lv_label_set_text(s_meta_label, "步数 0 · 最少 15");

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

    s_wrap = lv_obj_create(page);
    lv_obj_set_size(s_wrap, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_wrap, 1);
    plain_box(s_wrap);
    lv_obj_set_style_pad_row(s_wrap, 8, 0);
    lv_obj_set_flex_flow(s_wrap, LV_FLEX_FLOW_COLUMN);

    s_board = lv_obj_create(s_wrap);
    lv_obj_set_size(s_board, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_board, 1);
    lv_obj_set_style_bg_color(s_board, D_CARD, 0);
    lv_obj_set_style_bg_opa(s_board, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_board, 14, 0);
    lv_obj_set_style_pad_all(s_board, 4, 0);
    lv_obj_set_style_pad_column(s_board, 6, 0);
    lv_obj_set_flex_flow(s_board, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_board, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_board, false);
    lv_obj_set_clickable(s_board, false);

    static const char *const peg_txt[3] = { "A", "B", "C · 目标" };
    for (uint8_t p = 0u; p < HANOI_PEGS; p++) {
        lv_obj_t *peg = lv_obj_create(s_board);
        lv_obj_set_size(peg, 0, LV_PCT(100));
        lv_obj_set_flex_grow(peg, 1);
        lv_obj_set_style_radius(peg, 10, 0);
        lv_obj_set_style_border_width(peg, 2, 0);
        lv_obj_set_style_pad_all(peg, 0, 0);
        lv_obj_set_style_bg_opa(peg, LV_OPA_TRANSP, 0);
        lv_obj_set_scrollable(peg, false);
        lv_obj_set_clickable(peg, true);
        lv_obj_add_event_cb(peg, peg_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)p);
        s_pegs[p] = peg;

        s_rods[p] = lv_obj_create(peg);
        lv_obj_set_size(s_rods[p], 5, 10);
        lv_obj_set_style_radius(s_rods[p], 3, 0);
        lv_obj_set_style_bg_color(s_rods[p], D_CONTROL_BORDER, 0);
        lv_obj_set_style_bg_opa(s_rods[p], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_rods[p], 0, 0);
        lv_obj_set_style_pad_all(s_rods[p], 0, 0);
        lv_obj_set_style_opa(s_rods[p], (lv_opa_t)115, 0);
        lv_obj_set_scrollable(s_rods[p], false);
        lv_obj_set_clickable(s_rods[p], false);

        s_bases[p] = lv_obj_create(peg);
        lv_obj_set_size(s_bases[p], 20, 4);
        lv_obj_set_style_radius(s_bases[p], 2, 0);
        lv_obj_set_style_bg_color(s_bases[p], D_CONTROL_BORDER, 0);
        lv_obj_set_style_bg_opa(s_bases[p], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_bases[p], 0, 0);
        lv_obj_set_style_pad_all(s_bases[p], 0, 0);
        lv_obj_set_scrollable(s_bases[p], false);
        lv_obj_set_clickable(s_bases[p], false);

        s_peg_labels[p] = lv_label_create(peg);
        lv_obj_set_style_pad_all(s_peg_labels[p], 0, 0);
        lv_obj_set_style_text_align(s_peg_labels[p], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_clickable(s_peg_labels[p], false);
        lv_label_set_text(s_peg_labels[p], peg_txt[p]);
        ui_theme_apply_text(s_peg_labels[p], FONT_CALLOUT, p == 2u ? D_ACCENT : D_TEXT2);

        for (uint8_t i = 0u; i < HANOI_MAX_DISKS; i++) {
            lv_obj_t *d = lv_obj_create(peg);
            lv_obj_set_size(d, 40, 20);
            lv_obj_set_style_radius(d, 5, 0);
            lv_obj_set_style_pad_all(d, 0, 0);
            lv_obj_set_scrollable(d, false);
            lv_obj_set_clickable(d, false);
            lv_obj_set_hidden(d, true);
            s_disks[p][i] = d;
            s_slot_key_cache[p][i] = 0xFFu;
        }
    }

    s_fb = lv_obj_create(s_wrap);
    lv_obj_set_size(s_fb, LV_PCT(100), 32);
    plain_box(s_fb);
    lv_obj_set_style_radius(s_fb, 10, 0);
    lv_obj_set_style_pad_hor(s_fb, 10, 0);
    lv_obj_set_style_pad_column(s_fb, 4, 0);
    lv_obj_set_flex_flow(s_fb, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_fb, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    s_win_crown = lv_image_create(s_fb);
    lv_obj_set_size(s_win_crown, 18, 18);
    lv_obj_set_style_pad_all(s_win_crown, 0, 0);
    lv_obj_set_scrollable(s_win_crown, false);
    lv_obj_set_clickable(s_win_crown, false);
    lv_obj_set_hidden(s_win_crown, true);

    s_fb_label = lv_label_create(s_fb);
    lv_obj_set_style_pad_all(s_fb_label, 0, 0);
    lv_label_set_long_mode(s_fb_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_clickable(s_fb_label, false);
    ui_theme_apply_text(s_fb_label, FONT_MED_PLAN, D_TEXT2);
    lv_label_set_text(s_fb_label, "");

    s_diff_row = lv_obj_create(s_wrap);
    lv_obj_set_size(s_diff_row, LV_PCT(100), 48);
    plain_box(s_diff_row);
    lv_obj_set_style_pad_column(s_diff_row, 8, 0);
    lv_obj_set_flex_flow(s_diff_row, LV_FLEX_FLOW_ROW);
    for (uint8_t i = 0u; i < 4u; i++) {
        char t[8];
        snprintf(t, sizeof(t), "%u 层", (unsigned)(i + HANOI_UI_MIN_DISKS));
        s_diff_btns[i] = make_text_btn(s_diff_row, t, &s_diff_labels[i], diff_clicked,
                                       (void *)(intptr_t)(i + HANOI_UI_MIN_DISKS));
    }

    s_act_row = lv_obj_create(s_wrap);
    lv_obj_set_size(s_act_row, LV_PCT(100), 48);
    plain_box(s_act_row);
    lv_obj_set_style_pad_column(s_act_row, 8, 0);
    lv_obj_set_flex_flow(s_act_row, LV_FLEX_FLOW_ROW);
    s_undo_btn = make_text_btn(s_act_row, "撤销", &s_undo_label, undo_clicked, NULL);
    s_reset_btn = make_text_btn(s_act_row, "重开", &s_reset_label, reset_clicked, NULL);

    // 特效层建在页面根内、棋盘与反馈条之上，底部导航/layer_top 提醒与系统浮层之下
    s_fx_layer = lv_obj_create(page);
    lv_obj_set_size(s_fx_layer, 100, 100);
    plain_box(s_fx_layer);
    lv_obj_set_floating(s_fx_layer, true);
    lv_obj_set_hidden(s_fx_layer, true);

    for (uint8_t i = 0u; i < H_FX_CONFETTI; i++) {
        lv_obj_t *c = lv_obj_create(s_fx_layer);
        const int32_t pw = (i % 3u == 0u) ? 10 : 8;
        const int32_t ph = (i % 3u == 0u) ? 10 : 12;
        lv_obj_set_size(c, pw, ph);
        lv_obj_set_style_radius(c, 2, 0);
        lv_obj_set_style_bg_color(c, lv_color_hex(s_disk_hex[0]), 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c, 0, 0);
        lv_obj_set_style_pad_all(c, 0, 0);
        lv_obj_set_scrollable(c, false);
        lv_obj_set_clickable(c, false);
        lv_obj_set_hidden(c, true);
        s_confetti[i] = c;
    }

    s_fly_crown = lv_image_create(s_fx_layer);
    lv_obj_set_size(s_fly_crown, 40, 40);
    lv_obj_set_style_pad_all(s_fly_crown, 0, 0);
    lv_obj_set_scrollable(s_fly_crown, false);
    lv_obj_set_clickable(s_fly_crown, false);
    lv_obj_set_hidden(s_fly_crown, true);

    s_fx_timer = lv_timer_create(fx_step_cb, H_FX_PERIOD_MS, NULL);
    lv_timer_pause(s_fx_timer); // 单例定时器平时恒 paused，永不删除

    s_created = true;
    desk_hanoi_apply_theme();
}

void desk_hanoi_apply_theme(void)
{
    if (!s_created || s_head == NULL) {
        return;
    }
    stop_celebration();
    if (desk_shell_current() != DESK_PAGE_HANOI || desk_rec_is_active()) {
        clear_temp_state();
    }

    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(s_head, desk_theme_page_head_height());
    lv_obj_set_height(s_back_btn, desk_theme_page_head_height());
    lv_obj_set_style_text_color(s_back_icon, D_ACCENT, 0);
    ui_theme_apply_text(s_back_label, modern ? FONT_SUBTITLE : FONT_CALLOUT, D_ACCENT);
    ui_theme_apply_text(s_meta_label, FONT_CALLOUT, D_TEXT2);
    lv_obj_set_style_bg_color(s_rec_pill, D_DANGER_BG, 0);
    desk_icon_update(s_rec_pill_icon, DESK_ICON_MIC, 14, D_DANGER_TEXT);
    ui_theme_apply_text(s_rec_pill_label, FONT_CALLOUT, D_DANGER_TEXT);

    lv_obj_set_style_bg_color(s_board, D_CARD, 0);
    lv_obj_set_style_bg_opa(s_board, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_board, D_LINE, 0);
    lv_obj_set_style_border_width(s_board, D_CARD_BORDER ? 1 : 0, 0);
    for (uint8_t p = 0u; p < HANOI_PEGS; p++) {
        lv_obj_set_style_bg_color(s_rods[p], D_CONTROL_BORDER, 0);
        lv_obj_set_style_bg_color(s_bases[p], D_CONTROL_BORDER, 0);
        ui_theme_apply_text(s_peg_labels[p], modern ? FONT_CALLOUT : FONT_CAPTION,
                            p == 2u ? D_ACCENT : D_TEXT2);
    }
    ui_theme_apply_text(s_diff_labels[0], FONT_BODY_STRONG, D_TEXT);
    ui_theme_apply_text(s_diff_labels[1], FONT_BODY_STRONG, D_TEXT);
    ui_theme_apply_text(s_diff_labels[2], FONT_BODY_STRONG, D_TEXT);
    ui_theme_apply_text(s_diff_labels[3], FONT_BODY_STRONG, D_TEXT);

    render_hanoi_now(true);
    layout_pegs();
}

void desk_hanoi_render(void)
{
    if (!s_created || s_head == NULL) {
        return;
    }

    if (s_fx_active && (hanoi_fx_blocked_now() || desk_theme_current() != s_fx_theme)) {
        stop_celebration();
    }
    if (desk_shell_current() != DESK_PAGE_HANOI || desk_rec_is_active()) {
        if (s_sel != -1 || s_notice != H_NOTICE_NONE || s_confirm_reset) {
            clear_temp_state();
        }
    }
    render_hanoi_now(false);
}

#if defined(BEECORD_UI_INJECT) && defined(ESP_PLATFORM)
#include "board.h"
#include "desk_icons.h"

void desk_hanoi_debug_state(int32_t *out, size_t n)
{
    if (out == NULL || n < 16u) {
        return;
    }
    board_display_lock(0);
    out[0] = s_h.n;
    out[1] = (int32_t)s_h.moves;
    out[2] = hanoi_is_won(&s_h) ? 1 : 0;
    out[3] = s_sel;
    out[4] = s_confirm_reset ? 1 : 0;
    out[5] = s_notice;
    out[6] = s_h.hist_count;
    out[7] = s_fx_active ? 1 : 0;
    out[8] = (s_fx_timer != NULL && lv_timer_get_paused(s_fx_timer)) ? 1 : 0;
    out[9] = (s_fly_crown == NULL || lv_obj_is_hidden(s_fly_crown)) ? 1 : 0;
    out[10] = (s_win_crown == NULL || lv_obj_is_hidden(s_win_crown)) ? 1 : 0;
    out[11] = s_win_crown != NULL ? (int32_t)lv_obj_get_style_opa(s_win_crown, LV_PART_MAIN) : 0;
    out[12] = (s_fx_layer == NULL || lv_obj_is_hidden(s_fx_layer)) ? 1 : 0;
    int32_t vis = 0;
    int32_t bad_box = 0;
    if (s_fx_layer != NULL && !lv_obj_is_hidden(s_fx_layer) && s_board != NULL) {
        lv_area_t ba;
        lv_obj_get_coords(s_board, &ba);
        for (uint8_t i = 0u; i < H_FX_CONFETTI; i++) {
            lv_obj_t *p = s_confetti[i];
            if (p == NULL || lv_obj_is_hidden(p) ||
                lv_obj_get_style_bg_opa(p, LV_PART_MAIN) == 0) {
                continue;
            }
            vis++;
            lv_area_t pa;
            lv_obj_get_coords(p, &pa);
            if (pa.x1 < ba.x1 + 18 || pa.x2 > ba.x2 - 18 ||
                pa.y1 < ba.y1 + 18 || pa.y2 > ba.y2 - 22) {
                bad_box++;
            }
        }
    }
    out[13] = vis;
    out[14] = bad_box;
    out[15] = (int32_t)desk_icons_pool_overflow_count();
    board_display_unlock();
}
#endif

#ifndef ESP_PLATFORM
const hanoi_model_t *desk_hanoi_sim_model(void) { return &s_h; }
int desk_hanoi_sim_selected(void) { return s_sel; }
bool desk_hanoi_sim_confirm_reset(void) { return s_confirm_reset; }
uint8_t desk_hanoi_sim_notice(void) { return s_notice; }
bool desk_hanoi_sim_fx_active(void) { return s_fx_active; }
bool desk_hanoi_sim_fx_timer_paused(void)
{
    return s_fx_timer == NULL ? true : lv_timer_get_paused(s_fx_timer);
}
lv_obj_t *desk_hanoi_sim_fx_layer(void) { return s_fx_layer; }
lv_obj_t *desk_hanoi_sim_fly_crown(void) { return s_fly_crown; }
lv_obj_t *desk_hanoi_sim_win_crown(void) { return s_win_crown; }
lv_obj_t *desk_hanoi_sim_confetti(uint8_t index)
{
    return index < H_FX_CONFETTI ? s_confetti[index] : NULL;
}
lv_obj_t *desk_hanoi_sim_peg_obj(uint8_t peg)
{
    return peg < HANOI_PEGS ? s_pegs[peg] : NULL;
}
lv_obj_t *desk_hanoi_sim_undo_btn(void) { return s_undo_btn; }
lv_obj_t *desk_hanoi_sim_reset_btn(void) { return s_reset_btn; }
lv_obj_t *desk_hanoi_sim_diff_btn(uint8_t index)
{
    return index < 4u ? s_diff_btns[index] : NULL;
}
lv_obj_t *desk_hanoi_sim_back_btn(void) { return s_back_btn; }
lv_obj_t *desk_hanoi_sim_reccap_btn(void) { return s_rec_btn; }
lv_obj_t *desk_hanoi_sim_fb_label(void) { return s_fb_label; }
lv_obj_t *desk_hanoi_sim_board_obj(void) { return s_board; }

static uint16_t canonical_moves_rec(uint8_t n, uint8_t f, uint8_t t, uint8_t a,
                                    uint8_t out[][2], uint16_t max_n, uint16_t *cnt)
{
    if (n == 0u || *cnt >= max_n) {
        return *cnt;
    }
    canonical_moves_rec((uint8_t)(n - 1u), f, a, t, out, max_n, cnt);
    if (*cnt < max_n) {
        out[*cnt][0] = f;
        out[*cnt][1] = t;
        (*cnt)++;
    }
    canonical_moves_rec((uint8_t)(n - 1u), a, t, f, out, max_n, cnt);
    return *cnt;
}

void desk_hanoi_sim_preset(uint8_t n, uint16_t moves)
{
    if (n < HANOI_MODEL_MIN_DISKS || n > HANOI_MODEL_MAX_DISKS) {
        n = 4u;
    }
    stop_celebration();
    (void)hanoi_init(&s_h, n);
    uint8_t seq[64][2];
    uint16_t cnt = 0u;
    canonical_moves_rec(n, 0, 2, 1, seq, 64u, &cnt);
    if (moves > cnt) {
        moves = cnt;
    }
    for (uint16_t i = 0u; i < moves; i++) {
        (void)hanoi_try_move(&s_h, seq[i][0], seq[i][1]);
    }
    clear_temp_state();
    render_hanoi_now(true);
    layout_pegs();
}

void desk_hanoi_sim_preset_near_win(bool perfect)
{
    stop_celebration();
    (void)hanoi_init(&s_h, 4u);
    uint8_t seq[32][2];
    uint16_t cnt = 0u;
    canonical_moves_rec(4u, 0, 2, 1, seq, 32u, &cnt);
    uint16_t step_idx = 0u;
    for (uint16_t i = 0u; i < 8u && step_idx < cnt; i++, step_idx++) {
        (void)hanoi_try_move(&s_h, seq[i][0], seq[i][1]);
    }
    if (!perfect) {
        (void)hanoi_try_move(&s_h, 1u, 0u);
        (void)hanoi_try_move(&s_h, 0u, 1u);
    }
    for (uint16_t i = 8u; i < 14u && step_idx < cnt; i++, step_idx++) {
        (void)hanoi_try_move(&s_h, seq[i][0], seq[i][1]);
    }
    clear_temp_state();
    render_hanoi_now(true);
    layout_pegs();
}

void desk_hanoi_sim_set_ui(int8_t selected, uint8_t notice, bool confirm_reset)
{
    s_sel = (selected >= -1 && selected < 3) ? selected : -1;
    s_notice = notice;
    s_confirm_reset = confirm_reset;
    render_hanoi_now(true);
}

void desk_hanoi_sim_tap_peg(uint8_t peg)
{
    hanoi_do_tap_peg(peg);
}

void desk_hanoi_sim_undo(void)
{
    undo_action();
}

void desk_hanoi_sim_reset_action(void)
{
    reset_action();
}

void desk_hanoi_sim_diff_action(uint8_t n)
{
    diff_action(n);
}
#endif
