// 熄屏功耗收敛策略的设备侧服务胶水（LOW_POWER_PLAN.md §5/§6）。
// 纯逻辑状态机在 lpm_policy.c（宿主可测）；本文件采集设备输入、管理 RAM 档位并执行硬件动作。
// 所有档位/掩码仅驻留 RAM，不写 NVS，重启回默认编译档。
#pragma once

#include <stdint.h>

#include "esp_err.h"

#include "lpm_policy.h"

// 本阶段固件允许实际执行的特性位与启动默认档位（P0 纯观测为 0 / mode 0）。
#ifndef LPM_CAP_EXECUTABLE_MASK
#define LPM_CAP_EXECUTABLE_MASK 0u
#endif
#ifndef LPM_BOOT_DEFAULT_MODE
#define LPM_BOOT_DEFAULT_MODE 0u
#endif

#ifdef __cplusplus
extern "C" {
#endif

void lpm_service_init(void);

// 仅采集输入并刷新纯策略输出，不做 I2C/音频/LVGL 副作用（可在 pm 查询与 LVGL 上下文调用）。
lpm_policy_out_t lpm_service_refresh(void);
void lpm_service_print_status(void);
void lpm_service_print_summary(void);

esp_err_t lpm_service_set_mode(uint8_t mode);
esp_err_t lpm_service_set_mask(uint32_t raw_mask);
void lpm_service_clear_mic_fuse(void);

// 后台周期驱动点（P1b 起由既有电源 1s 任务调用；P0 只刷新计数不执行关麦）。
void lpm_service_background_tick(void);

#ifdef __cplusplus
}
#endif
