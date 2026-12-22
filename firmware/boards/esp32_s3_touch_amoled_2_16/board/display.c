#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_16.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"

static const char *TAG = "board_display";

static esp_lcd_panel_handle_t s_panel;
static lv_display_t *s_disp;
static bool s_dummy_draw_on;
static bool s_panel_asleep;
static bool s_panel_display_off;

static void display_rounder_event_cb(lv_event_t *event)
{
    lv_area_t *area = lv_event_get_param(event);
    area->x1 = (area->x1 >> 1) << 1;
    area->y1 = (area->y1 >> 1) << 1;
    area->x2 = ((area->x2 >> 1) << 1) + 1;
    area->y2 = ((area->y2 >> 1) << 1) + 1;
}

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display)
{
    ESP_RETURN_ON_FALSE(out_display != NULL, ESP_ERR_INVALID_ARG, TAG, "null output");
    *out_display = NULL;

    esp_lv_adapter_config_t adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_cfg.task_priority = task_priority;
    adapter_cfg.task_stack_size = task_stack;
    adapter_cfg.task_max_delay_ms = 500;
    adapter_cfg.stack_in_psram = true;
    ESP_RETURN_ON_ERROR(esp_lv_adapter_init(&adapter_cfg), TAG, "adapter init failed");

    const bsp_display_config_t bsp_cfg = {
        .max_transfer_sz = BOARD_LCD_H_RES * BOARD_LCD_V_RES * BOARD_LCD_BITS_PER_PIXEL / 8,
    };
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_RETURN_ON_ERROR(bsp_display_new(&bsp_cfg, &panel, &io), TAG, "display init failed");
    s_panel = panel;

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
    s_disp = disp;
    lv_display_add_event_cb(disp, display_rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);
    ESP_RETURN_ON_ERROR(esp_lv_adapter_start(), TAG, "adapter start failed");
    *out_display = disp;
    return ESP_OK;
}

bool board_display_low_power_supported(void)
{
    return s_panel != NULL && s_disp != NULL;
}

bool board_display_lvgl_pause_supported(void)
{
    return s_panel != NULL && s_disp != NULL;
}

bool board_display_lvgl_pause_from_worker(void)
{
    return esp_lv_adapter_pause(0) == ESP_OK;
}

bool board_display_lvgl_resume_worker(void)
{
    return esp_lv_adapter_resume() == ESP_OK;
}

// 以下原子封装均须调用方持有 board_display_lock()；dummy draw 开启期间 LVGL 不向面板发 SPI。
esp_err_t board_display_dummy_draw_set(bool enable)
{
    ESP_RETURN_ON_FALSE(board_display_low_power_supported(), ESP_ERR_NOT_SUPPORTED, TAG,
                        "low power unsupported");
    if (s_dummy_draw_on == enable) {
        return ESP_OK;
    }
    const esp_err_t ret = esp_lv_adapter_set_dummy_draw(s_disp, enable);
    ESP_RETURN_ON_ERROR(ret, TAG, "set dummy draw %d failed", (int)enable);
    s_dummy_draw_on = enable;
    return ESP_OK;
}

esp_err_t board_display_panel_sleep_set(bool sleep)
{
    ESP_RETURN_ON_FALSE(s_panel != NULL, ESP_ERR_INVALID_STATE, TAG, "panel not ready");
    if (s_panel_asleep == sleep) {
        return ESP_OK;
    }
    const esp_err_t ret = esp_lcd_panel_disp_sleep(s_panel, sleep);
    ESP_RETURN_ON_ERROR(ret, TAG, "panel disp_sleep(%d) failed", (int)sleep);
    s_panel_asleep = sleep;
    if (!sleep) {
        s_panel_display_off = false; // 驱动唤醒 init 已含 DISPON
    }
    return ESP_OK;
}

esp_err_t board_display_panel_display_set(bool on)
{
    ESP_RETURN_ON_FALSE(s_panel != NULL, ESP_ERR_INVALID_STATE, TAG, "panel not ready");
    if (s_panel_display_off == !on) {
        return ESP_OK;
    }
    const esp_err_t ret = esp_lcd_panel_disp_on_off(s_panel, on);
    ESP_RETURN_ON_ERROR(ret, TAG, "panel disp_on_off(%d) failed", (int)on);
    s_panel_display_off = !on;
    return ESP_OK;
}
