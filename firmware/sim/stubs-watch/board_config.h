// 宿主仿真板级配置（对齐 2.06：410×502 手表形态；toast 令牌与 2.06 实机一致——
// 板级 board_config.h 无 UI_TOAST_* 覆盖，取 theme.h 缺省手表值）。
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#define BOARD_UI_FORM_WATCH 1 // UI 形态：手表 tileview 页面（scr_*/ui_task）
#define BOARD_NAME "ESP32-S3-Touch-AMOLED-2.06"
#define BOARD_MODEL_SHORT "2.06"
#define BOARD_LCD_H_RES 410
#define BOARD_LCD_V_RES 502
#define BOARD_LCD_BITS_PER_PIXEL 16
#define BOARD_DISPLAY_BUFFER_LINES 40

#define BOARD_SD_MOUNT_POINT "/sdcard"

#endif // BOARD_CONFIG_H
