#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_16.h"
#include "driver/i2s_common.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"

_Static_assert(BOARD_LCD_H_RES == BSP_LCD_H_RES, "unexpected display width");
_Static_assert(BOARD_LCD_V_RES == BSP_LCD_V_RES, "unexpected display height");
_Static_assert(BOARD_LCD_BITS_PER_PIXEL == BSP_LCD_BITS_PER_PIXEL, "unexpected pixel format");
_Static_assert(BOARD_SD_CLK == BSP_SD_CLK, "unexpected SD CLK pin");
_Static_assert(BOARD_SD_CMD == BSP_SD_CMD, "unexpected SD CMD pin");
_Static_assert(BOARD_SD_D0 == BSP_SD_D0, "unexpected SD D0 pin");
_Static_assert(BOARD_TOUCH_RST_GPIO == BSP_LCD_TOUCH_RST, "unexpected touch reset pin");
_Static_assert(BOARD_TOUCH_INT_GPIO == BSP_LCD_TOUCH_INT, "unexpected touch interrupt pin");

i2c_master_bus_handle_t board_i2c_get_handle(void)
{
    return bsp_i2c_get_handle();
}

const char *board_i2c_device_name(uint8_t addr)
{
    switch (addr) {
    case 0x18:
    case 0x30:
        return "ES8311";
    case 0x34:
        return "AXP2101";
    case 0x40:
        return "ES7210";
    case 0x51:
        return "PCF85063 RTC";
    case 0x5A:
        return "CST9220 touch";
    case 0x6A:
    case 0x6B:
        return "QMI8658 IMU";
    default:
        return NULL;
    }
}

esp_codec_dev_handle_t board_audio_codec_microphone_init(void)
{
    return bsp_audio_codec_microphone_init();
}

esp_codec_dev_handle_t board_audio_codec_speaker_init(void)
{
    return bsp_audio_codec_speaker_init();
}

// BSP 在 bsp_audio_init 内直接持有文件静态 i2s_tx_chan 并开机 enable（i2s_channel_enable 持 APB_FREQ_MAX 锁），
// 不对外导出句柄；用链接器 --wrap 捕获每次 enable 的 TX 句柄，避免本地覆盖 BSP 组件污染依赖锁。
static i2s_chan_handle_t s_tx_chan_handle;
static volatile int64_t s_tx_enable_us;

esp_err_t __real_i2s_channel_enable(i2s_chan_handle_t handle);

esp_err_t __wrap_i2s_channel_enable(i2s_chan_handle_t handle)
{
    bool is_tx = false;
    if (handle != NULL) {
        i2s_chan_info_t info = {0};
        if (i2s_channel_get_info(handle, &info) == ESP_OK && info.dir == I2S_DIR_TX) {
            s_tx_chan_handle = handle;
            is_tx = true;
        }
    }
    const int64_t t_us = is_tx ? esp_timer_get_time() : 0;
    const esp_err_t ret = __real_i2s_channel_enable(handle);
    if (is_tx && ret == ESP_OK) {
        s_tx_enable_us = t_us;
    }
    return ret;
}

void *board_audio_tx_channel_handle(void)
{
    return (void *)s_tx_chan_handle;
}

int64_t board_audio_tx_last_enable_us(void)
{
    return s_tx_enable_us;
}

esp_err_t board_audio_quiesce_idle_tx(void)
{
    if (s_tx_chan_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_chan_info_t info = {0};
    if (i2s_channel_get_info(s_tx_chan_handle, &info) != ESP_OK) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!info.is_enabled) {
        return ESP_OK;
    }
    const esp_err_t err = i2s_channel_disable(s_tx_chan_handle);
    return (err == ESP_OK || err == ESP_ERR_INVALID_STATE) ? ESP_OK : err;
}

bool board_display_lock(uint32_t timeout_ms)
{
    const int32_t adapter_timeout = timeout_ms == 0u ? -1 : (int32_t)timeout_ms;
    return esp_lv_adapter_lock(adapter_timeout) == ESP_OK;
}

void board_display_unlock(void)
{
    esp_lv_adapter_unlock();
}

esp_err_t board_display_brightness_init(void)
{
    return bsp_display_brightness_init();
}

void board_display_brightness_set(uint8_t brightness)
{
    bsp_display_brightness_set(brightness);
}
