// 宿主仿真脚本化指针实现（sim_pointer.c）。
// 事件表按时间升序应用；符号操作（录音页三钮）在生效时刻才解析坐标——
// 布局在场景装配后已稳定，且解析走产品调试接口，坐标始终跟随真实布局。
#include "sim_pointer.h"

#include <stdio.h>

#include "board_config.h"
#ifdef BOARD_UI_FORM_WATCH
#include "scr_rec.h"
#endif

#define SIM_POINTER_MAX_EVENTS 24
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

static bool resolve_op(uint8_t op, int32_t *x, int32_t *y)
{
#ifdef BOARD_UI_FORM_WATCH
    return scr_rec_debug_op_center(op, x, y);
#else
    (void)op;
    (void)x;
    (void)y;
    return false;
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
                fprintf(stderr, "[sim] ptr t=%ums down op=%d 解析失败（页面未显示？），跳过\n",
                        e->at_ms, (int)e->op);
                continue;
            }
        }
        s_pressed = true;
        s_point_x = x;
        s_point_y = y;
        fprintf(stderr, "[sim] ptr t=%ums down (%ld,%ld)\n", e->at_ms, (long)x, (long)y);
    }
}
