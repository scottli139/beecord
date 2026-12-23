// Beecord 2.16 桌面宿主仿真 LVGL 配置（firmware/sim/lv_conf.h）。
// 与固件 sdkconfig 对齐：RGB565、CLIB malloc、字体压缩支持、Montserrat 16/20
// （桌面图标字形）；SDL 仅软件渲染后端（无头截图与窗口共用同一渲染路径）。
#pragma once
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565
#define LV_USE_IMAGE 1
#define LV_DRAW_SW_SUPPORT_RGB565A8 1 // 与固件 sdkconfig 显式一致

// malloc 走 C 库（与固件 CONFIG_LV_USE_CLIB_MALLOC 一致）
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_USE_OS LV_OS_NONE
#define LV_DEF_REFR_PERIOD 33
#define LV_DPI_DEF 130

// 日志：仿真期保留 WARN 以上，printf 输出
#define LV_USE_LOG 1
#define LV_LOG_LEVEL 2 // LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

// 字体：与固件一致（lv_font_conv 产物）+ 桌面图标字形
#define LV_USE_FONT_COMPRESSED 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

// SDL：软件渲染，1:1 窗口；无头模式不初始化 SDL（帧缓冲显示）
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH "SDL.h"
#define LV_SDL_BACKEND LV_SDL_BACKEND_SW
#define LV_SDL_RENDER_MODE LV_DISPLAY_RENDER_MODE_DIRECT
#define LV_SDL_BUF_COUNT 1
#define LV_SDL_ACCELERATED 0
#define LV_SDL_FULLSCREEN 0
#define LV_SDL_DIRECT_EXIT 1
#define LV_SDL_MOUSEWHEEL_MODE LV_SDL_MOUSEWHEEL_MODE_ENCODER

// 快照走自有帧缓冲转储，不用 LVGL snapshot 组件
#define LV_USE_SNAPSHOT 0
