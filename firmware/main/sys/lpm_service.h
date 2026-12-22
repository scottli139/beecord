// 熄屏功耗收敛策略的设备侧服务胶水（LOW_POWER_PLAN.md §5/§6）。
// 纯逻辑状态机在 lpm_policy.c（宿主可测）；本文件采集设备输入、管理 RAM 档位并执行硬件动作。
// 所有档位/掩码仅驻留 RAM，不写 NVS，重启回默认编译档。
#pragma once

#include <stdint.h>

#include "esp_err.h"

#include "lpm_policy.h"

// 启动默认档位：P1 验证版默认 pm mode 1（实际生效位经板级可执行能力 cap 动态裁剪）。
#ifndef LPM_BOOT_DEFAULT_MODE
#define LPM_BOOT_DEFAULT_MODE 1u
#endif

#ifdef __cplusplus
extern "C" {
#endif

void lpm_service_init(void);

// 采集输入刷新策略并同步纯标志允许位（本阶段不做 I2C/关麦/频率副作用，可在 pm 查询调用）。
lpm_policy_out_t lpm_service_refresh(void);
void lpm_service_print_status(void);
void lpm_service_print_summary(void);

esp_err_t lpm_service_set_mode(uint8_t mode);
esp_err_t lpm_service_set_mask(uint32_t raw_mask);
void lpm_service_clear_mic_fuse(void);

// 后台策略刷新（电源 1s 任务开头调用；只更新策略与 LVGL 允许位，不做麦 I2C 事务）。
void lpm_service_background_tick(void);
// 后台麦执行器（电源 1s 任务末尾、PMIC 采样完成之后调用）；返回 true 表示本轮发生了麦关/开切换，
// 调用方据此给共享总线留一段静置恢复窗口再读 PMIC。
bool lpm_service_mic_actuator_tick(void);

// 诊断：熄屏暂停态下做 N 次 kick→worker 唤醒→处理→再暂停往返计时并打印 min/mean/P95/max（恢复原屏幕状态）。
esp_err_t lpm_service_test_lvgl_kick(uint32_t rounds);

#ifdef __cplusplus
}
#endif
