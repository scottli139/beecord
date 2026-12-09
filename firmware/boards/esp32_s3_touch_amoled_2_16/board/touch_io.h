#pragma once

#include "board.h"

esp_err_t board_touch_io_new(i2c_master_bus_handle_t bus, esp_lcd_panel_io_handle_t *out_io);
