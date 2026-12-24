#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "board_config.h"
#include "driver/i2c_master.h"
#include "driver/sdmmc_host.h"
#include "esp_codec_dev.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "esp_vfs_fat.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

i2c_master_bus_handle_t board_i2c_get_handle(void);
const char *board_i2c_device_name(uint8_t addr);
esp_codec_dev_handle_t board_audio_codec_microphone_init(void);
esp_codec_dev_handle_t board_audio_codec_speaker_init(void);
// 空闲关麦后静默残留 I²S TX 通道释放其 APB_FREQ_MAX PM 锁（2.16 P2 用；2.06 空操作返回 ESP_OK）。
// 调用方须确保扬声器未播放且麦会话已关闭。
esp_err_t board_audio_quiesce_idle_tx(void);

esp_err_t board_sdcard_mount(bool format_if_mount_failed);
esp_err_t board_sdcard_unmount(void);
sdmmc_card_t *board_sdcard_get(void);

esp_err_t board_display_init(uint8_t task_priority, uint32_t task_stack,
                             lv_display_t **out_display);
esp_err_t board_touch_new(esp_lcd_touch_handle_t *out_touch,
                          esp_lcd_panel_io_handle_t *out_io);
// timeout_ms=0 表示永久等待；非零值表示限时等待。获取成功返回 true。
bool board_display_lock(uint32_t timeout_ms);
void board_display_unlock(void);
esp_err_t board_display_brightness_init(void);
void board_display_brightness_set(uint8_t brightness);

// 面板低功耗与渲染旁路控制：仅 2.16 支持（CO5300 + esp_lv_adapter）；2.06 与仿真返回 false 并走桩。
bool board_display_low_power_supported(void);
// 以下接口调用方均须持有 board_display_lock()（LVGL 锁）；内部幂等记录状态，不暂停 LVGL worker。
esp_err_t board_display_dummy_draw_set(bool enable);      // esp_lv_adapter_set_dummy_draw（切断/恢复 SPI 帧流）
esp_err_t board_display_panel_sleep_set(bool sleep);      // esp_lcd_panel_disp_sleep（官方 Deep Standby 进出）
esp_err_t board_display_panel_display_set(bool on);       // esp_lcd_panel_disp_on_off（0x29/0x28 显示开关）
// LVGL worker 事件化暂停（P1a）：pause_from_worker 仅允许在 LVGL worker 任务上下文调用；
// resume_worker 任意任务上下文可调用（重启 LVGL tick 并唤醒 worker）。不支持的板型返回 false/no-op。
bool board_display_lvgl_pause_supported(void);
bool board_display_lvgl_pause_from_worker(void);
bool board_display_lvgl_resume_worker(void);

// 屏幕方向翻转（false=基准正向 0°，true=倒置 180°）：仅 2.16 支持（CO5300 MADCTL 硬件翻转 +
// 触摸镜像同步），2.06 返回不支持/恒 false。board_display_rotation_set 调用方须持有
// board_display_lock()（LVGL 锁），内部同步切换面板方向与触摸坐标映射，不额外取锁。
bool board_display_rotation_supported(void);
esp_err_t board_display_rotation_set(bool inverted);
bool board_display_rotation_get(void);
// 仅板内 board_display_rotation_set 调用：同步更新触摸输出镜像位（调用方持 LVGL 锁）。
void board_touch_set_inverted(bool inverted);

#ifdef __cplusplus
}
#endif
