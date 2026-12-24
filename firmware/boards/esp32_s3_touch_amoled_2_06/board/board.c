#include "board.h"

#include "bsp/esp32_s3_touch_amoled_2_06.h"

_Static_assert(BOARD_LCD_H_RES == BSP_LCD_H_RES, "unexpected display width");
_Static_assert(BOARD_LCD_V_RES == BSP_LCD_V_RES, "unexpected display height");
_Static_assert(BOARD_LCD_BITS_PER_PIXEL == BSP_LCD_BITS_PER_PIXEL, "unexpected pixel format");
_Static_assert(BOARD_SD_CLK == BSP_SD_CLK, "unexpected SD CLK pin");
_Static_assert(BOARD_SD_CMD == BSP_SD_CMD, "unexpected SD CMD pin");
_Static_assert(BOARD_SD_D0 == BSP_SD_D0, "unexpected SD D0 pin");
_Static_assert(BOARD_TOUCH_RST_GPIO == BSP_LCD_TOUCH_RST, "unexpected touch reset pin");

i2c_master_bus_handle_t board_i2c_get_handle(void)
{
    return bsp_i2c_get_handle();
}

const char *board_i2c_device_name(uint8_t addr)
{
    switch (addr) {
    case 0x18:
        return "ES8311?";
    case 0x30:
        return "ES8311";
    case 0x34:
        return "AXP2101";
    case 0x38:
        return "FT5x06 touch";
    case 0x40:
        return "ES7210";
    case 0x51:
        return "PCF85063 RTC";
    case 0x6A:
    case 0x6B:
        return "QMI8658C IMU?";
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

// 2.06 本阶段不做空闲关麦，保持原 I2S 状态不变
esp_err_t board_audio_quiesce_idle_tx(void)
{
    return ESP_OK;
}

void *board_audio_tx_channel_handle(void)
{
    return NULL;
}

int64_t board_audio_tx_last_enable_us(void)
{
    return 0;
}

bool board_display_lock(uint32_t timeout_ms)
{
    return bsp_display_lock(timeout_ms);
}

void board_display_unlock(void)
{
    bsp_display_unlock();
}

esp_err_t board_display_brightness_init(void)
{
    return bsp_display_brightness_init();
}

void board_display_brightness_set(uint8_t brightness)
{
    bsp_display_brightness_set(brightness);
}
