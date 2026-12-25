// 宿主仿真板级实现（sim_board.c）：显示锁（递归互斥，对齐 esp_lvgl_port 语义）、
// 显示创建转发 sim_display、触控未找到、亮度空操作；以及 touch_indev /
// ui_snapshot / keyd_gpio 的宿主桩（仿真不编译对应固件模块）。
#include "board.h"

#include <pthread.h>
#include <stdio.h>

#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "sim_display.h"
#include "sys/keyd_gpio.h"
#include "touch_indev.h"
#include "ui_snapshot.h"

static pthread_mutex_t s_disp_lock;
static bool s_disp_lock_inited;

static void disp_lock_init_once(void)
{
    if (!s_disp_lock_inited) {
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&s_disp_lock, &attr);
        pthread_mutexattr_destroy(&attr);
        s_disp_lock_inited = true;
    }
}

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display)
{
    (void)task_priority;
    (void)task_stack;
    if (out_display == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    disp_lock_init_once();
    *out_display = sim_display_get();
    return *out_display != NULL ? ESP_OK : ESP_FAIL;
}

bool board_display_lock(uint32_t timeout_ms)
{
    (void)timeout_ms;
    disp_lock_init_once();
    pthread_mutex_lock(&s_disp_lock);
    return true;
}

void board_display_unlock(void)
{
    pthread_mutex_unlock(&s_disp_lock);
}

esp_err_t board_display_brightness_init(void)
{
    return ESP_OK;
}

void board_display_brightness_set(uint8_t brightness)
{
    (void)brightness;
}

bool board_display_low_power_supported(void)
{
    return false;
}

bool board_display_rotation_supported(void)
{
#ifdef BOARD_UI_FORM_DESK
    return true;
#else
    return false;
#endif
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

#include "sys/power_axp.h"

void power_axp_request_power_flush(void)
{
    // 宿主仿真无 PMIC/NVS 电源落盘任务，空操作即可
}

void power_axp_request_expected_poweroff(bool expected)
{
    (void)expected;
    // 宿主仿真不写 NVS 人为关机标记
}

esp_err_t board_touch_new(esp_lcd_touch_handle_t *out_touch,
                          esp_lcd_panel_io_handle_t *out_io)
{
    (void)out_touch;
    (void)out_io;
    return ESP_ERR_NOT_FOUND; // 宿主无实体触控；SDL 鼠标 indev 由 sim_display 建
}

// ---------- touch_indev 桩 ----------

lv_indev_t *esp_lv_adapter_register_touch(const esp_lv_adapter_touch_config_t *config)
{
    (void)config;
    return NULL;
}

esp_err_t esp_lv_adapter_set_touch_callbacks(lv_indev_t *touch,
                                             const esp_lv_adapter_touch_callbacks_t *cbs)
{
    (void)touch;
    (void)cbs;
    return ESP_OK;
}

bool esp_lv_adapter_touch_notify_interrupt(lv_indev_t *touch)
{
    (void)touch;
    return false;
}

lv_indev_t *ui_touch_indev_create(lv_display_t *disp, esp_lcd_touch_handle_t touch)
{
    (void)disp;
    (void)touch;
    return NULL;
}

void ui_touch_indev_stats(uint32_t *total, uint32_t *errs)
{
    if (total != NULL) {
        *total = 0;
    }
    if (errs != NULL) {
        *errs = 0;
    }
}

// ---------- ui_snapshot 桩（仿真截图走 sim_display_dump_bmp） ----------

void ui_snapshot_execute_from_ui_task(void)
{
    ESP_LOGW("sim", "ui snapshot 在宿主仿真中无效（用 --shot 导帧缓冲）");
}

esp_err_t ui_snapshot_to_sdcard(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_snapshot_to_console(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_snapshot_console_emit(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_snapshot_request_async(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_snapshot_console_request_async(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_snapshot_wait_done(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return ESP_ERR_NOT_SUPPORTED;
}

// ---------- keyd_gpio 桩（实体键 GPIO 绑定不属于宿主仿真范围） ----------

esp_err_t keyd_gpio_init(void)
{
    return ESP_OK;
}

void keyd_gpio_dump_levels(void)
{
    printf("keyd gpio: 宿主仿真无 GPIO（键盘语义键经 sim_keys 注入）\n");
}

// ---------- desk_console / ui_console 桩（REPL 命令不进入宿主仿真；仿真控制走 CLI/键盘） ----------

#ifdef BOARD_UI_FORM_WATCH
#include "ui_console.h"

esp_err_t ui_console_register(void)
{
    return ESP_OK;
}
#else
esp_err_t desk_console_register(void)
{
    return ESP_OK;
}
#endif
