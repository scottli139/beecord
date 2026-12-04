#include "touch_io.h"

#include <stdlib.h>

#include "esp_check.h"
#include "esp_lcd_panel_io_interface.h"
#include "esp_lcd_touch_ft5x06.h"
#include "freertos/FreeRTOS.h"

#define TOUCH_IO_TIMEOUT_MS 100

typedef struct {
    esp_lcd_panel_io_t base;
    i2c_master_dev_handle_t dev;
} touch_io_t;

static esp_err_t touch_io_rx(esp_lcd_panel_io_t *io, int lcd_cmd, void *param, size_t param_size)
{
    touch_io_t *touch_io = (touch_io_t *)io;
    ESP_RETURN_ON_FALSE(lcd_cmd >= 0 && lcd_cmd <= 0xFF && param != NULL && param_size > 0,
                        ESP_ERR_INVALID_ARG, "touch_io", "invalid read");
    const uint8_t reg = (uint8_t)lcd_cmd;
    return i2c_master_transmit_receive(touch_io->dev, &reg, 1, param, param_size,
                                       pdMS_TO_TICKS(TOUCH_IO_TIMEOUT_MS));
}

static esp_err_t touch_io_tx(esp_lcd_panel_io_t *io, int lcd_cmd, const void *param,
                             size_t param_size)
{
    touch_io_t *touch_io = (touch_io_t *)io;
    ESP_RETURN_ON_FALSE(lcd_cmd >= 0 && lcd_cmd <= 0xFF && param_size <= 1 &&
                            (param_size == 0 || param != NULL),
                        ESP_ERR_INVALID_ARG, "touch_io", "invalid write");
    uint8_t tx[2] = {(uint8_t)lcd_cmd, 0};
    if (param_size == 1) {
        tx[1] = *(const uint8_t *)param;
    }
    return i2c_master_transmit(touch_io->dev, tx, 1 + param_size,
                               pdMS_TO_TICKS(TOUCH_IO_TIMEOUT_MS));
}

static esp_err_t touch_io_unsupported_color(esp_lcd_panel_io_t *io, int lcd_cmd,
                                            const void *color, size_t color_size)
{
    (void)io;
    (void)lcd_cmd;
    (void)color;
    (void)color_size;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t touch_io_del(esp_lcd_panel_io_t *io)
{
    touch_io_t *touch_io = (touch_io_t *)io;
    ESP_RETURN_ON_FALSE(touch_io != NULL, ESP_ERR_INVALID_ARG, "touch_io", "null io");
    const esp_err_t ret = i2c_master_bus_rm_device(touch_io->dev);
    free(touch_io);
    return ret;
}

static esp_err_t touch_io_no_callbacks(esp_lcd_panel_io_t *io,
                                       const esp_lcd_panel_io_callbacks_t *cbs, void *user_ctx)
{
    (void)io;
    (void)cbs;
    (void)user_ctx;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t ui_touch_io_new(i2c_master_bus_handle_t bus, uint32_t scl_speed_hz,
                          esp_lcd_panel_io_handle_t *out_io)
{
    ESP_RETURN_ON_FALSE(bus != NULL && out_io != NULL, ESP_ERR_INVALID_ARG, "touch_io",
                        "invalid argument");
    touch_io_t *touch_io = calloc(1, sizeof(*touch_io));
    ESP_RETURN_ON_FALSE(touch_io != NULL, ESP_ERR_NO_MEM, "touch_io", "no memory");

    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ESP_LCD_TOUCH_IO_I2C_FT5x06_ADDRESS,
        .scl_speed_hz = scl_speed_hz,
    };
    const esp_err_t ret = i2c_master_bus_add_device(bus, &cfg, &touch_io->dev);
    if (ret != ESP_OK) {
        free(touch_io);
        return ret;
    }

    touch_io->base.rx_param = touch_io_rx;
    touch_io->base.tx_param = touch_io_tx;
    touch_io->base.tx_color = touch_io_unsupported_color;
    touch_io->base.del = touch_io_del;
    touch_io->base.register_event_callbacks = touch_io_no_callbacks;
    *out_io = &touch_io->base;
    return ESP_OK;
}
