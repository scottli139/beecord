#pragma once

#include "esp_lcd_touch.h"
#include "lvgl.h"

typedef struct {
    lv_display_t *disp;
    esp_lcd_touch_handle_t handle;
} esp_lv_adapter_touch_config_t;

#define ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, touch) \
    (esp_lv_adapter_touch_config_t) { .disp = (disp), .handle = (touch) }

lv_indev_t *esp_lv_adapter_register_touch(const esp_lv_adapter_touch_config_t *config);
