// 触摸样本保持与容错纯状态机：仅在 read_data 成功时采用新点数/坐标；
// 按压期间的瞬时读失败做短预算原位保持（桥接 CST9220 松手报告发布窗口的 ACK 未就绪抖动，
// 不注入假位移），超预算即干净释放，避免长保持把松手拖慢或把下一次点按并入前一次按压。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TOUCH_HOLD_FAIL_BUDGET_MS 32u

typedef struct {
    bool pressed;
    bool fail_active;
    int32_t x;
    int32_t y;
    uint32_t fail_since_ms;
    uint32_t calls;
    uint32_t ok_reads;
    uint32_t fail_reads;
    uint32_t hold_frames;
    uint32_t timeout_releases;
    uint32_t press_edges;
    uint32_t release_edges;
} touch_hold_t;

typedef struct {
    int32_t x;
    int32_t y;
    uint8_t count;          // 交给指针输入层的点数语义：1=按下，0=释放
    bool held;              // 本次是否由失败保持输出
    bool timeout_release;   // 本次是否因连续失败超预算触发释放
} touch_hold_out_t;

void touch_hold_init(touch_hold_t *st);
bool touch_hold_is_pressed(const touch_hold_t *st);
void touch_hold_step(touch_hold_t *st, bool raw_ok, uint8_t raw_count,
                     int32_t raw_x, int32_t raw_y, uint32_t now_ms,
                     touch_hold_out_t *out);

#ifdef __cplusplus
}
#endif
