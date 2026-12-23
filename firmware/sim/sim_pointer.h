// 宿主仿真脚本化指针（sim_pointer.h）：无头模式下经真实 LVGL pointer indev
// 注入按下/松开序列，驱动与实机触控相同的事件路径（命中测试 → PRESSED/
// PRESSING/RELEASED/CLICKED），用于录音页触屏操作与"按住停止"流程回归。
// 仅无头模式创建（交互模式指针由 SDL 鼠标承担）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// 创建脚本化 pointer indev（无头显示就绪后调用）
void sim_pointer_init(lv_display_t *disp);

// 定时按下/移动/松开（虚拟毫秒；坐标为屏幕像素）。重复调用按时间先后生效。
void sim_pointer_down(uint32_t at_ms, int32_t x, int32_t y);
void sim_pointer_move(uint32_t at_ms, int32_t x, int32_t y);
void sim_pointer_up(uint32_t at_ms);
// 单击 = 按下 + 100ms 后松开
void sim_pointer_tap(uint32_t at_ms, int32_t x, int32_t y);

// 符号操作（仅 2.06 手表形态）：坐标在生效时刻经 scr_rec_debug_op_center
// 从实时布局解析（op：0=暂停/继续 1=标记 2=按住停止）；非手表形态返回 false
bool sim_pointer_down_op(uint32_t at_ms, uint8_t op);
bool sim_pointer_tap_op(uint32_t at_ms, uint8_t op);

// 桌面形态（非 BOARD_UI_FORM_WATCH）符号操作码 16..35：
// 16..18=h-a/b/c 19=h-undo 20=h-reset 21..24=h-d3..d6 25=h-back 26=h-reccap
// 27=card-med 28=card-hanoi 29..33=nav-home/list/widgets/sync/settings
// 34=home-recbtn 35=home-recdot（坐标在生效时刻按实时 lv_obj_get_coords 中心解析，隐藏则判失败）
bool sim_pointer_failed(void);

// 主循环在每个虚拟时刻推进前调用：把到期的脚本事件应用到 indev 状态
void sim_pointer_apply(uint32_t now_ms);

#ifdef __cplusplus
}
#endif
