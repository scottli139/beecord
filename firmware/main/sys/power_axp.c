// Beecord AXP2101 实机电源适配实现（power_axp.c，M5.4 二阶段）。
//
// 寄存器依据（X-power AXP2101 数据手册 §6.11 + 官方 XPowersLib 示例）：
//   0x00 STATUS1  bit3  = 电池在位（不在位则本次样本无效；bit0 是限流状态）
//   0x01 STATUS2  bit[6:5] = 充放电态（01 充电 / 10 放电 / 00 待机）
//   0x34/0x35     VBAT ADC（高 6 位 / 低 8 位，LSB 1mV，读 H6L8；高位含调试选择）
//   0xA4          电量百分比 0~100（Fuel Gauge）
//   0x41          2.16 PWR 短／长按中断使能；0x49 bit2/3 长／短按状态（写 1 清除）
//   0x34..0x3D    VBAT/TS/VBUS/VSYS/芯片温度 ADC，30 秒诊断采样
//   0x20..0x27    启动电源来源与保护配置；0x50..0x57 为电池温度阈值
//   2.16 的 PWR 经 AXP 中断转为 UI 单击，GPIO16 不作为按键输入
//   设备地址 0x34（与 PMIC/RTC/codec 共享总线，仅加设备不加总线）
#include "power_axp.h"

#include <inttypes.h>
#include <string.h>

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "keyd.h"
#include "sys/diag_esp.h"

#include "ui/ui_task.h"

static const char *TAG = "power";

#define AXP_ADDR 0x34u
#define REG_STATUS1 0x00u
#define REG_STATUS2 0x01u
#define REG_VBAT_H 0x34u
#define REG_PERCENT 0xA4u

#define POLL_PERIOD_MS 1000u
#define POLL_TASK_PRIO 1 // 电源轮询：低于 UI(3)/按键(2)，1Hz 足够
#define POLL_TASK_STACK 4096u // 与 RTC 同为 I2C + ESP 日志调用链，预留栈保护余量
#define FAIL_LOG_EVERY 32u // 读取失败限频日志

static i2c_master_dev_handle_t s_dev;
static power_t s_power;
static float s_vbat_mv;
static uint8_t s_raw_pct;
static bool s_charging;
static uint32_t s_read_ok;
static uint32_t s_read_errs;
static uint32_t s_irq_errs;
static uint32_t s_key_config_errs;
static bool s_key_irq_ready;
static bool s_battery_present;
static esp_err_t s_last_sample_err = ESP_ERR_INVALID_STATE;
static diag_pmic_config_t s_boot_config;
static bool s_boot_config_valid;

// 寄存器读：先写 reg 地址再读（新驱动单 API 完成 restart）
static esp_err_t read_regs(uint8_t reg, uint8_t *buf, uint32_t len)
{
    ESP_RETURN_ON_FALSE(s_dev != NULL, ESP_ERR_INVALID_STATE, TAG, "axp device not ready");
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, pdMS_TO_TICKS(100));
}

static esp_err_t write_reg(uint8_t reg, uint8_t value)
{
    ESP_RETURN_ON_FALSE(s_dev != NULL, ESP_ERR_INVALID_STATE, TAG, "axp device not ready");
    const uint8_t frame[] = { reg, value };
    return i2c_master_transmit(s_dev, frame, sizeof(frame), pdMS_TO_TICKS(100));
}

esp_err_t power_axp_irq_debug_read(uint8_t enable[3], uint8_t status[3])
{
    ESP_RETURN_ON_FALSE(enable != NULL && status != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "null irq debug output");
    ESP_RETURN_ON_ERROR(read_regs(0x40, enable, 3), TAG, "read INTEN");
    return read_regs(0x48, status, 3);
}

esp_err_t power_axp_raw_debug_read(uint8_t out[9])
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null raw debug output");
    memset(out, 0, 9);
    static const uint8_t regs[9] = { REG_STATUS1, REG_STATUS2, REG_VBAT_H,
                                     REG_VBAT_H + 1u, REG_PERCENT, 0x68u, 0x18u, 0x03u, 0x30u };
    esp_err_t first_err = ESP_OK;
    for (uint8_t i = 0; i < 9u; i++) {
        const esp_err_t ret = read_regs(regs[i], &out[i], 1);
        if (ret != ESP_OK && first_err == ESP_OK) {
            first_err = ret;
        }
    }
    return first_err;
}

