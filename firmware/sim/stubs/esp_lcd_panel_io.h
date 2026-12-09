// 宿主仿真 LCD panel io 桩：仅提供句柄类型与删除函数（触控走 SDL 鼠标）。
#ifndef ESP_LCD_PANEL_IO_H
#define ESP_LCD_PANEL_IO_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void *esp_lcd_panel_io_handle_t;

static inline esp_err_t esp_lcd_panel_io_del(esp_lcd_panel_io_handle_t io)
{
    (void)io;
    return ESP_OK;
}

#ifdef __cplusplus
}
#endif

#endif // ESP_LCD_PANEL_IO_H
