// Beecord 2.16 机械风节拍器纯逻辑模型（W5）。硬件无关、零动态分配、不依赖 LVGL／ESP 头。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define METRONOME_BPM_MIN 40u
#define METRONOME_BPM_MAX 208u
#define METRONOME_BPM_DEFAULT 120u
#define METRONOME_BEATS_DEFAULT 4u
#define METRONOME_VOL_DEFAULT 1u
#define METRONOME_VOL_LOW 0u
#define METRONOME_VOL_MID 1u
#define METRONOME_VOL_HIGH 2u
#define METRONOME_VOL_COUNT 3u

#define METRONOME_SCALE_COUNT 39u
#define METRONOME_AMPL_DEG 22.0f
#define METRONOME_PLATE_TOP 4.0f
#define METRONOME_SCALE_Y0 9.0f
#define METRONOME_SCALE_Y1 103.0f
#define METRONOME_PIVOT_X 72.0f
#define METRONOME_PIVOT_Y 134.0f
#define METRONOME_ROD_LEN 126.0f

// 单个 u32 NVS 配置字格式：高 16 位 magic，bit0..7 bpm，bit8..11 拍数，
// bit12 accent_first，bit13..14 vol（0=低 1=中 2=高）。
#define METRONOME_CFG_MAGIC 0x4D54u

typedef enum {
    METRONOME_STATE_STOPPED = 0,
    METRONOME_STATE_RUNNING = 1,
} metronome_state_t;

typedef enum {
    METRONOME_STOP_NONE = 0,
    METRONOME_STOP_USER = 1,
    METRONOME_STOP_RECORDING = 2,
    METRONOME_STOP_MED_REMINDER = 3,
    METRONOME_STOP_OVERLAY = 4,
    METRONOME_STOP_SCREEN_OFF = 5,
    METRONOME_STOP_LEAVE_PAGE = 6,
    METRONOME_STOP_BEEP_PREEMPT = 7,
    METRONOME_STOP_AUDIO_ERROR = 8,
} metronome_stop_reason_t;

typedef enum {
    METRONOME_START_OK = 0,
    METRONOME_START_BLOCKED_REC = 1,
    METRONOME_START_AUDIO_ERROR = 2,
    METRONOME_START_BLOCKED_SCREEN = 3,
} metronome_start_result_t;

typedef struct {
    uint16_t bpm;
    uint8_t beats_per_bar;
    uint8_t accent_first;
    uint8_t vol;
    uint8_t state;
    uint8_t stop_reason;
    uint8_t audio_error;
} metronome_model_t;

void metronome_model_init(metronome_model_t *m);

uint16_t metronome_model_clamp_bpm(int32_t bpm);
bool metronome_model_set_bpm(metronome_model_t *m, int32_t bpm); // 返回数值是否变化（夹紧到 40..208）
bool metronome_model_adjust_bpm(metronome_model_t *m, int32_t delta);
bool metronome_model_set_meter_button(metronome_model_t *m, uint8_t lever); // 0=无铃；2/3/4/6 拍
bool metronome_model_set_meter(metronome_model_t *m, uint8_t beats_per_bar, bool accent_first);
void metronome_model_cycle_vol(metronome_model_t *m); // 中→高→低→中（(vol+1)%3）
uint8_t metronome_model_vol_to_codec_vol(uint8_t vol_level); // 低/中/高 -> ES8311 out_vol 0..100
const char *metronome_model_vol_label(uint8_t vol_level);

metronome_start_result_t metronome_model_start(metronome_model_t *m, bool rec_busy);
void metronome_model_stop(metronome_model_t *m, metronome_stop_reason_t reason);

const char *metronome_model_tempo_term(uint16_t bpm);

uint16_t metronome_scale_bpm(uint32_t index); // 越界夹紧到 0..38
float metronome_scale_pos_index(uint16_t bpm); // 39 档分段线性插值索引 u ∈ [0,38]
float metronome_scale_window_y(uint16_t bpm);  // 窗内滑块中心纵坐标 winY（摆锤静止 θ=0）
uint16_t metronome_scale_bpm_from_index(float index);
uint16_t metronome_bpm_from_window_y(float win_y); // 逆映射四舍五入整数 BPM 并夹紧

float metronome_pendulum_angle_deg(float phase_beats);
uint8_t metronome_bar_beat_offset(uint64_t next_beat_floor, uint8_t beats_per_bar);
uint8_t metronome_beat_index_at_phase(float phase_beats, uint8_t bar_beat_offset,
                                      uint8_t beats_per_bar);

uint32_t metronome_model_pack_config(const metronome_model_t *m);
bool metronome_model_apply_config_u32(metronome_model_t *m, uint32_t word);

#ifdef __cplusplus
}
#endif
