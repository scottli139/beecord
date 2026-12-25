// 宿主仿真脚本化指针实现（sim_pointer.c）。
// 事件表按时间升序应用；符号操作（录音页三钮）在生效时刻才解析坐标——
// 布局在场景装配后已稳定，且解析走产品调试接口，坐标始终跟随真实布局。
#include "sim_pointer.h"

#include <stdio.h>

#include "board_config.h"
#ifdef BOARD_UI_FORM_WATCH
#include "scr_rec.h"
#else
#include "desk_hanoi.h"
#ifdef BEECORD_HAS_METRONOME
#include "desk_metronome.h"
#endif
#include "desk_home.h"
#include "desk_shell.h"
#include "desk_widgets.h"
#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#include "desk_settings.h"
#endif
#endif

#define SIM_POINTER_MAX_EVENTS 128
#define SIM_POINTER_TAP_HOLD_MS 100u
#define SIM_POINTER_OP_MOVE (-2)

typedef struct {
    uint32_t at_ms;
    bool down;   // true=按下或移动（带坐标） false=松开
    int8_t op;   // >=0：符号操作；-1：使用 x/y；-2：保持按下并移动
    int32_t x;
    int32_t y;
    bool fired;
} ptr_event_t;

static lv_indev_t *s_indev;
static ptr_event_t s_events[SIM_POINTER_MAX_EVENTS];
static uint32_t s_event_count;
static bool s_pressed;
static int32_t s_point_x;
static int32_t s_point_y;
static bool s_ptr_failed;

static void pointer_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point.x = s_point_x;
    data->point.y = s_point_y;
}

void sim_pointer_init(lv_display_t *disp)
{
    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, pointer_read);
    lv_indev_set_display(s_indev, disp);
    s_ptr_failed = false;
}

bool sim_pointer_failed(void)
{
    return s_ptr_failed;
}

static bool push_event(uint32_t at_ms, bool down, int8_t op, int32_t x, int32_t y)
{
    if (s_event_count >= SIM_POINTER_MAX_EVENTS) {
        fprintf(stderr, "[sim] 指针事件表满（%d）\n", SIM_POINTER_MAX_EVENTS);
        return false;
    }
    ptr_event_t *e = &s_events[s_event_count];
    e->at_ms = at_ms;
    e->down = down;
    e->op = op;
    e->x = x;
    e->y = y;
    e->fired = false;
    s_event_count++;
    return true;
}

void sim_pointer_down(uint32_t at_ms, int32_t x, int32_t y)
{
    (void)push_event(at_ms, true, -1, x, y);
}

void sim_pointer_move(uint32_t at_ms, int32_t x, int32_t y)
{
    (void)push_event(at_ms, true, SIM_POINTER_OP_MOVE, x, y);
}

void sim_pointer_up(uint32_t at_ms)
{
    (void)push_event(at_ms, false, -1, 0, 0);
}

void sim_pointer_tap(uint32_t at_ms, int32_t x, int32_t y)
{
    sim_pointer_down(at_ms, x, y);
    sim_pointer_up(at_ms + SIM_POINTER_TAP_HOLD_MS);
}

#ifndef BOARD_UI_FORM_WATCH
static bool chain_hidden(lv_obj_t *o)
{
    while (o != NULL) {
        if (lv_obj_is_hidden(o)) {
            return true;
        }
        o = lv_obj_get_parent(o);
    }
    return false;
}

static lv_obj_t *desk_op_obj(uint8_t op)
{
#ifdef BEECORD_HAS_PWR_WIDGET
    if (op >= 52u && op <= 77u) {
        return desk_pwr_sim_op_obj(op);
    }
    if (op == 78u) {
        return desk_settings_sim_diag_row_obj();
    }
#endif
    switch (op) {
    case 16: case 17: case 18:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_peg_obj((uint8_t)(op - 16u));
#else
        return NULL;
#endif
    case 19:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_undo_btn();
#else
        return NULL;
#endif
    case 20:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_reset_btn();
#else
        return NULL;
#endif
    case 21: case 22: case 23: case 24:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_diff_btn((uint8_t)(op - 21u));
#else
        return NULL;
#endif
    case 25:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_back_btn();
#else
        return NULL;
#endif
    case 26:
#ifdef BEECORD_HAS_HANOI
        return desk_hanoi_sim_reccap_btn();
#else
        return NULL;
#endif
    case 27:
        return desk_widgets_sim_card_obj(0u);
    case 28: {
        const int hs = desk_widgets_sim_hanoi_slot();
        return hs >= 0 ? desk_widgets_sim_card_obj((uint8_t)hs) : NULL;
    }
#ifdef BEECORD_HAS_METRONOME
    case 36: {
        const int ms = desk_widgets_sim_metronome_slot();
        return ms >= 0 ? desk_widgets_sim_card_obj((uint8_t)ms) : NULL;
    }
    case 37: return desk_metronome_sim_crown_btn();
    case 38: return desk_metronome_sim_window_obj();
    case 39: return desk_metronome_sim_vol_btn();
    case 40: return desk_metronome_sim_back_btn();
    case 41: return desk_metronome_sim_rec_btn();
    case 42: case 43: case 44: case 45:
        return desk_metronome_sim_bpm_btn((uint8_t)(op - 42u));
    case 46: case 47: case 48: case 49: case 50:
        return desk_metronome_sim_meter_btn((uint8_t)(op - 46u));
#endif
    case 29: case 30: case 31: case 32: case 33:
        return desk_shell_sim_nav_item_obj((uint8_t)(op - 29u));
    case 34:
        return desk_home_sim_record_btn();
    case 35: {
        lv_obj_t *btn = desk_home_sim_record_btn();
        return btn != NULL ? lv_obj_get_child(btn, 0) : NULL;
    }
    default:
        return NULL;
    }
}
#endif