esp_err_t power_axp_power_source_debug_read(uint8_t *on, uint8_t *off)
{
    ESP_RETURN_ON_FALSE(on != NULL && off != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "null power source output");
    *on = 0xFF;
    *off = 0xFF;
    const esp_err_t off_ret = read_regs(0x21, off, 1);
    const esp_err_t on_ret = read_regs(0x20, on, 1);
    return off_ret != ESP_OK ? off_ret : on_ret;
}

static void read_diag_group(uint8_t reg, void *out, uint32_t len, uint8_t bit,
                            int32_t *first_err, uint32_t *error_mask)
{
    const esp_err_t ret = read_regs(reg, out, len);
    if (ret != ESP_OK) {
        *error_mask |= 1u << bit;
        if (*first_err == ESP_OK) {
            *first_err = ret;
        }
    }
}

esp_err_t power_axp_config_diag_read(diag_pmic_config_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null pmic config output");
    memset(out, 0xFF, sizeof(*out));
    out->first_err = ESP_OK;
    out->error_mask = 0;
    read_diag_group(0x20, out->power, sizeof(out->power), 0, &out->first_err, &out->error_mask);
    read_diag_group(0x80, out->dcdc, sizeof(out->dcdc), 1, &out->first_err, &out->error_mask);
    read_diag_group(0x50, out->thermal, sizeof(out->thermal), 2, &out->first_err, &out->error_mask);
    read_diag_group(0x40, out->irq_enable, sizeof(out->irq_enable), 3,
                    &out->first_err, &out->error_mask);
    read_diag_group(0x48, out->irq_status, sizeof(out->irq_status), 4,
                    &out->first_err, &out->error_mask);
    read_diag_group(0x30, &out->adc_ctrl, 1, 5, &out->first_err, &out->error_mask);
    return out->first_err;
}

esp_err_t power_axp_get_boot_config(diag_pmic_config_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null boot config output");
    if (!s_boot_config_valid) {
        memset(out, 0xFF, sizeof(*out));
        out->first_err = ESP_ERR_INVALID_STATE;
        out->error_mask = UINT32_MAX;
        return ESP_ERR_INVALID_STATE;
    }
    *out = s_boot_config;
    return ESP_OK;
}

static esp_err_t config_diag_adc(void)
{
    uint8_t reg = 0;
    ESP_RETURN_ON_ERROR(read_regs(0x30, &reg, 1), TAG, "read ADC control");
    if ((reg & 0x1Du) != 0x1Du) {
        ESP_RETURN_ON_ERROR(write_reg(0x30, reg | 0x1Du), TAG, "enable power ADC");
    }
    ESP_RETURN_ON_ERROR(read_regs(0x30, &reg, 1), TAG, "read back ADC control");
    ESP_RETURN_ON_FALSE((reg & 0x1Du) == 0x1Du, ESP_ERR_INVALID_STATE, TAG,
                        "ADC control readback mismatch");
    return ESP_OK;
}

