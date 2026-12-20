// Beecord 2.16 小组件页（desk_widgets.h；W1 P3 T3.1）。
// 只显示已交付的吃药打卡通栏卡（不显示 W2/W3 占位），三种空态 + 下一项推算。
#pragma once

#include "lvgl.h"
#include "../../med/med_snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_widgets_create(lv_obj_t *page);
void desk_widgets_apply_theme(void);
void desk_widgets_render(const med_snapshot_t *snap);

#ifdef __cplusplus
}
#endif
