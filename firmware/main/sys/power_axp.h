// Beecord AXP2101 实机电源适配（power_axp.h，M5.4 二阶段）。
// 复用板级共享 I2C handle（board_i2c_get_handle）——不重建总线，
// 避免影响触控/codec。1Hz 轮询：读电量 → power 纯逻辑平滑/阈值 → UI 消息队列；
// 2.16 另以 100ms 周期跟踪 AXP 按键中断状态（按下沿/1.5s 长按/松手沿/短按位），
// 松手短按投递 PWR 单击、按住满 2.5s 投递关机警告事件、警告后松手投递取消提示，
// 独立于电池采样成败。
// 常规每 30 秒采集完整电源/温度/IRQ 现场并保存，低压区（<3.6V）缩短到 5 秒，电压跨档/急跌
// 与 ADC 调试位异常取证落盘（防抖）；ADC 自修复须连续/紧挨重读确认且任一步失败即停；
// DCDC 配置（0x80..0x85）启动与周期守护，确认漂移后按出厂基线恢复并留证（防总线错写拉低 3.3V 轨）；
// 采样含 3.45V 电压兜底低电保护；诊断保留 4 个轮换窗口和 1 个事故快照。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "sys/diag_power.h"
#include "sys/power.h"

// 初始化 I2C 设备 + 创建 1Hz 轮询任务（power 实例模块内静态持有）。
// 须在板级 I2C 就绪（board_i2c_get_handle 非空）与 UI 消息队列创建后调用。
esp_err_t power_axp_start(void);

// 异步请求电源窗口落盘：在电源轮询任务（内部 RAM 栈）上下文执行 NVS 写入并立即唤醒处理，
// 可从 LVGL 等 PSRAM 栈任务安全调用（禁止在 LVGL PSRAM 栈任务里直接调 diag_esp_flush_power）。
void power_axp_request_power_flush(void);

// 异步写入／清除“预期人为关机”一次性 NVS 标记（在电源任务内部 SRAM 栈上下文执行）。
void power_axp_request_expected_poweroff(bool expected);

// REPL 观测：最近有效电压 mV / 最近有效百分比 / 平滑百分比 / 充电态 / 读写健康
void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs);

// 诊断：显式配置 PWR 短／长按中断并清状态，仅用于验证写寄存器及保持能力。
esp_err_t power_axp_key_debug_enable(void);

// 只读诊断：暂停后台 PWR IRQ 清除，以 50ms 间隔采样 0x49 并逐点输出到控制台（采样期不响应按键）。
int power_axp_key_trace(uint32_t duration_ms);

// 只读诊断：启动后台独立低优先级任务按 period_ms 周期读取 VBAT/VBUS/VSYS ADC 与 STATUS1/2
// 直吐控制台（PMON 行），不写寄存器、不落 flash，不阻塞 REPL；可用 power_axp_mon_stop 提前结束。
int power_axp_mon_start(uint32_t period_ms, uint32_t duration_ms);
int power_axp_mon_stop(void);

// 检查 DCDC 配置（0x80..0x85）是否符合干净基线（3.3V/0.9V/1.2V/1.8V 等）；
// do_fix=true 时在二次确认无总线错误且值稳定后按基线恢复、读回校验并落一条电源现场留证。
// 须在内部 SRAM 栈任务（console 或 power 任务）调用，返回 0=正常/已恢复，1=异常未恢复。
int power_axp_dcdc_rails_cmd(bool do_fix);

// 只读诊断：读取任意 PMIC 寄存器（不写寄存器）。
esp_err_t power_axp_debug_read_regs(uint8_t reg, uint8_t *buf, uint32_t len);
void power_axp_dump_i2c_events(void);

// TF 卡电源曲线记录（纯电池拔 USB 压测用）：1Hz 写 /sdcard/PL_<name>.CSV 并每秒 fflush 到 SD，
// 不依赖 NVS 也不禁用 flash cache；后台独立低优先级任务（内部 SRAM 栈）执行，可用 pwr slog stop 提前停止。
int power_axp_pslog_start(const char *name, uint32_t duration_s);

// suppress_med=false 时不读取也不修改用药提醒的 RAM 抑制标志（UI 待机体检或无需抑制提醒的记录使用）。
int power_axp_pslog_start_ex(const char *name, uint32_t duration_s, bool suppress_med);
int power_axp_pslog_stop(void);
#ifdef BEECORD_HAS_PWR_WIDGET
// 无 printf、纯置原子停止请求的 pslog 停止（供 UI 体检后台状态机调用；不影响串口 pwr slog stop 原文本）。
void power_axp_pslog_request_stop_quiet(void);
#endif
void power_axp_pslog_status(void);

