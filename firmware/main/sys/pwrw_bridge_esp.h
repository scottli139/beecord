// W2 后台只读快照桥（仅 2.16 构建，BEECORD_HAS_PWR_WIDGET）：
// 挂在 power_poll_task 1Hz 尾部发布 pwrw_bridge_snapshot_t（电源/三态/区间计时/健康/复盘/最近启动/业务与导出状态）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sys/power_axp.h"
#include "sys/pwrw_export_esp.h"
#include "sys/pwrw_log_ring_esp.h"
#include "sys/pwrw_model.h"
#include "sys/pwrw_review.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PWRW_BRIDGE_RECENT_CAP 4u

typedef struct {
    bool valid;
    uint32_t seq;
    uint8_t reset_reason;
    uint8_t slot;               // DIAG_SLOT_* 枚举值
    bool rtc_valid;
    int64_t rtc_local_epoch_s;
    uint16_t vbat_mv;
    uint8_t battery_pct;
    bool detail_available;      // 可按复盘详情页打开（loss/lowvolt/panic/usb）
    pwrw_review_class_t cls;
    char time_label[32];        // "今天 HH:MM" / "昨天 HH:MM" / "MM-DD HH:MM" / "启动 #seq"
    char type_label[32];        // 列表类型标签（手动关机后上电/软件重启/USB 复位/电源键开机等）
} pwrw_recent_boot_t;

typedef struct {
    uint32_t version;           // 每次发布递增
    uint32_t uptime_ms;
    power_axp_status_snapshot_t pwr;
    pwrw_supply_input_t supply_in;
    pwrw_supply_mode_t supply_mode;
    uint32_t interval_duration_s;       // 当前供电区间（电池或 USB）已持续秒数
    int64_t interval_start_rtc_epoch_s; // 本区间起点本地 epoch（无效 -1）
    bool interval_restored;             // 当前区间是否跨重启恢复
    pwrw_health_t health;

    bool review_ready;
    bool has_unread_review;
    uint32_t review_ack_seq;
    pwrw_review_input_t review_in;
    pwrw_review_result_t review_res;

    uint32_t recent_count;      // recent[0] 最新（本次开机），最多 PWRW_BRIDGE_RECENT_CAP 条
    pwrw_recent_boot_t recent[PWRW_BRIDGE_RECENT_CAP];

    bool rec_busy;
    bool ota_busy;
    bool ble_dl_busy;
    bool format_busy;
    bool sd_mounted;
    bool metronome_running;
    bool pslog_running;
    pwrw_export_status_t export_st;
    pwrw_log_ring_esp_snap_t log_ring;
} pwrw_bridge_snapshot_t;

// 短临界区整体拷贝已发布快照；尚无已发布快照返回 false（out 清零）。
bool pwrw_bridge_get_snapshot(pwrw_bridge_snapshot_t *out);

// 仅由 power_poll_task 1Hz 尾部调用（内部 SRAM 栈上下文）：执行 NVS 读写、复盘计算与原子发布。
void pwrw_bridge_tick_1hz(void);

// 非阻塞请求异步补采完整电源现场（转调 power_axp_request_diag_sample_refresh，带冷却）。
void pwrw_bridge_request_refresh(void);

// 复盘「知道了」：立即在已发布 RAM 快照清未读标志并置后台 NVS 写请求（NVS 由电源任务写）。
void pwrw_bridge_request_ack_review(void);

#ifdef __cplusplus
}
#endif
