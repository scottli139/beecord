// Beecord 2.16 桌面主页（desk_home.h）：时钟、录音主按钮、存储/待同步状态卡、
// 最近录音。布局依据 ux-desktop-2.16.md §4.1 与已确认原型 home 场景。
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

#ifdef __cplusplus
}
#endif
