#include "board.h"

#include "esp_check.h"
#include "esp_lcd_touch_cst9217.h"
#include "touch_io.h"

static const char *TAG = "board_touch";
static esp_lcd_touch_handle_t s_tp;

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
        // 触摸由 LVGL indev 定时器 16ms 连续轮询：不配置 INT 中断脚，避免 esp_lvgl_adapter 进入 IRQ
        // 二值信号量门控（ISR 不唤醒 LVGL worker、信号量合并多次报告导致短点丢失与松手滞后）；INT 不承担唤醒。
        .int_gpio_num = GPIO_NUM_NC,
        .levels = {.reset = 0, .interrupt = 0},
        .flags = {
            .swap_xy = BOARD_TOUCH_SWAP_XY,
            .mirror_x = BOARD_TOUCH_MIRROR_X,
            .mirror_y = BOARD_TOUCH_MIRROR_Y,
        },
    };
    esp_err_t ret = esp_lcd_touch_new_i2c_cst9217(*out_io, &tp_cfg, out_touch);
    if (ret == ESP_OK) {
        s_tp = *out_touch;
    }
    return ret;
}

// 同时取反 mirror_x / mirror_y（swap_xy 不变）时，esp_lcd_touch_get_data 的输出严格变为
// 基准输出的 180° 旋转：(x, y) -> (x_max - x, y_max - y)，与面板 MADCTL MX/MY 同反一一对应。
// 调用方须持 LVGL 锁（LVGL 在锁内读触摸，故此处改 flags 与读取互斥）。
void board_touch_set_inverted(bool inverted)
{
    if (s_tp == NULL) {
        return;
    }
    const unsigned int flip = inverted ? 1u : 0u;
    s_tp->config.flags.mirror_x = (flip ^ (unsigned int)BOARD_TOUCH_MIRROR_X) & 1u;
    s_tp->config.flags.mirror_y = (flip ^ (unsigned int)BOARD_TOUCH_MIRROR_Y) & 1u;
}
