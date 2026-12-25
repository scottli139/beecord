#include "touch_io.h"

#include <stdlib.h>

#include "esp_check.h"
#include "esp_lcd_panel_io_interface.h"
#include "esp_lcd_touch_cst9217.h"
#include "freertos/FreeRTOS.h"

// CST9217 驱动将 16 位寄存器地址拆为 lcd_cmd + 单字节参数，读取时 lcd_cmd=-1。
// 保持 100ms 有界 I2C 单次调用时序不变：缩短超时会让 CST 拉伸时钟触发超时并使后续事务退化，
// 上层读错容错由触摸读回调保持状态机处理，本层仅做被动计数观测。
#define TOUCH_IO_TIMEOUT_MS 100

typedef struct {
    esp_lcd_panel_io_t base;
    i2c_master_dev_handle_t dev;
} touch_io_t;

static uint32_t s_io_op_calls;
static uint32_t s_io_attempts;
static uint32_t s_io_first_fail;
static uint32_t s_io_retry_ok;
static uint32_t s_io_final_fail;

void board_touch_io_stats(uint32_t *out_calls, uint32_t *out_attempts, uint32_t *out_first_fail,
                          uint32_t *out_retry_ok, uint32_t *out_final_fail)
{
    if (out_calls != NULL) {
        *out_calls = __atomic_load_n(&s_io_op_calls, __ATOMIC_RELAXED);
    }
    if (out_attempts != NULL) {
        *out_attempts = __atomic_load_n(&s_io_attempts, __ATOMIC_RELAXED);
    }
    if (out_first_fail != NULL) {
        *out_first_fail = __atomic_load_n(&s_io_first_fail, __ATOMIC_RELAXED);
    }
    if (out_retry_ok != NULL) {
        *out_retry_ok = __atomic_load_n(&s_io_retry_ok, __ATOMIC_RELAXED);
    }
    if (out_final_fail != NULL) {
        *out_final_fail = __atomic_load_n(&s_io_final_fail, __ATOMIC_RELAXED);
    }
}

static esp_err_t touch_io_passive_call(esp_err_t ret)
{
    __atomic_add_fetch(&s_io_op_calls, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&s_io_attempts, 1u, __ATOMIC_RELAXED);
    if (ret == ESP_OK) {
        return ESP_OK;
    }
    __atomic_add_fetch(&s_io_first_fail, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&s_io_final_fail, 1u, __ATOMIC_RELAXED);
    return ret;
}

static esp_err_t touch_io_rx(esp_lcd_panel_io_t *io, int lcd_cmd, void *param, size_t param_size)
{
    touch_io_t *touch_io = (touch_io_t *)io;
    ESP_RETURN_ON_FALSE(lcd_cmd == -1 && param != NULL && param_size > 0,
                        ESP_ERR_INVALID_ARG, "touch_io", "invalid read");
    const esp_err_t ret = i2c_master_receive(touch_io->dev, param, param_size,
                                             pdMS_TO_TICKS(TOUCH_IO_TIMEOUT_MS));
    return touch_io_passive_call(ret);
}

static esp_err_t touch_io_tx(esp_lcd_panel_io_t *io, int lcd_cmd, const void *param,
                             size_t param_size)
{
    touch_io_t *touch_io = (touch_io_t *)io;
    ESP_RETURN_ON_FALSE(lcd_cmd >= 0 && lcd_cmd <= 0xFF && param_size == 1 && param != NULL,
                        ESP_ERR_INVALID_ARG, "touch_io", "invalid write");
    const uint8_t tx[2] = {(uint8_t)lcd_cmd, *(const uint8_t *)param};
    const esp_err_t ret = i2c_master_transmit(touch_io->dev, tx, sizeof(tx),
                                              pdMS_TO_TICKS(TOUCH_IO_TIMEOUT_MS));
    return touch_io_passive_call(ret);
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

esp_err_t board_touch_io_new(i2c_master_bus_handle_t bus, esp_lcd_panel_io_handle_t *out_io)
{
    ESP_RETURN_ON_FALSE(bus != NULL && out_io != NULL, ESP_ERR_INVALID_ARG, "touch_io",
                        "invalid argument");
    touch_io_t *touch_io = calloc(1, sizeof(*touch_io));
    ESP_RETURN_ON_FALSE(touch_io != NULL, ESP_ERR_NO_MEM, "touch_io", "no memory");

    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ESP_LCD_TOUCH_IO_I2C_CST9217_ADDRESS,
        .scl_speed_hz = BOARD_TOUCH_SCL_SPEED_HZ,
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
