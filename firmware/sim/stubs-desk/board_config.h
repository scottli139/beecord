// 宿主仿真板级配置（对齐 2.16：480×480 桌面形态 + 桌面 toast 令牌）。
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#define BOARD_UI_FORM_DESK 1 // UI 形态：桌面固定导航（desktop/desk_*）
#define BOARD_NAME "ESP32-S3-Touch-AMOLED-2.16"
#define BOARD_MODEL_SHORT "2.16"
#define BOARD_LCD_H_RES 480
#define BOARD_LCD_V_RES 480
#define BOARD_LCD_BITS_PER_PIXEL 16
#define BOARD_DISPLAY_BUFFER_LINES 40

#define BOARD_SD_MOUNT_POINT "/sdcard"

// 桌面端 Toast 令牌（与 2.16 board_config.h 一致）
#define UI_TOAST_TOP 16
#define UI_TOAST_RADIUS 20
#define UI_TOAST_BORDER_W 1
#define UI_TOAST_BORDER_HEX 0x414146
#define UI_TOAST_BG_HEX 0x2C2C2E
#define UI_TOAST_BG_OPA 248

#endif // BOARD_CONFIG_H
