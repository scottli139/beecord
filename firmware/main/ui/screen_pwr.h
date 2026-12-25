// 熄屏管理器（screen_pwr.h，M5.1）。
// 设计依据：DESIGN_SYSTEM v1.6 §3 熄屏层（z60 纯黑/触控关闭）+ M5_PLAN D6。
// 实现：纯黑覆盖层 + 触摸 indev 停用；亮度命令因 SPI 并发问题暂不接入。
// 无操作计时取 LVGL 内置 indev inactive time；早期 BOOT 键（GPIO0）临时唤醒方案，
// M5.2 由 keyd 按键子系统事件替换（见 screen_pwr.c 注记）。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

// 默认 10s；M5.4 启动时由 settings 载入持久值，运行期可经 screen_pwr_set_timeout_ms 修改
#define UI_SCREEN_OFF_MS 10000

// 初始化：创建熄屏黑层（叠加在最上层，z 序=创建顺序最后）+ 无操作监视。
// 须在 LVGL 锁内、页面构建完成后调用。
esp_err_t screen_pwr_init(lv_obj_t *screen, lv_indev_t *indev);

// 亮/熄屏（REPL `screen off|on` 与唤醒路径用）；返回当前是否已熄屏
bool screen_pwr_set_on(bool on);
// 延迟补注册触摸 indev 后同步给电源管理（已持或自取 LVGL 锁，按当前熄/亮屏态启用状态对齐）
void screen_pwr_set_indev(lv_indev_t *indev);
bool screen_pwr_is_off(void);

// 当前是否有覆盖在黑层之上或依赖 LVGL 定时器的浮层/toast/警告处于可见活动态（只读）
bool screen_pwr_is_overlay_active(void);
// 熄屏 LVGL worker 是否已被事件化暂停（P1a 维护，受板级支持位与策略允许位约束）
bool screen_pwr_is_lvgl_off_paused(void);

// 策略允许位同步（lpm_service 单向调用）；allow 由真变假时若已暂停立即 resume 恢复 worker。
void screen_pwr_set_lvgl_pause_allowed(bool allow);
// 唤醒/恢复 LVGL worker（ui_msg_post 投递成功后与 screen_pwr_set_on(true) 调用，幂等）。
void screen_pwr_kick_lvgl(void);
// msg_pump 排空循环末尾在 LVGL worker 上下文调用；msg_queue 为 s_msg_q（void* 避免头文件依赖 queue.h）。
void screen_pwr_on_msg_pump_drained(void *msg_queue);

typedef struct {
    bool allowed;
    bool paused;
    uint32_t pauseCnt;
    uint32_t resumeCnt;
    uint32_t pauseSkipCnt;
    uint32_t kickCnt;
    uint32_t lastWakeUs; // 最近一次 resume 到下一次 msg_pump 排空入口的实测间隔（µs）
    uint32_t pumpTailCalls;
    uint32_t earlyAllowOffCnt;
    uint32_t gateTimeoutCnt;
} screen_lvgl_lp_diag_t;

void screen_pwr_get_lvgl_lp_diag(screen_lvgl_lp_diag_t *out);
void screen_pwr_dump_lvgl_lp_trace(void);

typedef struct {
    uint32_t seq;
    uint32_t t_ms;
    uint32_t aux;
    uint8_t type;
} screen_lvgl_lp_trace_item_t;

// 只读拷贝最近最多 max_items 条 LP trace（按 seq 升序，最旧在前），返回实际条数；不取 LVGL 锁。
uint32_t screen_pwr_copy_lvgl_lp_trace(screen_lvgl_lp_trace_item_t *out, uint32_t max_items);
// 无锁 seqlock 读取指定 resume 序号对应的“resume→下一次 msg_pump 排空入口”间隔；未记录到返回 false。
bool screen_pwr_get_wake_latency_us(uint32_t resume_seq, uint32_t *out_us);

// M5.4：无操作熄屏超时设置（0=永不熄屏；持久化由 settings 负责，本函数只生效）
void screen_pwr_set_timeout_ms(uint32_t ms);

// 会话级临时保亮持有位（如节拍器运行期保亮）：只暂缓 off_monitor 自动熄屏，
// 不修改 s_off_timeout_ms / SETTINGS_SCREEN_OFF_S，不调用 trigger_activity；
// 全部持有位释放后恢复用户原有熄屏时长完整倒计时。原子操作、无 LVGL 调用，任意任务可调用。
#define SCREEN_PWR_HOLD_METRONOME (1u << 0)
void screen_pwr_set_keep_awake_hold(uint32_t mask, bool hold);
uint32_t screen_pwr_get_keep_awake_holds(void);

// 熄屏低功耗模式（仅支持板型 2.16 可设 1/2，其余板型仅 0）：
//   0 = 原纯黑覆盖层（基线）；1 = dummy draw + CO5300 Deep Standby（深省电、唤醒较慢）；
//   2 = dummy draw + CO5300 Display Off（默认，快唤醒、停止面板扫描与 SPI 帧流）。
// 不持久化，重启恢复默认 2。切换前若处于熄屏先恢复亮屏，保证状态干净。
bool screen_pwr_set_sleep_mode(uint8_t mode);
uint8_t screen_pwr_get_sleep_mode(void);
// 低功耗路径是否已因错误熔断退回纯黑层（诊断观测用）
bool screen_pwr_low_power_fused(void);

#ifdef __cplusplus
}
#endif
