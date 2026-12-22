// 熄屏待机功耗收敛纯逻辑策略 FSM（LOW_POWER_PLAN.md §5/§6）。
// 零 ESP/FreeRTOS 依赖：宿主单测直接编译；设备侧由胶水层采集输入、执行输出。
// 开关档位与掩码均为 RAM 运行态，不持久化 NVS。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LPM_MASK_LVGL_PAUSE (1u << 0)       // bit0：熄屏 LVGL worker 事件化暂停
#define LPM_MASK_MIC_IDLE_CLOSE (1u << 1)   // bit1：熄屏空闲麦下电
#define LPM_MASK_PM_TICKLESS (1u << 2)      // bit2：P2 允许 DFS + tickless 轻睡

#define LPM_MASK_P1 (LPM_MASK_LVGL_PAUSE | LPM_MASK_MIC_IDLE_CLOSE)
#define LPM_MASK_P2 (LPM_MASK_P1 | LPM_MASK_PM_TICKLESS)

#define LPM_MIC_IDLE_CLOSE_DELAY_MS 3000u
#define LPM_MIC_FAIL_FUSE_THRESHOLD 3u

typedef enum {
    LPM_STATE_ACTIVE = 0,     // 亮屏非忙
    LPM_STATE_BUSY = 1,       // 录音/起录窗口/BLE 窗口/OTA/浮层活动
    LPM_STATE_LP_PREP = 2,    // 熄屏非忙（未开 P2 轻睡档）
    LPM_STATE_LP_TICKLESS = 3 // 熄屏非忙且 P2 轻睡档允许
} lpm_state_t;

typedef struct {
    uint32_t mask;
    bool mic_idle_armed;
    uint64_t mic_idle_since_ms;
    uint8_t mic_consec_fail;
    bool mic_idle_fused;
} lpm_policy_t;

typedef struct {
    uint64_t now_ms;
    bool screen_off;
    bool recorder_idle;           // buzz_recorder_state() == IDLE（暂停态为 false）
    bool rec_starting;            // CUE_WAIT 或起录处理中
    bool ble_active;              // BLE 射频窗口运行中或已连接
    bool fw_busy;                 // OTA 忙
    bool overlay_active;          // 提醒/关机警告/需 LVGL 定时器推进的浮层活动
    bool beep_busy;               // 提示音播放中或排队等扬声器锁
    bool lvgl_paused_now;         // 反馈：worker 当前确实处于熄屏暂停
    bool mic_hw_open_now;         // 反馈：麦当前硬件会话为 open
    bool pm_tickless_compiled;    // CONFIG_PM_ENABLE && CONFIG_FREERTOS_USE_TICKLESS_IDLE 编译开启
} lpm_policy_in_t;

typedef struct {
    lpm_state_t state;
    uint32_t mask;
    bool want_lvgl_pause;         // 策略希望 worker 熄屏暂停（执行层叠加队列空/锁条件后动作）
    bool mic_allow_idle_close;    // 策略允许本次空闲关麦（电平条件，执行层幂等 close）
    bool hold_cpu_freq_max;       // 期望持 ESP_PM_CPU_FREQ_MAX 锁
    bool hold_no_light_sleep;     // 期望持 ESP_PM_NO_LIGHT_SLEEP 锁
    bool pm_tickless_active;      // 处于 S_LP_TICKLESS（允许自动轻睡）
} lpm_policy_out_t;

bool lpm_policy_should_pause_lvgl(bool allow, bool screen_off, bool queue_empty,
                                  bool overlay_active, bool already_paused);

void lpm_policy_init(lpm_policy_t *s, uint8_t boot_mode, uint32_t cap_mask);
bool lpm_policy_set_mode(lpm_policy_t *s, uint8_t mode, uint32_t cap_mask);
uint32_t lpm_policy_set_mask(lpm_policy_t *s, uint32_t raw_mask, uint32_t cap_mask);
void lpm_policy_clear_fuse(lpm_policy_t *s);
void lpm_policy_note_mic_open_result(lpm_policy_t *s, bool ok);
lpm_policy_out_t lpm_policy_step(lpm_policy_t *s, const lpm_policy_in_t *in);

#ifdef __cplusplus
}
#endif
