// 宿主仿真触控桩：类型与空实现（desk_task 的板级触控初始化在宿主返回未找到，
// 指针输入由 SDL 鼠标 indev 承担）。
#ifndef ESP_LCD_TOUCH_H
#define ESP_LCD_TOUCH_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void *esp_lcd_touch_handle_t;

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t strength;
    uint8_t track_id;
} esp_lcd_touch_point_data_t;

static inline esp_err_t esp_lcd_touch_del(esp_lcd_touch_handle_t tp)
{
    (void)tp;
    return ESP_OK;
}

static inline esp_err_t esp_lcd_touch_read_data(esp_lcd_touch_handle_t tp)
{
    (void)tp;
    return ESP_ERR_NOT_FOUND;
}

static inline esp_err_t esp_lcd_touch_get_data(esp_lcd_touch_handle_t tp,
                                               esp_lcd_touch_point_data_t *data,
                                               uint8_t *count, uint8_t max_count)
{
    (void)tp;
    (void)data;
    (void)max_count;
    if (count != NULL) {
        *count = 0;
    }
    return ESP_ERR_NOT_FOUND;
}

#ifdef __cplusplus
}
#endif

#endif // ESP_LCD_TOUCH_H
