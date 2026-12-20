// Beecord 2.16 桌面录音列表（desk_list.h）：只读文件列表（首版无播放/删除），
// 虚拟滚动复用行对象。布局依据 ux-desktop-2.16.md §4.3 与已确认原型 list 场景。
#pragma once

#include <stdint.h>

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_list_create(lv_obj_t *page);
void desk_list_apply_theme(void);
void desk_list_render(const device_snapshot_t *snapshot);
void desk_list_debug_scroll(int32_t y); // REPL/仿真调试：滚动到 Y 偏移

#ifdef __cplusplus
}
#endif
