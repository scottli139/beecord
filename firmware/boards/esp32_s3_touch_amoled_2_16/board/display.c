#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_16.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "board_display";

static esp_lcd_panel_handle_t s_panel;
static lv_display_t *s_disp;
static bool s_dummy_draw_on;
static bool s_panel_asleep;
static bool s_panel_display_off;
static volatile bool s_inverted;

// CO5300 MADCTL 基准值为 BSP init 表写入的 0xA0（MY=1、MV=1、MX=0）。
// esp_lcd_panel_mirror(panel, mx, my) 设置 MADCTL 的 BIT(6)=MX、BIT(7)=MY 并保留 MV=1：
// 正向传 (false, true) 得 0xA0；180° 传 (true, false) 得 0x60，MX/MY 同反即旋转 180°。
// 只翻转扫描方向不改 GRAM 逻辑地址窗口，LVGL 局部/全量位图与布局无需任何改动。
static esp_err_t apply_panel_mirror(bool inverted)
{
    if (s_panel == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_lcd_panel_mirror(s_panel, inverted, !inverted);
}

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
    // pdMS_TO_TICKS 向下取整：HZ=100 时默认最小延时 1ms 折算为 0 tick，lv_timer_handler 连续返回
    // <10ms 时 ulTaskNotifyTake(pdTRUE, 0) 不阻塞会饿死 IDLE0；保证最小延时至少折合 1 个 tick。
    adapter_cfg.task_min_delay_ms =
        (1000u + (uint32_t)configTICK_RATE_HZ - 1u) / (uint32_t)configTICK_RATE_HZ;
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
        // Deep Standby 唤醒重跑 init 表会把 MADCTL(0x36) 重置回基准 0xA0，这里恢复当前方向
        ESP_RETURN_ON_ERROR(apply_panel_mirror(board_display_rotation_get()), TAG,
                            "restore MADCTL after wake failed");
    }
    return ESP_OK;
}

bool board_display_rotation_supported(void)
{
    return s_panel != NULL && s_disp != NULL;
}

esp_err_t board_display_rotation_set(bool inverted)
{
    ESP_RETURN_ON_FALSE(s_panel != NULL, ESP_ERR_INVALID_STATE, TAG, "panel not ready");
    ESP_RETURN_ON_ERROR(apply_panel_mirror(inverted), TAG, "mirror(%d) failed", (int)inverted);
    board_touch_set_inverted(inverted);
    __atomic_store_n(&s_inverted, inverted, __ATOMIC_RELAXED);

    // PARTIAL 渲染模式下 LVGL 只重绘脏区域；MADCTL 切换后未标脏的旧像素不会自动重排方向，
    // 会出现"仅局部（如时间）翻转、其余仍是旧方向"的混杂。这里只标脏所有 layer 并把刷新
    // timer 标记为就绪（纯标志位操作），由 LVGL worker 在自己的任务栈上下文里全屏重绘；
    // 绝不跨任务直接调 lv_refr_now（非 worker 栈仅 4KB，全屏渲染会栈溢出/死锁）。
    // dummy draw 或面板休眠期间只写 MADCTL/触摸 flags，不推进渲染以免脏标记被 dummy draw 消费。
    if (s_dummy_draw_on || s_panel_asleep) {
        return ESP_OK;
    }
    (void)lv_obj_invalidate(lv_screen_active());
    (void)lv_obj_invalidate(lv_layer_top());
    (void)lv_obj_invalidate(lv_layer_bottom());
    (void)lv_obj_invalidate(lv_layer_sys());
    lv_timer_t *refr_timer = lv_display_get_refr_timer(s_disp);
    if (refr_timer != NULL) {
        lv_timer_ready(refr_timer);
    }
    return ESP_OK;
}

bool board_display_rotation_get(void)
{
    return __atomic_load_n(&s_inverted, __ATOMIC_RELAXED);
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
