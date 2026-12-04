#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"

// FT5x06 专用有界 I2C 适配；IDF 通用 esp_lcd I2C 适配使用 -1 永久等待。
esp_err_t ui_touch_io_new(i2c_master_bus_handle_t bus, uint32_t scl_speed_hz,
                          esp_lcd_panel_io_handle_t *out_io);

#ifdef __cplusplus
}
#endif
