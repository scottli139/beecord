#pragma once

#include "driver/gpio.h"
#include "sdkconfig.h"

#define BOARD_NAME "ESP32-S3-Touch-AMOLED-2.16"
#define BOARD_MODEL_SHORT "2.16"
#define BOARD_LCD_H_RES 480
#define BOARD_LCD_V_RES 480
#define BOARD_LCD_BITS_PER_PIXEL 16
#define BOARD_DISPLAY_BUFFER_LINES 40

// 桌面端 Toast 令牌（ux-desktop §6 原型：top 16、r20、1px #414146 描边、card2 97% 底）；
// theme.h 缺省值为 2.06 手表实测，不在此覆盖即保持手表行为。
#define UI_TOAST_TOP 16
#define UI_TOAST_RADIUS 20
#define UI_TOAST_BORDER_W 1
#define UI_TOAST_BORDER_HEX 0x414146
#define UI_TOAST_BG_HEX 0x2C2C2E
#define UI_TOAST_BG_OPA 248

#define BOARD_SD_MOUNT_POINT "/sdcard"
#define BOARD_SD_CLK GPIO_NUM_2
#define BOARD_SD_CMD GPIO_NUM_1
#define BOARD_SD_D0 GPIO_NUM_3

#define BOARD_TOUCH_SCL_SPEED_HZ CONFIG_BSP_I2C_CLK_SPEED_HZ
#define BOARD_TOUCH_RST_GPIO GPIO_NUM_40
#define BOARD_TOUCH_SWAP_XY 1
#define BOARD_TOUCH_MIRROR_X 0
#define BOARD_TOUCH_MIRROR_Y 1

// 按键业务动作全部禁用；候选 GPIO 仅供 keylvl 原始电平只读诊断，不配置上拉或事件。
#define BOARD_KEY_BOOT_ENABLED 0
#define BOARD_KEY_BOOT_GPIO GPIO_NUM_0
#define BOARD_KEY_BOOT_ACTIVE_LEVEL 0
#define BOARD_KEY_PWR_ENABLED 0
#define BOARD_KEY_PWR_GPIO GPIO_NUM_16
#define BOARD_KEY_PWR_ACTIVE_LEVEL 0
#define BOARD_KEY_KEY3_ENABLED 0
#define BOARD_KEY_KEY3_GPIO GPIO_NUM_18
#define BOARD_KEY_KEY3_ACTIVE_LEVEL 0