esp_err_t power_axp_diag_sample(diag_power_sample_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null power diag output");
    memset(out, 0, sizeof(*out));
    out->rtc_local_epoch_s = -1;
    out->adc_ctrl = 0xFF;
    memset(out->irq_enable, 0xFF, sizeof(out->irq_enable));
    memset(out->irq_status, 0xFF, sizeof(out->irq_status));
    memset(out->adc_raw, 0xFF, sizeof(out->adc_raw));
    memset(out->status, 0xFF, sizeof(out->status));
    memset(out->protection, 0xFF, sizeof(out->protection));
    memset(out->dcdc, 0xFF, sizeof(out->dcdc));

    float vbat_mv = 0.0f;
    uint8_t smoothed_pct = 0xFF;
    bool charging = false;
    power_axp_get_debug(&vbat_mv, &out->battery_pct, &smoothed_pct, &charging,
                        &out->read_ok, &out->read_errs);
    out->vbat_mv = vbat_mv > 0.0f ? (uint16_t)(vbat_mv + 0.5f) : 0;
    if (s_last_sample_err == ESP_OK) {
        out->flags |= DIAG_POWER_FLAG_BASE_VALID;
    }
    if (s_battery_present) {
        out->flags |= DIAG_POWER_FLAG_BATTERY_PRESENT;
    }
    if (charging) {
        out->flags |= DIAG_POWER_FLAG_CHARGING;
    }

    int32_t first_err = ESP_OK;
    uint32_t error_mask = 0;
    read_diag_group(0x30, &out->adc_ctrl, 1, 0, &first_err, &error_mask);
    read_diag_group(0x34, out->adc_raw, sizeof(out->adc_raw), 1, &first_err, &error_mask);
    read_diag_group(0x40, out->irq_enable, sizeof(out->irq_enable), 2, &first_err, &error_mask);
    read_diag_group(0x48, out->irq_status, sizeof(out->irq_status), 3, &first_err, &error_mask);
    read_diag_group(0x00, out->status, sizeof(out->status), 4, &first_err, &error_mask);
    read_diag_group(0x22, out->protection, sizeof(out->protection), 5, &first_err, &error_mask);
    read_diag_group(0x80, out->dcdc, sizeof(out->dcdc), 6, &first_err, &error_mask);
    out->adc_error_mask = error_mask;
    if ((error_mask & (1u << 1)) == 0u) {
        out->vbat_mv = (uint16_t)(((uint16_t)(out->adc_raw[0] & 0x3Fu) << 8) |
                                  out->adc_raw[1]);
        out->ts_raw = (uint16_t)(((uint16_t)(out->adc_raw[2] & 0x3Fu) << 8) |
                                 out->adc_raw[3]);
        out->vbus_mv = (uint16_t)(((uint16_t)(out->adc_raw[4] & 0x3Fu) << 8) |
                                  out->adc_raw[5]);
        out->vsys_mv = (uint16_t)(((uint16_t)(out->adc_raw[6] & 0x3Fu) << 8) |
                                  out->adc_raw[7]);
        out->die_raw = (uint16_t)(((uint16_t)(out->adc_raw[8] & 0x3Fu) << 8) |
                                  out->adc_raw[9]);
        out->flags |= DIAG_POWER_FLAG_ADC_VALID;
    }
    if ((error_mask & (1u << 4)) == 0u && (out->status[0] & 0xC0u) == 0u &&
        (out->status[1] & 0x90u) == 0x10u) {
        out->flags |= DIAG_POWER_FLAG_STATUS_VALID;
        out->flags &= ~(DIAG_POWER_FLAG_BATTERY_PRESENT | DIAG_POWER_FLAG_CHARGING);
        if ((out->status[0] & 0x08u) != 0u) {
            out->flags |= DIAG_POWER_FLAG_BATTERY_PRESENT;
        }
        if ((out->status[0] & 0x20u) != 0u) {
            out->flags |= DIAG_POWER_FLAG_VBUS_GOOD;
        }
        if (((out->status[1] >> 5) & 0x03u) == 0x01u) {
            out->flags |= DIAG_POWER_FLAG_CHARGING;
        }
    }
    out->adc_debug = (uint8_t)((out->adc_raw[0] >> 6) | ((out->adc_raw[2] & 0x40u) >> 4));
    out->adc_valid_mask = diag_power_adc_valid_mask(out);
    out->sample_err = s_last_sample_err != ESP_OK ? s_last_sample_err : first_err;
    return first_err;
}

static esp_err_t config_pwr_key(void)
{
    uint8_t reg = 0;
    ESP_RETURN_ON_ERROR(read_regs(0x41, &reg, 1), TAG, "read INTEN2");
    ESP_RETURN_ON_ERROR(write_reg(0x41, reg | 0x0Cu), TAG, "write INTEN2");
    ESP_RETURN_ON_ERROR(read_regs(0x41, &reg, 1), TAG, "read back INTEN2");
    ESP_RETURN_ON_FALSE((reg & 0x0Cu) == 0x0Cu, ESP_ERR_INVALID_STATE, TAG,
                        "INTEN2 readback mismatch");
    ESP_RETURN_ON_ERROR(write_reg(0x49, 0x0Cu), TAG, "clear PWR INTSTS");
    return ESP_OK;
}

