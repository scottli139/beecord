// Beecord 2.16 吃药打卡页与提醒层（desk_med.h；W1 P3 T3.2/T3.3）。
// 页面：页头（返回小组件）+ 可滚动内容；提醒层：挂 layer_top，z 序低于系统/OTA 浮层。
// 所有数据来自 med 独立快照；动作仅投递 med_service_post_action，不直接改业务状态。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_model.h"
#include "lvgl.h"
#include "../../med/med_snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DESK_MED_VIEW_MAIN 0u
#define DESK_MED_VIEW_ITEMS 1u
#define DESK_MED_VIEW_AMEND 2u

void desk_med_page_create(lv_obj_t *page);
void desk_med_apply_theme(void);
void desk_med_render(const med_snapshot_t *snap);
void desk_med_overlay_create(void);
void desk_med_overlay_render(const med_snapshot_t *snap, const device_snapshot_t *main_snap);
bool desk_med_overlay_is_visible(void);

// 调试/仿真：直接切换吃药打卡页内部视图（items/amend）
void desk_med_debug_view(uint8_t view, uint8_t slot, uint8_t item, uint8_t amend_mode);
void desk_med_debug_reset(void);

// ---------- 共享查询（小组件页/提醒层复用原型口径） ----------
bool desk_med_time_ok(const med_snapshot_t *snap);
bool desk_med_slot_visible(const med_snapshot_slot_t *slot);
void desk_med_slot_badge(const med_snapshot_slot_t *slot, char *label, size_t label_cap,
                         const char **tone);
bool desk_med_next_occurrence(const med_snapshot_t *snap, char *buf, size_t cap);
int desk_med_prompt_slot(const med_snapshot_t *snap);
uint8_t desk_med_handled_slots(const med_snapshot_t *snap, uint8_t *visible_out,
                               uint8_t *missed_out);

#ifdef __cplusplus
}
#endif
