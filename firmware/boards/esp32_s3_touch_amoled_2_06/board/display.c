#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_06.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "board_display";

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display)
{
    ESP_RETURN_ON_FALSE(out_display != NULL, ESP_ERR_INVALID_ARG, TAG, "null output");
    *out_display = NULL;

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = task_priority;
    port_cfg.task_stack = task_stack;
    port_cfg.task_max_sleep_ms = 500;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_cfg), TAG, "lvgl_port_init failed");

    // 保持已验证的 SPI 刷新路径；BSP 的 bsp_display_start 会误走 RGB 专用回调。
    const bsp_display_config_t bsp_cfg = {
        .max_transfer_sz = BOARD_LCD_H_RES * BOARD_LCD_V_RES * BOARD_LCD_BITS_PER_PIXEL / 8,
    };
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_RETURN_ON_ERROR(bsp_display_new(&bsp_cfg, &panel, &io), TAG, "display init failed");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = BOARD_LCD_H_RES * BOARD_DISPLAY_BUFFER_LINES,
        .double_buffer = false,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {.swap_xy = false, .mirror_x = false, .mirror_y = false},
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .sw_rotate = false,
            .swap_bytes = true,
        },
    };
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    ESP_RETURN_ON_FALSE(disp != NULL, ESP_FAIL, TAG, "lvgl_port_add_disp failed");
    *out_display = disp;
    return ESP_OK;
}

// 2.06 本阶段保持原纯黑层熄屏（esp_lvgl_port 架构另评），不支持面板低功耗接口。
bool board_display_low_power_supported(void)
{
    return false;
}

esp_err_t board_display_dummy_draw_set(bool enable)
{
    (void)enable;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t board_display_panel_sleep_set(bool sleep)
{
    (void)sleep;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t board_display_panel_display_set(bool on)
{
    (void)on;
    return ESP_ERR_NOT_SUPPORTED;
}

bool board_display_rotation_supported(void)
{
    return false;
}

esp_err_t board_display_rotation_set(bool inverted)
{
    (void)inverted;
    return ESP_ERR_NOT_SUPPORTED;
}

bool board_display_rotation_get(void)
{
    return false;
}

// 2.06 本阶段不接 LVGL worker 事件化暂停（保持 esp_lvgl_port 原行为）
bool board_display_lvgl_pause_supported(void)
{
    return false;
}

bool board_display_lvgl_pause_from_worker(void)
{
    return false;
}

bool board_display_lvgl_resume_worker(void)
{
    return false;
}
