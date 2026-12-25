// W2 电源诊断桥与导出的宿主仿真适配器（仅桌面 sim 编译，模拟 BEECORD_HAS_PWR_WIDGET 后端）。
// 对上提供与固件 pwrw_bridge_esp.h / pwrw_export_esp.h 完全相同的函数签名，供 desk_pwr.c 不加修改地
// 在目标（真实后端）与 sim（本假后端）链接；场景与 flows 通过本头文件注入假快照并观测请求/模拟 NVS。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sys/pwrw_bridge_esp.h"
#include "sys/pwrw_export_esp.h"

#ifdef __cplusplus
extern "C" {
#endif

// 复位为干净的默认假快照（93% 电池供电、vbat 4064mV、vsys 4071mV、35.5°C、区间 8100s、无未读、导出 idle）。
void pwrw_sim_bridge_reset_default(void);

// 直接编辑当前假桥快照指针；改完调用 pwrw_sim_bridge_sync_derived() 由真实纯逻辑重算派生字段。
pwrw_bridge_snapshot_t *pwrw_sim_bridge_edit(void);

// 由真实 pwrw_supply_classify / pwrw_review_classify 重算 supply_in/supply_mode/review_res/review_ready，
// 并递增快照 version（has_unread_review 在 get_snapshot 时按模拟 NVS ack_seq 实时判定）。
void pwrw_sim_bridge_sync_derived(void);

// 便捷设置复盘场景输入（真实 classify 分类）；unread=true 时把模拟已读水位 ack_seq 置为 seq-1，
// unread=false 时置为 seq（使 has_unread_review 与类型 trigger_unread_card 规则一致）。
void pwrw_sim_bridge_set_review_scenario(pwrw_review_class_t cls, bool unread,
                                         uint16_t pre_vbat_mv, uint8_t pre_pct,
                                         const char *time_label);

// 模拟设备重启：从模拟 NVS 保存的 ack_seq 重新恢复未读判定（验证「重启不再弹同一条」与正常提醒）。
void pwrw_sim_bridge_simulated_reboot(void);
uint32_t pwrw_sim_bridge_ack_seq_nvs(void);
uint32_t pwrw_sim_bridge_ack_nvs_write_count(void);
uint32_t pwrw_sim_bridge_refresh_req_count(void);

// 设置冻结的导出状态预设（场景截图用，停止时间推进；final_state 传 PWRW_EXPORT_ST_*）。
void pwrw_sim_bridge_set_export_preset(int st, uint32_t files_done, uint32_t files_total,
                                       uint32_t progress_pct);

// 配置交互点击「开始导出」时模拟实时导出的最终归宿（默认 PWRW_EXPORT_ST_DONE，可改 PARTIAL/ERROR）。
void pwrw_sim_bridge_set_export_live_outcome(int final_state, const char *failed_file,
                                             const char *fail_reason);

#ifdef __cplusplus
}
#endif
