// 宿主仿真板级接口（board.h）：只声明仿真所需子集；显示/锁由 sim_board.c 实现，
// 触控返回未找到（指针输入由 SDL 鼠标承担）。
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "board_config.h"
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display);
bool board_display_lock(uint32_t timeout_ms);
void board_display_unlock(void);
esp_err_t board_display_brightness_init(void);
void board_display_brightness_set(uint8_t brightness);
bool board_display_low_power_supported(void);
bool board_display_rotation_supported(void);
esp_err_t board_display_dummy_draw_set(bool enable);
esp_err_t board_display_panel_sleep_set(bool sleep);
esp_err_t board_display_panel_display_set(bool on);
bool board_display_lvgl_pause_supported(void);
bool board_display_lvgl_pause_from_worker(void);
bool board_display_lvgl_resume_worker(void);
esp_err_t board_touch_new(esp_lcd_touch_handle_t *out_touch,
                          esp_lcd_panel_io_handle_t *out_io);

static inline void board_touch_io_stats(uint32_t *out_calls, uint32_t *out_attempts,
                                        uint32_t *out_first_fail, uint32_t *out_retry_ok,
                                        uint32_t *out_final_fail)
{
    if (out_calls != NULL) *out_calls = 0u;
    if (out_attempts != NULL) *out_attempts = 0u;
    if (out_first_fail != NULL) *out_first_fail = 0u;
    if (out_retry_ok != NULL) *out_retry_ok = 0u;
    if (out_final_fail != NULL) *out_final_fail = 0u;
}

#ifdef __cplusplus
}
#endif

#endif // BOARD_H
