// Beecord 2.16 节拍器样本游标音序器与机械音色预合成 PCM（硬件无关纯 C、零动态分配）。
// 时基唯一来源：16 kHz 单声道样本序号。摆相位 φ 以拍为单位，每个整数 k 对应一次发声换向极位。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metronome_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define METRONOME_SAMPLE_RATE 16000u
#define METRONOME_TICK_SAMPLES 320u   // 20 ms 普通拍“哒”
#define METRONOME_BELL_SAMPLES 1280u  // 80 ms 首拍黄铜铃“铛”
#define METRONOME_NUM_SAMPLES (METRONOME_SAMPLE_RATE * 60u) // 每分钟样本数（960000）
#define METRONOME_LEAD_IN_MS 100u
#define METRONOME_LEAD_IN_SAMPLES (METRONOME_SAMPLE_RATE * METRONOME_LEAD_IN_MS / 1000u)
// BSP I2S_CHANNEL_DEFAULT_CONFIG：dma_desc_num=6、dma_frame_num=240、MONO 单槽 2 字节/样本。
// DMA 首轮 6 个描述符环形缓冲跨度 = 6*240 = 1440 样本 = 90 ms。
#define METRONOME_DMA_RING_SAMPLES 1440u
#define METRONOME_DMA_RING_MS 90u

#define METRONOME_SEQ_RING_CAP 64u

typedef struct {
    uint64_t start_pos;  // 第 k 拍在会后 PCM 流中的起始样本位置 S_k
    uint64_t beat_no;    // k（φ=k 时的 floor(phaseBeats)）
    uint32_t period_len; // 本拍到下一拍的样本间隔 L_k
    uint8_t bar;         // 本拍起生效的每小节拍数
    uint8_t offset;      // 本拍起生效的 bar_beat_offset
} metronome_seq_beat_t;

typedef struct {
    uint32_t bpm;
    uint32_t pending_bpm; // 0=无；非 0 在下一未排拍边界生效
    uint8_t beats_per_bar;
    uint8_t accent_first;
    uint8_t bar_beat_offset;
    uint8_t has_pending_meter;
    uint8_t pending_bar;
    uint8_t pending_accent;

    uint64_t cursor;        // 下一个待生成的会后样本位置 p
    uint64_t next_beat_pos; // 下一拍发声位置 S_j
    uint64_t next_beat_no;  // 下一拍的全局拍序号 j
    uint32_t period_rem;    // 分数样本余数累加器（< bpm）

    const int16_t *active_pcm; // 当前正在输出的 click/bell PCM（各拍间隔远大于音色长度，互不重叠）
    uint32_t active_len;
    uint64_t active_start;

    uint64_t clicks_total; // 已触发的普通“哒”次数（自 init 起累计）
    uint64_t bells_total;  // 已触发的首拍“铛”次数（自 init 起累计）

    metronome_seq_beat_t ring[METRONOME_SEQ_RING_CAP];
    uint32_t ring_count;
    uint32_t ring_head; // 下一次写入槽（ring_count == CAP 时同时是最老槽）
} metronome_seq_t;

// 预合成两段 PCM 到静态数组（幂等，启动时调用一次；此后流循环只做查表拷贝）。
void metronome_pcm_init(void);
const int16_t *metronome_pcm_tick(size_t *out_len);
const int16_t *metronome_pcm_bell(size_t *out_len);

void metronome_seq_init(metronome_seq_t *s, uint16_t bpm, uint8_t beats_per_bar,
                        uint8_t accent_first);
void metronome_seq_set_bpm(metronome_seq_t *s, uint16_t bpm);
void metronome_seq_set_meter(metronome_seq_t *s, uint8_t beats_per_bar, uint8_t accent_first);
size_t metronome_seq_pull(metronome_seq_t *s, int16_t *out, size_t count);

// 由可闻样本游标（会后 p=0 起算的已播出样本数，须 >=0）求连续相位 φ 与当前拍序号。
float metronome_seq_phase_at(const metronome_seq_t *s, uint64_t audible_sample,
                             uint8_t *out_beat_index);

#ifdef __cplusplus
}
#endif
