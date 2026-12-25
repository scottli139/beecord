// W2 异常关机复盘纯逻辑（硬件无关，零 esp_* 依赖；跟踪 issue #35，设计见 WIDGET_W2_POWER_DIAG_PLAN.md §4.4）。
// 输入由后台适配层从 diag_history、预期人为关机标记与 diag_power 事故槽短拷后传入；
// 输出为分类结果与定长文案视图，不读写 NVS/I2C，不分配内存，可在宿主侧穷举测试。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 与 ESP-IDF esp_reset_reason_t 数值保持一致（仅取数值避免依赖 esp_system.h）。
#define PWRW_RESET_UNKNOWN 0u
#define PWRW_RESET_POWERON 1u
#define PWRW_RESET_EXT 2u
#define PWRW_RESET_SW 3u
#define PWRW_RESET_PANIC 4u
#define PWRW_RESET_INT_WDT 5u
#define PWRW_RESET_TASK_WDT 6u
#define PWRW_RESET_WDT 7u
#define PWRW_RESET_DEEPSLEEP 8u
#define PWRW_RESET_BROWNOUT 9u
#define PWRW_RESET_SDIO 10u
#define PWRW_RESET_USB 11u

// 事故样本与本次上电最大允许间隔（秒）：超过则视为陈旧槽不误配。
#define PWRW_REVIEW_MAX_ALIGN_GAP_S (24 * 3600)
// 低电压复盘判定阈值（mV）：低于该值归 lowvolt 而非普通有电断电。
#define PWRW_REVIEW_LOWVOLT_MV 3600u
// loss 内部「断电前电压偏低」提示阈值（mV）。
#define PWRW_REVIEW_LOW_HINT_MV 3700u

typedef enum {
    PWRW_REVIEW_NORMAL = 0,      // 预期人为关机后的上电（正常，列表标签展示）
    PWRW_REVIEW_SW_RESET,        // SW 软件重启（如 OTA 切槽；仅列表标签，不弹复盘）
    PWRW_REVIEW_UNKNOWN_RESET,   // 未在真值表内的复位原因（保守不报警）
    PWRW_REVIEW_LOSS,            // 非预期断电（kind loss）
    PWRW_REVIEW_LOWVOLT,         // 低电压/欠压关机（kind lowvolt）
    PWRW_REVIEW_PANIC,           // 系统异常/看门狗重启（kind panic）
    PWRW_REVIEW_USB              // USB 主机侧复位（kind usb，仅列表点入详情，不亮琥珀卡）
} pwrw_review_class_t;

typedef enum {
    PWRW_LOSS_HINT_NONE = 0,
    PWRW_LOSS_HINT_AMPLE,   // 断电前电池电压充足
    PWRW_LOSS_HINT_LOW,     // 断电前电池电压偏低
    PWRW_LOSS_HINT_NO_DATA  // 无有效且时间可对齐的事故电压样本
} pwrw_loss_hint_t;

typedef struct {
    uint32_t seq;                       // 本次启动记录序号（diag_history seq）
    uint8_t reset_reason;               // PWRW_RESET_* 数值
    bool expected_manual_poweroff;      // 本次上电前是否消费到固件写入的预期人为关机标记
    bool rtc_valid;                     // 本次启动 RTC 本地时间有效
    int64_t boot_rtc_epoch_s;           // 本次启动本地 epoch 秒（rtc_valid 时有意义）
    bool incident_valid;                // 事故电源窗口存在且有样本
    bool incident_vbat_valid;           // 事故槽最后样本 VBAT 有效位
    uint16_t incident_vbat_mv;          // 事故槽最后样本 VBAT（mV）
    uint8_t incident_pct;               // 事故槽最后样本电量（0..100，>100 视为无效）
    uint32_t incident_uptime_s;         // 事故槽最后样本 uptime（秒）
    bool incident_rtc_valid;            // 事故槽最后样本时间有效
    int64_t incident_rtc_epoch_s;       // 事故槽最后样本本地 epoch 秒
    bool coredump_present;              // Flash 中当前存在校验通过的 core dump
    char panic_reason[160];             // esp_core_dump_get_panic_reason 文本（可空串）
    char exc_task[32];                  // esp_core_dump summary.exc_task（可空串）
    char time_label[32];                // 适配层已格式化好的短中文时间标签（如 "今天 08:42"；空串回退 #seq）
    bool cur_vbat_valid;                // 当前 1Hz 电源缓存 VBAT 有效（供 USB 复位行展示当时电压）
    uint16_t cur_vbat_mv;               // 当前 1Hz 电源缓存 VBAT（mV）
    uint8_t cur_pct;                    // 当前表显电量（0..100）
    bool cur_vbus_good;                 // 当前 VBUS_GOOD（USB 已接入且电压正常）
    uint16_t cur_vbus_mv;               // 当前 USB 输入电压缓存（mV）
} pwrw_review_input_t;

typedef struct {
    pwrw_review_class_t cls;
    bool trigger_unread_card;           // 类型本身属于 LOSS/LOWVOLT/PANIC 三类琥珀提醒（PLAN §11 第 6 项 A）
    bool has_aligned_pre_power;         // 事故电压可用且样本时间早于本次上电且间隔 <= 24h
    uint16_t pre_vbat_mv;               // has_aligned_pre_power 时有效
    bool pre_pct_valid;                 // has_aligned_pre_power 且事故 pct <= 100
    uint8_t pre_pct;                    // 事故电量百分比
    uint32_t pre_uptime_s;              // 事故样本记录的持续运行秒数
    pwrw_loss_hint_t hint;              // loss 子类提示（lowvolt 亦标 LOW）
    bool stack_overflow;                // panic_reason 含大小写不敏感的 "stack overflow"
} pwrw_review_result_t;

typedef enum {
    PWRW_TONE_WARN = 0,
    PWRW_TONE_DANGER,
    PWRW_TONE_BLUE
} pwrw_badge_tone_t;

typedef struct {
    char key[32];
    char val[72];
} pwrw_kv_row_t;

typedef struct {
    pwrw_badge_tone_t badge_tone;
    char badge_label[24];
    char title[64];
    char desc[256];
    pwrw_kv_row_t rows[4];
    char note[128];
} pwrw_review_view_t;

// 纯分类：判定真值表与事故样本时间对齐，不写未定义字段（函数内 memset 清零后填写）。
void pwrw_review_classify(const pwrw_review_input_t *in, pwrw_review_result_t *out);

// 是否应在小组件上亮未读琥珀复盘卡：仅三类提醒且 seq 相对已确认 ack_seq 更新（支持 uint32 序号回绕）。
bool pwrw_review_is_unread(const pwrw_review_result_t *res, uint32_t seq, uint32_t ack_seq);

// 五槽电源卡复盘分支的 sub/desc 文案（供 pwrw_model 复用；res 与 in 须来自同一次 classify）。
void pwrw_review_card_text(const pwrw_review_input_t *in, const pwrw_review_result_t *res,
                           char *sub_out, size_t sub_cap, char *desc_out, size_t desc_cap);

// 复盘详情页视图生成：仅 LOSS/LOWVOLT/PANIC/USB 返回 0，其余类或空参数返回 -1。
int pwrw_review_build_view(const pwrw_review_input_t *in, const pwrw_review_result_t *res,
                           pwrw_review_view_t *out);

#ifdef __cplusplus
}
#endif
