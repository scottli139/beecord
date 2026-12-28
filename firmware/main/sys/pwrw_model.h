// W2 供电三态、五槽卡面纯模型、供电区间计时与电源健康分级纯逻辑（零 esp_* 依赖，跟踪 issue #35）。
// 规格见 WIDGET_W2_POWER_DIAG_PLAN.md §4.1～§4.6 与 §11 拍板结果。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pwrw_review.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PWRW_PCT_UNKNOWN 0xFFu
#define PWRW_CARD_PILL_CAP 8u
// USB 已接未充电时判满充/近满充停充的电压阈值（mV）或电量阈值（%）。
#define PWRW_USB_FULL_PCT 99u
#define PWRW_USB_FULL_VBAT_MV 4150u
// 低电预警展示阈值（与 H1 首页 <15% 橙色提示一致，仅展示不触发停录）。
#define PWRW_LOW_PCT_DISPLAY 15u
// 体检低电禁测阈值（已拍板 §11 第 2 项 A：未充电 pct < 20%）。
#define PWRW_TEST_MIN_START_PCT 20u

typedef enum {
    PWRW_SUPPLY_BATTERY = 0,   // VBUS 不在位，电池供电
    PWRW_SUPPLY_CHARGING,      // VBUS 在位且充电中
    PWRW_SUPPLY_USB_FULL,      // VBUS 在位未充电（满充/近满充停充）
    PWRW_SUPPLY_USB_IDLE       // VBUS 在位未充电（其他暂缓原因）
} pwrw_supply_mode_t;

typedef struct {
    bool vbus_present;      // VBUS_GOOD / st1 bit5
    bool charging;          // STATUS2 充电态
    bool pct_known;         // 电量是否有效已知
    uint8_t pct;            // 0..100
    bool vbat_valid;        // VBAT ADC 有效位
    uint16_t vbat_mv;       // 电池电压（mV）
} pwrw_supply_input_t;

typedef enum {
    PWRW_BADGE_BLUE = 0,
    PWRW_BADGE_AMBER = 1
} pwrw_badge_t;

typedef enum {
    PWRW_CARD_TARGET_PWR = 0,
    PWRW_CARD_TARGET_TEST,
    PWRW_CARD_TARGET_REVIEW
} pwrw_card_target_t;

typedef enum {
    PWRW_CARD_STATE_TEST_RUNNING = 0,
    PWRW_CARD_STATE_REVIEW,
    PWRW_CARD_STATE_UNKNOWN,
    PWRW_CARD_STATE_LOW,
    PWRW_CARD_STATE_CHARGING,
    PWRW_CARD_STATE_USB_IDLE,
    PWRW_CARD_STATE_BATTERY
} pwrw_card_state_t;

typedef struct {
    pwrw_supply_input_t supply;
    uint32_t battery_interval_s;         // 当前纯电池区间已持续秒数（常态卡 desc 用）
    bool test_running;
    uint32_t test_remain_s;              // 体检剩余秒数
    bool has_unread_review;              // 已经 pwrw_review_is_unread 判定的未读标志
    pwrw_review_class_t review_class;    // 未读复盘类型（has_unread_review 时有效）
    bool review_has_vbat;                // 复盘是否有可对齐事故电压
    uint16_t review_vbat_mv;             // 复盘事故电压（mV）
} pwrw_card_input_t;

typedef struct {
    pwrw_card_state_t state;
    pwrw_badge_t badge;
    pwrw_card_target_t target;
    uint8_t bar_pct;                     // WCARD_VIS_MINIBAR 百分比（0..100，未知为 0）
    char pill[8];                        // <= 7 字节 + NUL（适配 s_pill[8]）
    char big[16];
    char sub[40];
    char desc[64];
} pwrw_card_view_t;

typedef struct {
    bool vbus_present;
    uint32_t start_uptime_s;
    uint32_t base_s;                     // 起点之前已累计的秒数（跨重启恢复用）
} pwrw_supply_timer_t;

typedef enum {
    PWRW_HEALTH_OK = 0,
    PWRW_HEALTH_RECOVERED,
    PWRW_HEALTH_FAIL,
    PWRW_HEALTH_UNKNOWN
} pwrw_health_t;

typedef struct {
    bool pct_known;                      // 基础采样电量有效已知
    uint32_t consec_sample_errs;         // 连续基础采样错误次数
    uint32_t rail_fix_fail;              // DCDC 轨守护自动修复失败次数（本启动）
    uint32_t i2c_resync_fail;            // I2C 探活/芯片 ID 对齐失败次数（本启动）
    uint32_t rail_drift_events;          // DCDC 轨确认漂移事件次数（本启动）
    uint32_t adc_repair_count;           // ADC 配置自修复成功次数（本启动）
} pwrw_health_input_t;

