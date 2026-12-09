#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_16.h"
#include "esp_check.h"
#include "esp_lv_adapter.h"

static const char *TAG = "board_display";

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display)
{
    ESP_RETURN_ON_FALSE(out_display != NULL, ESP_ERR_INVALID_ARG, TAG, "null output");
    *out_display = NULL;

    esp_lv_adapter_config_t adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_cfg.task_priority = task_priority;
    adapter_cfg.task_stack_size = task_stack;
    adapter_cfg.task_max_delay_ms = 500;
    ESP_RETURN_ON_ERROR(esp_lv_adapter_init(&adapter_cfg), TAG, "adapter init failed");

    const bsp_display_config_t bsp_cfg = {
        .max_transfer_sz = BOARD_LCD_H_RES * BOARD_LCD_V_RES * BOARD_LCD_BITS_PER_PIXEL / 8,
    };
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_RETURN_ON_ERROR(bsp_display_new(&bsp_cfg, &panel, &io), TAG, "display init failed");

    // 先沿用内部 RAM 单缓冲，避免未经实测引入 PSRAM 刷新与额外内部 RAM 峰值。
    const esp_lv_adapter_display_config_t disp_cfg = {
        .panel = panel,
        .panel_io = io,
        .profile = {
            .interface = ESP_LV_ADAPTER_PANEL_IF_OTHER,
            .rotation = ESP_LV_ADAPTER_ROTATE_0,
            .hor_res = BOARD_LCD_H_RES,
            .ver_res = BOARD_LCD_V_RES,
            .buffer_height = BOARD_DISPLAY_BUFFER_LINES,
            .use_psram = false,
            .enable_ppa_accel = false,
            .require_double_buffer = false,
            .mono_layout = ESP_LV_ADAPTER_MONO_LAYOUT_NONE,
        },
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .te_sync = ESP_LV_ADAPTER_TE_SYNC_DISABLED(),
    };
    lv_display_t *disp = esp_lv_adapter_register_display(&disp_cfg);
    ESP_RETURN_ON_FALSE(disp != NULL, ESP_FAIL, TAG, "display registration failed");
    ESP_RETURN_ON_ERROR(esp_lv_adapter_start(), TAG, "adapter start failed");
    *out_display = disp;
    return ESP_OK;
}
