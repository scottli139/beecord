// Beecord AXP2101 实机电源适配（power_axp.h，M5.4 二阶段）。
// 复用板级共享 I2C handle（board_i2c_get_handle）——不重建总线，
// 避免影响触控/codec。1Hz 轮询：读电量 → power 纯逻辑平滑/阈值 → UI 消息队列；
// 2.16 另轮询 AXP PKEY_SHORT_IRQ 并转为 PWR 单击，独立于电池采样成败。
// 读取失败降级（跳过本次 + 限频日志），绝不 abort。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

#include "sys/power.h"

// 初始化 I2C 设备 + 创建 1Hz 轮询任务（power 实例模块内静态持有）。
// 须在板级 I2C 就绪（board_i2c_get_handle 非空）与 UI 消息队列创建后调用。
esp_err_t power_axp_start(void);

// REPL 观测：原始电压 mV / 原始百分比 / 平滑百分比 / 充电态 / 读写健康
void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs);

// 诊断：显式配置 PWR 短／长按中断并清状态，仅用于验证写寄存器及保持能力。
esp_err_t power_axp_key_debug_enable(void);

esp_err_t power_axp_irq_debug_read(uint8_t enable[3], uint8_t status[3]);

// 依次读 STATUS1/2、VBAT H/L、百分比、电池检测、充电控制、芯片 ID 和 ADC 控制，不写寄存器。
esp_err_t power_axp_raw_debug_read(uint8_t out[9]);

// 依次读 PWROFF(0x21)、PWRON(0x20) 来源寄存器，不写寄存器。
esp_err_t power_axp_power_source_debug_read(uint8_t *on, uint8_t *off);

#ifdef __cplusplus
}
#endif