// 纯格式化：无符号整数结果写入 buf（容量不足不截断返回 0；成功返回写入字符数不含 NUL）。
size_t pwrw_fmt_mv(uint16_t mv, char *buf, size_t cap);                 // "4.14 V"
size_t pwrw_fmt_test_min_cn(uint32_t sec, char *buf, size_t cap);      // 体检时长："10 分钟"/"1 分 35 秒"/"12 秒"
size_t pwrw_fmt_supply_dur_cn(uint32_t sec, char *buf, size_t cap);    // 区间时长：<60s "N 秒"，<1h "N 分"，<10h "N 小时 M 分"，>=10h "N 小时"

pwrw_supply_mode_t pwrw_supply_classify(const pwrw_supply_input_t *in);

// 构建五槽电源卡模型（完全复用 wcard 字段，无硬件与颜色 hex 依赖）。成功 0，空参 -1。
int pwrw_card_build(const pwrw_card_input_t *in, pwrw_card_view_t *out);

// 供电区间计时：VBUS 状态沿归零重计；无符号差抗 uptime 回绕。
void pwrw_supply_timer_reset(pwrw_supply_timer_t *t, bool vbus_present, uint32_t now_uptime_s);
uint32_t pwrw_supply_timer_feed(pwrw_supply_timer_t *t, bool vbus_present, uint32_t now_uptime_s);
void pwrw_supply_timer_persist(const pwrw_supply_timer_t *t, uint32_t now_uptime_s,
                               bool *saved_vbus, uint32_t *saved_total_s);
// 仅当 saved_valid 且持久化的供电类型与当前 VBUS 一致时恢复累计秒数并返回 true，否则从 0 重置返回 false。
bool pwrw_supply_timer_restore(pwrw_supply_timer_t *t, bool saved_valid, bool saved_vbus,
                               uint32_t saved_total_s, bool now_vbus, uint32_t now_uptime_s);

// 四档电源健康哨兵：未知（pct_known=false）> 需检查（rail_fix_fail>0 或 consec_sample_errs>=3，
// 或 i2c_resync_fail>0 且最近一次采样仍失败）> 已自愈（轨漂移/ADC 修复，或 i2c_resync_fail>0 且采样已恢复）> 正常；
// 普通 I2C 首错自愈不参与黄标；重同步失败后随下一次采样成功自动转为已自愈，不在单次开机内锁死需检查。
pwrw_health_t pwrw_health_eval(const pwrw_health_input_t *in);

// 最近开关机列表时间标签（本地时区 epoch 秒输入）：同日 "今天 HH:MM"，前一天 "昨天 HH:MM"，
// 其他日期 "MM-DD HH:MM"；boot RTC 无效时回退 "启动 #<seq>"。成功返回字符数，失败 0。
size_t pwrw_format_boot_time_label(int64_t boot_rtc_epoch_s, bool rtc_valid, uint32_t seq,
                                   int64_t now_rtc_epoch_s, bool now_rtc_valid,
                                   char *out, size_t cap);

typedef struct {
    bool review_ready;          // 复盘缓存是否已就绪
    uint32_t next_seq;          // 当前 boot 历史 next_seq
    uint32_t last_next_seq;     // 上次刷新缓存时的 next_seq
    uint32_t now_s;             // 当前 uptime 秒
    uint32_t last_try_s;        // 上次尝试刷新缓存的 uptime 秒
    bool now_rtc_valid;         // 当前 RTC 快照有效
    int64_t now_rtc_epoch_s;    // 当前本地 epoch 秒（now_rtc_valid=false 时不参与日期比较）
    bool cached_rtc_valid;      // 上次刷新缓存时的 RTC 有效标志
    int64_t cached_rtc_epoch_s; // 上次刷新缓存时的本地 epoch 秒
} pwrw_review_refresh_input_t;

// 复盘与最近开关机缓存刷新判定（避免每秒持锁拷贝历史，同时保证 time_label 相对日期词不过期）：
// 未就绪、next_seq 变化、开机 <60s 内每 5s 重试、RTC 有效标志变化、或本地日期（epoch/86400）
// 相对上次刷新发生变化（跨午夜或 RTC/对时跨天跳变）时返回 true；空参返回 false。
bool pwrw_review_cache_refresh_due(const pwrw_review_refresh_input_t *in);

#define PWRW_SUPPLY_KV_SIZE 20u

typedef struct {
    bool vbus_present;          // 保存时的供电类型（VBUS 是否在位）
    uint32_t total_s;           // 保存时刻本区间已累计秒数
    int64_t start_rtc_epoch_s;  // 区间起点本地 epoch 秒（无效为 -1）
} pwrw_supply_kv_t;

// 供电区间持久化小 KV 编解码（20B，magic 'PI' + ver1 + CRC16-CCITT-FALSE）。
size_t pwrw_supply_kv_encode(const pwrw_supply_kv_t *kv, uint8_t *out, size_t cap);
bool pwrw_supply_kv_decode(const uint8_t *data, size_t len, pwrw_supply_kv_t *out);

#ifdef __cplusplus
}
#endif
