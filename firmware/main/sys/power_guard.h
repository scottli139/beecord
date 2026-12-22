// Beecord 电源采样守卫与低压跟踪纯逻辑（power_guard.h）。
// 硬件无关，宿主可测；I2C 读写与落盘执行在 power_axp.c / diag_esp.c。
// 职责：过滤被 ADC 调试复用位污染的电压/电量样本、电压低电兜底确认、
// 低压/快速下跌时的加密诊断采样与受防抖保护的立即落盘决策。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "diag_power.h"
#include "power.h"

#define POWER_GUARD_VLOW_MV 3450u
#define POWER_GUARD_VLOW_RELEASE_MV 3650u
#define POWER_GUARD_VLOW_CONFIRM_N 8u
#define POWER_GUARD_VLOW_RELEASE_N 5u

#define POWER_GUARD_LOW_TRACK_MV 3600u
#define POWER_GUARD_LOW_TRACK_RELEASE_MV 3650u
#define POWER_GUARD_LOW_TRACK_PERIOD_S 5u
#define POWER_GUARD_NORMAL_PERIOD_S 30u

#define POWER_GUARD_FORCE_SAVE_MIN_S 5u
#define POWER_GUARD_DROP_DELTA_MV 50u
#define POWER_GUARD_INVALID_UI_STREAK 3u

#define POWER_GUARD_ADC_REQUIRED_MASK 0x1Du
#define POWER_GUARD_ADC_CTRL_DEBUG_MASK 0xC0u
#define POWER_GUARD_VBAT_H_DBG_MASK 0xC0u
#define POWER_GUARD_TS_H_DBG_MASK 0x40u

enum {
    POWER_GUARD_ACT_SAMPLE = 1u << 0,
    POWER_GUARD_ACT_FORCE_SAVE = 1u << 1,
    POWER_GUARD_ACT_REPAIR_ADC = 1u << 2,
};

typedef struct {
    power_t power;
    uint32_t last_diag_uptime_s;
    uint32_t last_force_save_uptime_s;
    uint32_t next_repair_uptime_s;
    uint16_t last_diag_vbat_mv;
    uint8_t invalid_streak;
    uint8_t vbat_h_bad_streak;
    uint8_t repair_fails;
    uint8_t vlow_count;
    uint8_t vlow_release_count;
    bool have_last_diag;
    bool have_last_diag_vbat;
    bool have_force_saved;
    bool low_track;
    bool vlow_confirmed;
} power_guard_t;

typedef struct {
    uint8_t actions;
    uint8_t ui_pct;
    uint8_t ui_events;
    uint8_t save_reason;
} power_guard_out_t;

void power_guard_init(power_guard_t *g);
uint8_t power_guard_adc_ctrl_target(uint8_t current);
bool power_guard_adc_ctrl_bad(uint8_t adc_ctrl);
bool power_guard_vbat_h_bad(uint8_t reg34);
bool power_guard_ts_h_bad(uint8_t reg36);
bool power_guard_values_valid(uint8_t reg34, uint16_t vbat_mv, uint8_t raw_pct);

// AXP2101 DCDC 配置基线（0x80..0x85 共 6 字节）：0x80=0x0F（DCDC1~4 使能、非强制 CCM）、
// 0x81=0x00（默认 Auto PWM/PFM）、0x82..0x85 = 3.3V/0.9V/1.2V/1.8V。
// 该域为 PMIC System Reset 域，总线错写后跨 SoC 热复位残留，需要守护纠偏。
#define POWER_GUARD_DCDC_CFG_LEN 6u
void power_guard_dcdc_cfg_expected(uint8_t out[POWER_GUARD_DCDC_CFG_LEN]);
bool power_guard_dcdc_cfg_bad(const uint8_t cfg[POWER_GUARD_DCDC_CFG_LEN]);

bool power_guard_request_repair(power_guard_t *g, uint32_t now_s);
void power_guard_note_repair_result(power_guard_t *g, uint32_t now_s, bool ok);

void power_guard_feed(power_guard_t *g, uint32_t now_s, bool sample_ok, uint8_t reg34,
                      uint16_t vbat_mv, uint8_t raw_pct, bool charging, power_guard_out_t *out);

// AXP2101 PWR 按键 FSM：基于实测 0x49 低 4 位锁存状态（按下沿 0x02、1.5s 长按 0x04、
// 松手上升沿 0x01、短按松手 0x08）跟踪按下起点：单击松手即发不加双击窗口；按住满 2.5s
// 发关机警告（距 6s 硬件断电留 3.5s 余量），警告后松手发取消提示，松手同拍不补发警告。
#define PWR_KEY_FSM_ACT_NONE 0u
#define PWR_KEY_FSM_ACT_CLICK 1u
#define PWR_KEY_FSM_ACT_LONG_WARN 2u
#define PWR_KEY_FSM_ACT_CANCEL_WARN 3u
#define PWR_KEY_FSM_LONG_WARN_MS 2500LL

typedef struct {
    bool down;
    bool warn_fired;
    int64_t down_ms;
} pwr_key_fsm_t;

void pwr_key_fsm_init(pwr_key_fsm_t *fsm);
uint8_t pwr_key_fsm_step(pwr_key_fsm_t *fsm, bool status_valid, uint8_t irq_status,
                         int64_t now_ms, uint8_t *clear_mask);

#ifdef __cplusplus
}
#endif