esp_err_t power_axp_key_debug_enable(void)
{
    return config_pwr_key();
}

static esp_err_t poll_pwr_key(void)
{
    uint8_t status = 0;
    ESP_RETURN_ON_ERROR(read_regs(0x49, &status, 1), TAG, "read PKEY IRQ");
    if ((status & 0x08u) == 0u) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(write_reg(0x49, 0x08u), TAG, "clear PKEY short IRQ");
    ESP_LOGI(TAG, "PWR short press IRQ");
    const ui_msg_t msg = {
        .src = UI_MSG_SRC_KEY,
        .code = KEYD_KEY_PWR,
        .value = KEYD_EVENT_CLICK,
    };
    (void)ui_msg_post(&msg);
    return ESP_OK;
}

// 单次采样：任意一步失败即返回错误（降级跳过本次，不 abort）
static esp_err_t sample_once(void)
{
    uint8_t st1 = 0;
    uint8_t st2 = 0;
    uint8_t vbat[2] = { 0 };
    uint8_t pct = 0;

    ESP_RETURN_ON_ERROR(read_regs(REG_STATUS1, &st1, 1), TAG, "read STATUS1");
    ESP_RETURN_ON_ERROR(read_regs(REG_STATUS2, &st2, 1), TAG, "read STATUS2");
    ESP_RETURN_ON_ERROR(read_regs(REG_VBAT_H, vbat, 2), TAG, "read VBAT");
    ESP_RETURN_ON_ERROR(read_regs(REG_PERCENT, &pct, 1), TAG, "read PERCENT");

    s_battery_present = (st1 & 0x08u) != 0u;
    if (!s_battery_present) {
        return ESP_ERR_NOT_FOUND; // STATUS1 bit3 电池不在位：按无效样本处理
    }
    s_vbat_mv = (float)(((uint16_t)(vbat[0] & 0x3Fu) << 8) | vbat[1]);
    s_raw_pct = pct > 100u ? 100u : pct;
    s_charging = ((st2 >> 5) & 0x03u) == 0x01u;
    return ESP_OK;
}

static void power_poll_task(void *arg)
{
    (void)arg;
    uint8_t key_retry_cooldown = 0;
    uint32_t poll_count = 0;
    for (;;) {
        // 相对延时，不用 vTaskDelayUntil：理由同 rtc clock_task——总线故障后
        // 补拍会无间隔连读共享 I2C，1Hz 电源巡检无需补拍
        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
        if (BOARD_PWR_KEY_IRQ_ENABLED) {
            if (!s_key_irq_ready) {
                if (key_retry_cooldown > 0u) {
                    key_retry_cooldown--;
                } else {
                    const esp_err_t ret = config_pwr_key();
                    if (ret == ESP_OK) {
                        s_key_irq_ready = true;
                        ESP_LOGI(TAG, "PWR key IRQ configured");
                    } else {
                        s_key_config_errs++;
                        key_retry_cooldown = s_key_config_errs < 3u ? 4u : 29u;
                        ESP_LOGW(TAG, "PWR key config retry failed: %s",
                                 esp_err_to_name(ret));
                    }
                }
            }
            // 即使配置暂未成功也继续读：PMIC 可能已默认使能，恢复后不能漏掉按键。
            if (poll_pwr_key() != ESP_OK) {
                s_irq_errs++;
                if (s_irq_errs % FAIL_LOG_EVERY == 1u) {
                    ESP_LOGW(TAG, "PWR IRQ read failed %" PRIu32 " times", s_irq_errs);
                }
            }
        }
        const esp_err_t sample_ret = sample_once();
        s_last_sample_err = sample_ret;
        if (sample_ret != ESP_OK) {
            s_read_errs++;
            if (s_read_errs % FAIL_LOG_EVERY == 1u) {
                ESP_LOGW(TAG, "AXP read failed %" PRIu32 " times（共 %" PRIu32
                             " 次），跳过本次采样",
                         s_read_errs, s_read_ok + s_read_errs);
            }
        } else {
            s_read_ok++;
            const uint8_t events = power_feed_sample(&s_power, (float)s_raw_pct, s_charging);
            // 通知 UI：code=显示百分比（0xFF=未知），value=充电位 | 事件位<<1
            ui_msg_t msg = {
                .src = UI_MSG_SRC_PWR,
                .code = (int32_t)power_display_pct(&s_power),
                .value = (int32_t)(s_charging ? 1u : 0u) | ((int32_t)events << 1),
            };
            ui_msg_post(&msg); // 队列满丢弃：1Hz 低采样，下一拍自然恢复
        }
        poll_count++;
        if (poll_count == 1u || poll_count % 30u == 0u) {
            diag_power_sample_t sample;
            (void)power_axp_diag_sample(&sample);
            (void)diag_esp_record_power(&sample);
        }
    }
}

