#pragma once

#include "driver/gpio.h"
#include "sdkconfig.h"

#define BOARD_UI_FORM_DESK 1
// 屏幕方向自动 0°/180° 翻转（QMI8658 重力判定 + CO5300 MADCTL 硬件翻转）；2.06 与宿主仿真不定义
#define BOARD_AUTO_ROTATION 1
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

// 保持 BSP 默认 400kHz：实机验证降到 100kHz 后 CST9217 驱动频繁读失败并触发硬件复位，
// 手感发涩需多点几次；电源轨守护、ADC 防误写和 I2C 探活退避用于缓解共享总线异常、降低电源轨
// 被错写与崩溃风险，但不能消除全部共享 I2C／PMIC 间歇异常。
#define BOARD_TOUCH_SCL_SPEED_HZ CONFIG_BSP_I2C_CLK_SPEED_HZ
#define BOARD_TOUCH_RST_GPIO GPIO_NUM_40
#define BOARD_TOUCH_INT_GPIO GPIO_NUM_11
#define BOARD_TOUCH_SWAP_XY 1
#define BOARD_TOUCH_MIRROR_X 0
#define BOARD_TOUCH_MIRROR_Y 1

// 按键电气行为已实测：BOOT 保留；PWR 使用 AXP2101 PKEY_SHORT_IRQ；KEY3 使用 GPIO18。
#define BOARD_KEY_BOOT_ENABLED 0
#define BOARD_KEY_BOOT_GPIO GPIO_NUM_0
#define BOARD_KEY_BOOT_ACTIVE_LEVEL 0
#define BOARD_KEY_PWR_ENABLED 0
#define BOARD_KEY_PWR_GPIO GPIO_NUM_NC
#define BOARD_KEY_PWR_ACTIVE_LEVEL 0
#define BOARD_KEY_PWR_VIA_PMIC 1
#define BOARD_PWR_KEY_IRQ_ENABLED 1
#define BOARD_KEY_KEY3_ENABLED 1
#define BOARD_KEY_KEY3_GPIO GPIO_NUM_18
#define BOARD_KEY_KEY3_ACTIVE_LEVEL 0
