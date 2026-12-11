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

#ifdef __cplusplus
}
#endif
