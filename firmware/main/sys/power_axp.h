// Beecord AXP2101 实机电源适配（power_axp.h，M5.4 二阶段）。
// 复用板级共享 I2C handle（board_i2c_get_handle）——不重建总线，
// 避免影响触控/codec。1Hz 轮询：读电量 → power 纯逻辑平滑/阈值 → UI 消息队列；
// 2.16 另以 100ms 周期跟踪 AXP 按键中断状态（按下沿/1.5s 长按/松手沿/短按位），
// 松手短按投递 PWR 单击、按住满 2.5s 投递关机警告事件、警告后松手投递取消提示，
// 独立于电池采样成败。
// 常规每 30 秒采集完整电源/温度/IRQ 现场并保存，低压区（<3.6V）缩短到 5 秒，电压跨档/急跌
// 与 ADC 调试位异常立即取证落盘（5 秒防抖）；检测到 ch_dbg_en / ADC 使能异常自动修复并留证；
// 采样含 3.45V 电压兜底低电保护；诊断保留 4 个轮换窗口和 1 个事故快照。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

#include "sys/diag_power.h"
#include "sys/power.h"

// 初始化 I2C 设备 + 创建 1Hz 轮询任务（power 实例模块内静态持有）。
// 须在板级 I2C 就绪（board_i2c_get_handle 非空）与 UI 消息队列创建后调用。
esp_err_t power_axp_start(void);

// 异步请求电源窗口落盘：在电源轮询任务（内部 RAM 栈）上下文执行 NVS 写入并立即唤醒处理，
// 可从 LVGL 等 PSRAM 栈任务安全调用（禁止在 LVGL PSRAM 栈任务里直接调 diag_esp_flush_power）。
void power_axp_request_power_flush(void);

// REPL 观测：最近有效电压 mV / 最近有效百分比 / 平滑百分比 / 充电态 / 读写健康
void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs);

// 诊断：显式配置 PWR 短／长按中断并清状态，仅用于验证写寄存器及保持能力。
esp_err_t power_axp_key_debug_enable(void);

// 只读诊断：暂停后台 PWR IRQ 清除，以 50ms 间隔采样 0x49 并逐点输出到控制台（采样期不响应按键）。
int power_axp_key_trace(uint32_t duration_ms);

esp_err_t power_axp_irq_debug_read(uint8_t enable[3], uint8_t status[3]);

// 依次读 STATUS1/2、VBAT H/L、百分比、电池检测、充电控制、芯片 ID 和 ADC 控制，不写寄存器。
esp_err_t power_axp_raw_debug_read(uint8_t out[9]);

// 依次读 PWROFF(0x21)、PWRON(0x20) 来源寄存器，不写寄存器。
esp_err_t power_axp_power_source_debug_read(uint8_t *on, uint8_t *off);

// 电源现场采样：STATUS + ADC 原始值/逐通道有效位 + DCDC/保护配置 + IRQ 使能/状态。
esp_err_t power_axp_diag_sample(diag_power_sample_t *out);

// 启动时保存的保护/DCDC/温度/IRQ 配置；寄存器缺失填 0xFF，错误按位记录。
esp_err_t power_axp_get_boot_config(diag_pmic_config_t *out);
esp_err_t power_axp_config_diag_read(diag_pmic_config_t *out);

#ifdef __cplusplus
}
#endif