typedef enum {
    POWER_AXP_PSLOG_STOP_NONE = 0,
    POWER_AXP_PSLOG_STOP_DURATION = 1,
    POWER_AXP_PSLOG_STOP_REQUESTED = 2,
    POWER_AXP_PSLOG_STOP_IO_ERROR = 3,
} power_axp_pslog_stop_reason_t;

// 以下 pslog 状态 getter 均不打印、不取 I2C，可在任意任务上下文调用。
// running 在文件 fclose 与状态恢复完成后才清 false；generation 每次成功启动加 1。
bool power_axp_pslog_running(void);
uint32_t power_axp_pslog_lines_written(void);
uint32_t power_axp_pslog_generation(void);
power_axp_pslog_stop_reason_t power_axp_pslog_stop_reason(void);
void power_axp_pslog_get_name(char *out, uint32_t cap);

// 1Hz 基础采样与 30s（或手动补采）完整电源现场只读缓存快照。
// 所有数据由 power_poll_task 单线程写入；本接口只做短临界区结构拷贝，不触发 I2C 或 SD/NVS 操作。
typedef struct {
    bool sample_ok;             // 最近一次 1Hz sample_once 是否成功
    uint32_t sample_uptime_ms;  // 最近一次 1Hz sample_once 完成时刻（ms，0=尚未完成）
    uint32_t sample_age_ms;     // 读取时刻距 sample_uptime_ms 的毫秒数（从未完成为 UINT32_MAX）
    uint16_t vbat_mv;           // 最近有效 VBAT（mV）
    uint16_t last_raw_vbat_mv;  // 最近一次原始读取 VBAT（未过调试位过滤）
    uint8_t last_reg34;         // 最近一次原始 VBAT 高字节寄存器
    uint8_t raw_pct;            // 最近有效原始百分比
    uint8_t ui_pct;             // 表显平滑百分比（未知 0xFF）
    uint8_t smoothed_pct;       // power_display_pct 值
    bool pct_known;             // 表显电量是否已知
    bool charging;              // STATUS2 充电态
    bool vbus_present;          // STATUS1 bit5（VBUS 在位）；读失败保持上次值
    bool vbus_valid;            // 本次启动至少成功读到过一次 STATUS1
    bool battery_present;       // STATUS1 bit3
    uint32_t read_ok;
    uint32_t read_errs;
    uint32_t consec_sample_errs;
    bool low_pct_confirmed;     // power_is_low（<10% 连续确认低电）
    bool vlow_confirmed;        // 3.45V 电压兜底确认
    bool low_track;             // 低压跟踪模式
    uint8_t low_count;          // 当前连续低样本计数
    uint32_t rail_drift_events;
    uint32_t rail_fix_ok;
    uint32_t rail_fix_fail;
    uint32_t adc_repair_count;        // 本启动 ADC 配置实际修复成功次数
    uint32_t adc_repair_fails_total;  // 本启动 ADC 修复失败累计次数（不因后续成功清零）
    uint32_t i2c_first_err;
    uint32_t i2c_recover_ok;
    uint32_t i2c_resync_fail;

    bool diag_valid;            // 是否已有缓存的完整电源诊断样本
    uint32_t diag_uptime_ms;    // 缓存诊断样本采集时刻（ms）
    uint32_t diag_age_ms;       // 读取时刻距 diag_uptime_ms 的毫秒数
    uint32_t diag_seq;          // 缓存诊断样本更新序号（每次更新 +1）
    int32_t diag_last_err;      // 最近一次完整诊断采样返回的 esp_err_t
    diag_power_sample_t diag;   // 缓存的完整电源现场（含 ADC/DCDC/status/保护/IRQ）
} power_axp_status_snapshot_t;

void power_axp_get_status_snapshot(power_axp_status_snapshot_t *out);

// 异步请求补采一次完整电源诊断样本（在 power_poll_task 上下文执行）：
// 距上次缓存诊断样本 <10s 时直接忽略（冷却期不重复读 I2C）；>=10s 时唤醒电源任务立即补采。
// 若当拍周期采样已更新缓存也视为已满足并消费请求。只置原子标志并唤醒电源任务，不阻塞调用方。
void power_axp_request_diag_sample_refresh(void);

// I2C 自愈统计：out[0]=首次失败计数, out[1]=探活后重试成功计数, out[2]=探活/芯片ID校验失败计数。
void power_axp_get_i2c_diag(uint32_t out[3]);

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
