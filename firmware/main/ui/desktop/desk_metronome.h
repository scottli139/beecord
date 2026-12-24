// Beecord 2.16 W5 机械风节拍器详情页与入口贴纸卡模型（仅 2.16 与桌面 sim 编译）。
// 页面生命周期内只创建一次全部 LVGL 对象；步进定时器单例常驻、平时 paused；
// 录音硬互斥、5B 独立发声、方案 A 运行临时保亮与手动 PWR 熄屏即停、离页即停。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desk_wcard.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_metronome_create(lv_obj_t *page);
void desk_metronome_apply_theme(void);
void desk_metronome_render(void); // 100ms 模型泵驱动（离页/浮层/录音/熄屏守卫与卡面无关页头刷新）

void desk_metronome_fill_wcard_model(wcard_model_t *m, char *state, size_t state_cap,
                                     char *sub, size_t sub_cap,
                                     char *pill, size_t pill_cap,
                                     char *desc, size_t desc_cap);
uint32_t desk_metronome_card_sig(void);

#ifndef ESP_PLATFORM
// 仿真只读观测与预设辅助（不进目标固件符号表）
lv_obj_t *desk_metronome_sim_fb_label(void);
lv_obj_t *desk_metronome_sim_fb_box(void);
lv_obj_t *desk_metronome_sim_crown_btn(void);
lv_obj_t *desk_metronome_sim_crown_cap(void);
lv_obj_t *desk_metronome_sim_crown_label(void);
lv_obj_t *desk_metronome_sim_window_obj(void);
lv_obj_t *desk_metronome_sim_bpm_btn(uint8_t index);   // 0:-10 1:-1 2:+1 3:+10
lv_obj_t *desk_metronome_sim_meter_btn(uint8_t index); // 0:无铃 1:2拍 2:3拍 3:4拍 4:6拍
lv_obj_t *desk_metronome_sim_vol_btn(void);
lv_obj_t *desk_metronome_sim_back_btn(void);
lv_obj_t *desk_metronome_sim_rec_btn(void);
lv_obj_t *desk_metronome_sim_weight_obj(void);
lv_obj_t *desk_metronome_sim_dot_obj(uint8_t index);
lv_obj_t *desk_metronome_sim_rod_obj(void);
int32_t desk_metronome_sim_rod_end_x(void);
lv_obj_t *desk_metronome_sim_bpm_label(void);
lv_obj_t *desk_metronome_sim_bell_obj(void);
bool desk_metronome_sim_step_timer_paused(void);
uint32_t desk_metronome_sim_step_calls(void);
void desk_metronome_sim_set_params(uint16_t bpm, uint8_t bar, uint8_t accent_first,
                                  uint8_t vol);
void desk_metronome_sim_set_running(bool running, float frozen_phase, bool freeze_phase);
void desk_metronome_sim_stop_immediate(void);
#endif

#ifdef __cplusplus
}
#endif
