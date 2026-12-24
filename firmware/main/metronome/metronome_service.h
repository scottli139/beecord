// Beecord 2.16 节拍器服务状态机（硬件无关纯 C）：录音硬互斥、会话代数防串扰、
// 参数持久化合并写（仅停止/离页写一次、失败保留 RAM 下次重试、不弹 toast）、PCM 填充与视觉相位。
// 调用方负责外部串行化（目标侧由 metronome_runtime 互斥锁保护；阻塞等待扬声器关闭由 runtime 在锁外执行）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metronome_model.h"
#include "metronome_seq.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *ctx;
    // 录音侧占用（录音中/暂停中/CUE_WAIT/起录 guard）：true 时禁止启动并立即停流。
    bool (*rec_busy)(void *ctx);
    // 非阻塞请求启动一路会话（session_id 为单调递增代数），0 已受理，<0 立即失败。
    int (*stream_start)(uint8_t vol_level, uint32_t session_id, void *ctx);
    // 非阻塞幂等请求停止当前活动会话（stop_reason 为 metronome_stop_reason_t 值）。
    void (*stream_request_stop)(uint8_t stop_reason, void *ctx);
    // 尽力调整运行中扬声器音量（不阻塞长路径），0 成功 <0 失败（失败不打断节拍器）。
    int (*stream_set_vol)(uint8_t vol_level, void *ctx);
    // 持久化读写单个 u32：load 0 读到 / <0 无键或错误；save 0 成功 / <0 失败。
    int (*store_load_u32)(uint32_t *out, void *ctx);
    int (*store_save_u32)(uint32_t word, void *ctx);
    // 可选附加启动阻断检查（在 rec_busy 之后查）：返回 0 允许，否则为 metronome_stop_reason_t 原因码
    // （RECORDING 映射为 START_BLOCKED_REC，其余非 0 原因如 SCREEN_OFF 映射为 START_BLOCKED_SCREEN）。
    int (*start_block_reason)(void *ctx);
} metronome_service_hooks_t;

typedef struct {
    metronome_model_t model;
    metronome_seq_t seq;
    metronome_service_hooks_t hooks;

    bool cfg_dirty;
    bool need_flush_on_close; // 本次运行停止后由 on_closed（流任务）合并写一次 NVS

    uint32_t cur_gen;      // 当前模型代数（每次 start 递增，永不为 0）
    uint32_t live_gen;     // 音频后端仍持有未回调 on_closed 的代数（0=无）
    uint64_t t_postlead0_us; // 会后样本 p=0 在 DAC 播出的单调时钟锚点（微秒）
    bool anchor_valid;

    uint32_t stat_start_calls;   // 模型层受理的启动次数
    uint32_t stat_blocked_rec;   // 因录音占用拒绝启动次数
    uint32_t stat_store_saves;   // 实际发起 store_save_u32 的次数（测试合并写断言用）
} metronome_service_t;

void metronome_service_init(metronome_service_t *s, const metronome_service_hooks_t *hooks);

metronome_start_result_t metronome_service_start(metronome_service_t *s);
void metronome_service_stop(metronome_service_t *s, metronome_stop_reason_t reason);
void metronome_service_flush_on_leave(metronome_service_t *s);

bool metronome_service_set_bpm(metronome_service_t *s, int32_t bpm);
bool metronome_service_adjust_bpm(metronome_service_t *s, int32_t delta);
bool metronome_service_set_meter_button(metronome_service_t *s, uint8_t lever);
void metronome_service_cycle_vol(metronome_service_t *s);

bool metronome_service_is_running(const metronome_service_t *s);
uint32_t metronome_service_cur_gen(const metronome_service_t *s);

// 音频后端回调（由 metronome_runtime 在互斥锁内转调；只改纯内存状态，不做阻塞 I/O）。
void metronome_service_on_stream_opened(metronome_service_t *s, uint32_t session_id,
                                        uint64_t t_postlead0_us);
void metronome_service_on_stream_closed(metronome_service_t *s, uint32_t session_id,
                                        bool opened, int stop_reason, int stream_err);
// can_write 原子判据的纯逻辑版（录音占用一旦置位立即拒绝）。
bool metronome_service_can_write(const metronome_service_t *s);

// 流任务 fill 回调：从会后 p=0 连续填充 PCM 样本（仅运行中会话有效；非运行填静音）。
size_t metronome_service_render_pcm(metronome_service_t *s, uint32_t session_id,
                                    uint64_t stream_pos, size_t max_samples, int16_t *out);

// 视觉快照：now_us 为与 t_postlead0_us 同一时钟域的当前微秒时间。
// 返回当前是否处于 RUNNING；输出连续摆相位 phase_beats、当前拍序号 beat_index、摆角 angle_deg。
bool metronome_service_get_visual(const metronome_service_t *s, uint64_t now_us,
                                  float *out_phase_beats, uint8_t *out_beat_index,
                                  float *out_angle_deg);

#ifdef __cplusplus
}
#endif
