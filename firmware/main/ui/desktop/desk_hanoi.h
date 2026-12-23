// Beecord 2.16 汉诺塔小游戏（仅 2.16 桌面与桌面 sim 编译）。
// 纯触控两拍点柱、RAM 棋局跨页保留、撤销上限 128、无游戏提示音、不豁免自动熄屏；
// 通关特效为静音限时表现层（对象池预建、单例定时器平时暂停、离开页/换肤/浮层/熄屏立即中止）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desk_wcard.h"
#include "lvgl.h"
#include "../../hanoi/hanoi_model.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_hanoi_create(lv_obj_t *page);
void desk_hanoi_apply_theme(void);
void desk_hanoi_render(void);

// 供小组件列表填充汉诺塔入口贴纸卡模型（调用方缓冲不小于对应尺寸）。
void desk_hanoi_fill_wcard_model(wcard_model_t *m, char *state, size_t state_cap,
                                 char *sub, size_t sub_cap,
                                 char *pill, size_t pill_cap,
                                 char *desc, size_t desc_cap);
uint32_t desk_hanoi_card_sig(void);

#if defined(BEECORD_UI_INJECT) && defined(ESP_PLATFORM)
// L4 实机只读诊断（仅 BEECORD_UI_INJECT 构建编入）：16 个 int32 槽见 .c 注释
void desk_hanoi_debug_state(int32_t *out, size_t n);
#endif

#ifndef ESP_PLATFORM
// 仿真测试只读查询与预设辅助（不进目标固件编译与符号表）
const hanoi_model_t *desk_hanoi_sim_model(void);
int desk_hanoi_sim_selected(void);
bool desk_hanoi_sim_confirm_reset(void);
uint8_t desk_hanoi_sim_notice(void);
bool desk_hanoi_sim_fx_active(void);
bool desk_hanoi_sim_fx_timer_paused(void);
lv_obj_t *desk_hanoi_sim_fx_layer(void);
lv_obj_t *desk_hanoi_sim_fly_crown(void);
lv_obj_t *desk_hanoi_sim_win_crown(void);
lv_obj_t *desk_hanoi_sim_confetti(uint8_t index);
lv_obj_t *desk_hanoi_sim_peg_obj(uint8_t peg);
lv_obj_t *desk_hanoi_sim_undo_btn(void);
lv_obj_t *desk_hanoi_sim_reset_btn(void);
lv_obj_t *desk_hanoi_sim_diff_btn(uint8_t index);
lv_obj_t *desk_hanoi_sim_back_btn(void);
lv_obj_t *desk_hanoi_sim_reccap_btn(void);
lv_obj_t *desk_hanoi_sim_fb_label(void);
lv_obj_t *desk_hanoi_sim_board_obj(void);
void desk_hanoi_sim_preset(uint8_t n, uint16_t moves);
void desk_hanoi_sim_preset_near_win(bool perfect);
void desk_hanoi_sim_set_ui(int8_t selected, uint8_t notice, bool confirm_reset);
void desk_hanoi_sim_tap_peg(uint8_t peg);
void desk_hanoi_sim_undo(void);
void desk_hanoi_sim_reset_action(void);
void desk_hanoi_sim_diff_action(uint8_t n);
#endif

#ifdef __cplusplus
}
#endif
