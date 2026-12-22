// 按键 GPIO 实机绑定（keyd_gpio.h，M5.2）。
// BOOT=GPIO0（低=按下）；PWR=GPIO10（高=按下，实机已验证；备选扩展器路径
// 经 i2cscan 全扫无未知地址排除，见 HARDWARE.md）。
// 按键事件投递 UI 消息队列：状态机未收敛时 10ms 轮询，全部空闲收敛后挂起在任务通知上
// （GPIO 双边沿中断立即唤醒 + 200ms 兜底超时），避免 10ms 周期唤醒阻断 tickless 轻睡。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

// 初始化已启用按键的轮询任务（调用前须由 ui_init 创建消息队列）；无映射时降级返回
esp_err_t keyd_gpio_init(void);

// REPL 只读观测：打印已映射或诊断候选按键的原始电平，不因此启用按键动作
void keyd_gpio_dump_levels(void);

#ifdef __cplusplus
}
#endif
