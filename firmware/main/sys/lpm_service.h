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
void lpm_service_dump_timers(void);
void lpm_service_print_idle_stat(void);

// 后台策略刷新（电源 1s 任务开头调用；只更新策略与 LVGL 允许位，不做麦 I2C 事务）。
void lpm_service_background_tick(void);
// 后台麦执行器（电源 1s 任务末尾、PMIC 采样完成之后调用）；返回 true 表示本轮发生了麦关/开切换，
// 调用方据此给共享总线留一段静置恢复窗口再读 PMIC。
bool lpm_service_mic_actuator_tick(void);

// 诊断：熄屏暂停态下做 N 次 kick→worker 唤醒→处理→再暂停往返计时并打印 min/mean/P95/max（恢复原屏幕状态）。
esp_err_t lpm_service_test_lvgl_kick(uint32_t rounds);

// P2（仅在编译 PM_ENABLE 且 2.16 cap 含 bit2 时可进入）RAM 档位诊断与无人值守自动回退测试：
void lpm_service_dump_pm_locks(void);              // esp_pm_dump_locks(stdout) 或提示未编译
esp_err_t lpm_service_set_min_freq(int min_freq_mhz); // RAM 目标 min_freq_mhz（仅允许 80 或 160）
esp_err_t lpm_service_start_p2_autotest(uint32_t seconds); // 设 mode 2 并武装 N 秒后自动回 mode 1（PM 配置/锁出错提前熔断回退）

// 诊断导出只读快照（锁内仅结构拷贝，不触发 refresh 或执行器动作）。
typedef struct {
    int req_mode;               // -1 表示未显式设档
    uint32_t eff_mask;          // s_last_out.mask
    uint32_t cap_mask;          // exec_cap_mask 有效位掩码
    int state;                  // lpm_state_t
    bool want_lvgl_pause;
    bool mic_allow_idle_close;
    bool hold_cpu_freq_max;
    bool hold_no_light_sleep;
    bool pm_tickless_active;
    bool pm_tickless_compiled;
    bool mic_idle_fused;
    uint8_t mic_consec_fail;
    int pm_min_freq_target;
    uint32_t pm_cfg_err_cnt;
    uint32_t pm_lock_err_cnt;
} lpm_service_diag_t;

void lpm_service_get_diag(lpm_service_diag_t *out);

#ifdef __cplusplus
}
#endif