static bool resolve_op(uint8_t op, int32_t *x, int32_t *y)
{
#ifdef BOARD_UI_FORM_WATCH
    return scr_rec_debug_op_center(op, x, y);
#else
    lv_obj_t *o = desk_op_obj(op);
    if (o == NULL || chain_hidden(o)) {
        return false;
    }
    lv_area_t a;
#ifdef BEECORD_HAS_PWR_WIDGET
    if (op >= 53u && op <= 78u) {
        lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF);
        lv_obj_update_layout(lv_obj_get_parent(o));
    }
#endif
    lv_obj_get_coords(o, &a);
    if (a.x2 <= a.x1 || a.y2 <= a.y1) {
        return false;
    }
    *x = ((int32_t)a.x1 + (int32_t)a.x2) / 2;
    *y = ((int32_t)a.y1 + (int32_t)a.y2) / 2;
    if (op == 27u || op == 28u || op == 36u || op == 52u) {
        // 列表卡：完整可见时取卡中心；第 3 卡露出 peek 时取可见区域中点（真实点 peek 标题行）；
        // 完全滚出视口时先滚入再取中心。
        lv_obj_t *list = desk_widgets_sim_list_obj();
        if (list != NULL) {
            lv_area_t la;
            lv_obj_get_coords(list, &la);
            if (a.y2 < la.y1 || a.y1 > la.y2) {
                lv_obj_scroll_to_view(o, LV_ANIM_OFF);
                lv_obj_update_layout(list);
                lv_obj_get_coords(o, &a);
                lv_obj_get_coords(list, &la);
            }
            const int32_t vy1 = a.y1 > la.y1 ? a.y1 : la.y1;
            const int32_t vy2 = a.y2 < la.y2 ? a.y2 : la.y2;
            if (vy2 > vy1 + 8) {
                *y = (a.y1 >= la.y1 && a.y2 <= la.y2)
                         ? ((int32_t)a.y1 + (int32_t)a.y2) / 2
                         : (vy1 + vy2) / 2;
            }
        }
    }
    return true;
#endif
}

bool sim_pointer_down_op(uint32_t at_ms, uint8_t op)
{
    int32_t x = 0;
    int32_t y = 0;
    if (!resolve_op(op, &x, &y)) {
        // 登记时页面可能尚未装配：允许入表，生效时刻再解析一次
        return push_event(at_ms, true, (int8_t)op, 0, 0);
    }
    return push_event(at_ms, true, (int8_t)op, x, y);
}

bool sim_pointer_tap_op(uint32_t at_ms, uint8_t op)
{
    if (!sim_pointer_down_op(at_ms, op)) {
        return false;
    }
    return push_event(at_ms + SIM_POINTER_TAP_HOLD_MS, false, -1, 0, 0);
}

void sim_pointer_apply(uint32_t now_ms)
{
    for (uint32_t i = 0; i < s_event_count; i++) {
        ptr_event_t *e = &s_events[i];
        if (e->fired || e->at_ms > now_ms) {
            continue;
        }
        e->fired = true;
        if (!e->down) {
            s_pressed = false;
            fprintf(stderr, "[sim] ptr t=%ums up\n", e->at_ms);
            continue;
        }
        int32_t x = e->x;
        int32_t y = e->y;
        if (e->op == SIM_POINTER_OP_MOVE) {
            if (!s_pressed) {
                fprintf(stderr, "[sim] ptr t=%ums move 前未按下，跳过\n", e->at_ms);
                continue;
            }
            s_point_x = x;
            s_point_y = y;
            fprintf(stderr, "[sim] ptr t=%ums move (%ld,%ld)\n", e->at_ms, (long)x, (long)y);
            continue;
        }
        if (e->op >= 0) {
            if (!resolve_op((uint8_t)e->op, &x, &y)) {
                s_ptr_failed = true;
                fprintf(stderr, "EXPECT FAIL: ptr target op=%d resolve failed (hidden or missing) at t=%ums\n",
                        (int)e->op, e->at_ms);
                continue;
            }
        }
        s_pressed = true;
        s_point_x = x;
        s_point_y = y;
        fprintf(stderr, "[sim] ptr t=%ums down (%ld,%ld)\n", e->at_ms, (long)x, (long)y);
    }
}
