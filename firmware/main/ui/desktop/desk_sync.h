// Beecord 2.16 桌面同步页（desk_sync.h）：BLE 开关/60s 窗口/连接状态/当前文件
// 入队进度。沿用按需 BLE 语义（ux-desktop-2.16.md §4.4 与已确认原型 sync 场景）。
#pragma once

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_sync_create(lv_obj_t *page);
void desk_sync_apply_theme(void);
void desk_sync_render(const device_snapshot_t *snapshot);
void desk_sync_debug_click(void); // REPL/仿真调试：触发蓝牙开关按钮

#ifdef __cplusplus
}
#endif
