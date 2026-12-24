#include "board.h"

#include "esp_check.h"
#include "esp_lcd_touch_ft5x06.h"
#include "touch_io.h"

static const char *TAG = "board_touch";

esp_err_t board_touch_new(esp_lcd_touch_handle_t *out_touch,
                          esp_lcd_panel_io_handle_t *out_io)
{
    ESP_RETURN_ON_FALSE(out_touch != NULL && out_io != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "null output");
    *out_touch = NULL;
    *out_io = NULL;

    ESP_RETURN_ON_ERROR(board_touch_io_new(board_i2c_get_handle(), out_io), TAG,
                        "touch io init failed");
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = BOARD_TOUCH_RST_GPIO,
        .int_gpio_num = GPIO_NUM_NC,
        .levels = {.reset = 0, .interrupt = 0},
        .flags = {
            .swap_xy = BOARD_TOUCH_SWAP_XY,
            .mirror_x = BOARD_TOUCH_MIRROR_X,
            .mirror_y = BOARD_TOUCH_MIRROR_Y,
        },
    };
    return esp_lcd_touch_new_i2c_ft5x06(*out_io, &tp_cfg, out_touch);
}

void board_touch_set_inverted(bool inverted)
{
    (void)inverted;
}
