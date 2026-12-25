// Beecord 2.16 桌面设置与关于页（desk_settings.h）。
// 设置：外观（P3 二级页）/熄屏/质量/提示音/蓝牙模式/手动格式化入口/对时状态/关于（ux-desktop §4.5）。
// 关于：目标板型/显示/固件版本/硬件信息（无真实数据项不得伪造）。
#pragma once

#include <stdint.h>

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_settings_create(lv_obj_t *page);
void desk_settings_apply_theme(void);
void desk_settings_render(const device_snapshot_t *snapshot);
void desk_settings_debug_click(uint16_t index); // REPL/仿真调试：触发设置行点击

#ifndef ESP_PLATFORM
lv_obj_t *desk_settings_sim_diag_row_obj(void); // W2「诊断与导出」行对象（宏关时 NULL）
#endif

void desk_about_create(lv_obj_t *page);
void desk_about_apply_theme(void);
void desk_about_render(const device_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif
