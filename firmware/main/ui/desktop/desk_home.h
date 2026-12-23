// Beecord 2.16 桌面主页（desk_home.h）：H1 时钟、录音主按钮（含电平微柱）、存储/待同步状态卡、
// 最近录音。布局依据 ux-desktop-2.16.md §4.8 与已确认原型 home 场景。
#pragma once

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_home_create(lv_obj_t *page);
void desk_home_apply_theme(void);
void desk_home_render(const device_snapshot_t *snapshot);
void desk_home_set_power(uint8_t pct, bool charging); // pct=0xFF 未知

#ifndef ESP_PLATFORM
// 仿真断言用只读访问器（不进目标固件符号表）
lv_obj_t *desk_home_sim_record_btn(void);
lv_obj_t *desk_home_sim_record_title_label(void);
lv_obj_t *desk_home_sim_meter_obj(void);
lv_obj_t *desk_home_sim_meter_bar(uint8_t index);
lv_obj_t *desk_home_sim_storage_bar_track(void);
lv_obj_t *desk_home_sim_storage_value_label(void);
lv_obj_t *desk_home_sim_recent_obj(void);
#endif

#ifdef __cplusplus
}
#endif