esp_err_t power_axp_start(void)
{
    i2c_master_bus_handle_t bus = board_i2c_get_handle();
    ESP_RETURN_ON_FALSE(bus != NULL, ESP_ERR_INVALID_STATE, TAG,
                        "board i2c not ready（须在音频/触控初始化之后）");
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP_ADDR,
        .scl_speed_hz = 100000, // 电源低频轮询，100k 足够且对共享总线友好
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &s_dev), TAG,
                        "axp device add failed");
    s_key_irq_ready = false;
    s_battery_present = false;
    s_last_sample_err = ESP_ERR_INVALID_STATE;
    const esp_err_t config_ret = power_axp_config_diag_read(&s_boot_config);
    s_boot_config_valid = true;
    if (config_ret != ESP_OK) {
        ESP_LOGW(TAG, "PMIC boot config partial: %s mask=0x%02lX", esp_err_to_name(config_ret),
                 (unsigned long)s_boot_config.error_mask);
    }
    const esp_err_t adc_ret = config_diag_adc();
    if (adc_ret != ESP_OK) {
        s_boot_config.error_mask |= 1u << 6;
        if (s_boot_config.first_err == ESP_OK) {
            s_boot_config.first_err = adc_ret;
        }
        ESP_LOGW(TAG, "power ADC setup failed: %s", esp_err_to_name(adc_ret));
    } else {
        (void)read_regs(0x30, &s_boot_config.adc_ctrl, 1);
    }
    ESP_LOGI(TAG,
             "PMIC boot on=%02X off=%02X offEn=%02X dcdcUv=%02X voff=%02X adc=%02X irq=%02X%02X%02X",
             s_boot_config.power[0], s_boot_config.power[1], s_boot_config.power[2],
             s_boot_config.power[3], s_boot_config.power[4], s_boot_config.adc_ctrl,
             s_boot_config.irq_status[0], s_boot_config.irq_status[1],
             s_boot_config.irq_status[2]);
    if (BOARD_PWR_KEY_IRQ_ENABLED) {
        const esp_err_t ret = config_pwr_key();
        if (ret == ESP_OK) {
            s_key_irq_ready = true;
        } else {
            // 单次总线失败不能永久禁用电池与 PWR；任务内间隔重试配置。
            ESP_LOGW(TAG, "power key IRQ setup deferred: %s", esp_err_to_name(ret));
        }
    }
    power_init(&s_power, NULL);

    BaseType_t ok = xTaskCreate(power_poll_task, "power", POLL_TASK_STACK, NULL,
                                POLL_TASK_PRIO, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "power task create failed");
    ESP_LOGI(TAG, "AXP2101 power polling up (1Hz)");
    return ESP_OK;
}

void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs)
{
    if (vbat_mv != NULL) {
        *vbat_mv = s_vbat_mv;
    }
    if (raw_pct != NULL) {
        *raw_pct = s_raw_pct;
    }
    if (smoothed_pct != NULL) {
        *smoothed_pct = power_display_pct(&s_power);
    }
    if (charging != NULL) {
        *charging = s_charging;
    }
    if (read_ok != NULL) {
        *read_ok = s_read_ok;
    }
    if (read_errs != NULL) {
        *read_errs = s_read_errs;
    }
}
