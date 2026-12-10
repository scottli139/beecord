// 宿主仿真显示（sim_display.h）：无头帧缓冲（截图用）与 SDL 窗口（交互用）。
// 两种模式共用同一 LVGL 软件渲染路径；无头模式帧缓冲即最终 RGB565 像素。
#pragma once

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// 无头：创建帧缓冲显示（flush 写入内存帧缓冲；分辨率取板级 BOARD_LCD_*）
lv_display_t *sim_display_create_headless(void);
// 交互：创建 SDL 窗口显示 + 鼠标/键盘 indev（键盘 indev 经 sim_keys 接管语义键）
lv_display_t *sim_display_create_sdl(void);
lv_display_t *sim_display_get(void);
lv_indev_t *sim_display_keyboard_indev(void);

// 无头帧缓冲（RGB565，BOARD_LCD_H_RES×BOARD_LCD_V_RES）；非无头模式返回 NULL
const uint16_t *sim_display_framebuffer(void);
// 帧缓冲写 24 位 BMP（与固件 ui_snapshot 同一 RGB565→RGB888 换算）
int sim_display_dump_bmp(const char *path);

#ifdef __cplusplus
}
#endif
