// Beecord 2.16 小组件页（通用五槽贴纸卡列表；宏开时生产为 W1＋节拍器＋W2 电源＋汉诺塔，W3 不显示）。
#pragma once

#include <stdint.h>

#include "lvgl.h"
#include "../../med/med_snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_widgets_create(lv_obj_t *page);
void desk_widgets_apply_theme(void);
void desk_widgets_render(const med_snapshot_t *snap);

#ifndef ESP_PLATFORM
// 仿真专用测试注入口（不进目标固件编译与链接符号表）：在 W1 与汉诺塔之间插入 0..2 张模拟工具卡
// （列表池共 4 槽：W1＋最多 2 张模拟工具＋汉诺塔），验证“工具在前、娱乐在后”与 ≥3 张纵向滚动列表机制。
void desk_widgets_sim_set_mock_tools(uint8_t count);
uint8_t desk_widgets_sim_card_count(void);
lv_obj_t *desk_widgets_sim_card_obj(uint8_t slot);
lv_obj_t *desk_widgets_sim_list_obj(void);
uint8_t desk_widgets_sim_foot_inner_visible(void);
int desk_widgets_sim_hanoi_slot(void); // 无汉诺塔卡时返回 -1
int desk_widgets_sim_metronome_slot(void);
int desk_widgets_sim_pwr_slot(void);
lv_obj_t *desk_widgets_sim_card_pill_label(uint8_t slot);
lv_obj_t *desk_widgets_sim_card_big_label(uint8_t slot);
lv_obj_t *desk_widgets_sim_card_desc_label(uint8_t slot);
lv_obj_t *desk_widgets_sim_card_visual_obj(uint8_t slot);
#endif

#ifdef __cplusplus
}
#endif
