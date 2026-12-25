#pragma once

#include "esp_lcd_touch.h"
#include "lvgl.h"

typedef struct {
    lv_display_t *disp;
    esp_lcd_touch_handle_t handle;
} esp_lv_adapter_touch_config_t;

#define ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp_, touch_) \
    (esp_lv_adapter_touch_config_t) { .disp = (disp_), .handle = (touch_) }

typedef struct {
    esp_err_t (*custom_touch_read)(esp_lcd_touch_handle_t tp,
                                   esp_lcd_touch_point_data_t *points, uint8_t *count,
                                   uint8_t max_count, void *user_ctx);
    void *user_ctx;
} esp_lv_adapter_touch_callbacks_t;

lv_indev_t *esp_lv_adapter_register_touch(const esp_lv_adapter_touch_config_t *config);
esp_err_t esp_lv_adapter_set_touch_callbacks(lv_indev_t *touch,
                                             const esp_lv_adapter_touch_callbacks_t *cbs);
bool esp_lv_adapter_touch_notify_interrupt(lv_indev_t *touch);
