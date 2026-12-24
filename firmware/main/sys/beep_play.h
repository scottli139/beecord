// Beecord 提示音 ESP 侧播放（beep_play.h，M5.2）。
// 序列逻辑在 beep.c（宿主可测）；本模块只做正弦 PCM 合成 + ES8311 播放。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "beep.h"

// 播放事件提示音（同步阻塞；尊重 beep_is_enabled 开关）。
// 扬声器常驻句柄单例复用，每次 open/write/close（close 会关 PA）；多调用方互斥串行。
esp_err_t beep_play(beep_event_t evt);

// 自定义单音（REPL `beep t`）：声学特性刻画/音量听辨用，长期保留为调试手段。
// freq_hz 正弦频率，dur_ms 时长，vol 0~100 覆盖默认音量。
esp_err_t beep_play_tone(uint16_t freq_hz, uint16_t dur_ms, int vol);

// 是否有提示音正在播放或正在排队等待扬声器互斥锁（供空闲关麦避让共享 I2S 播放）。
bool beep_is_busy(void);

typedef struct {
    uint32_t create_calls;
    uint32_t open_calls;
    uint32_t open_failures;
    uint32_t play_errors;
    uint32_t players_active;
    bool cached;
} beep_play_diag_t;

void beep_play_get_diag(beep_play_diag_t *out);

#ifdef BEECORD_HAS_METRONOME
// ---- 连续 PCM 流会话（2.16 节拍器专用，5B 独立发声：不检查 beep_is_enabled） ----
// 线程与锁纪律：
// - 所有 esp_codec_dev_open/write/close/set_out_vol 与流 I2S 短超时写都只在持有 s_spk_mux 时执行，
//   因此 close 绝不与另一任务的 write 并发；s_spk_owner 标记当前扬声器归属，防跨会话误 close。
// - 流写每次 i2s_channel_write 超时仅 10ms，停止/抢占通常 <30ms 完成；on_closed 在释放 s_spk_mux 后回调。
// - 回调 can/stop_check/fill 绝不调用 med_service 或 LVGL，避免跨锁等待环。
#define BEEP_STREAM_CHUNK_SAMPLES 160u // 10 ms @ 16kHz 单声道

typedef struct {
    // 无锁/原子快读当前是否应停止：返回 0 继续；>0 返回 metronome_stop_reason_t 停止原因。
    // 在 s_spk_mux 内、每次 PCM 写前调用。
    int (*stop_check)(void *ctx);
    // 在 s_spk_mux 外填充至多 max_samples 个会后 PCM 样本（stream_pos 从 0 顺序递增），返回实际填充数。
    size_t (*fill)(uint32_t session_id, uint64_t stream_pos, size_t max_samples,
                   int16_t *out, void *ctx);
    // open 与音量设置成功后回调一次（释放 s_spk_mux 后），t_postlead0_us 为会后样本 p=0 预计 DAC 播出时刻。
    void (*on_opened)(uint32_t session_id, uint64_t t_postlead0_us, void *ctx);
    // 会话结束且扬声器 close 完成后回调恰好一次（释放 s_spk_mux 后）。
    // opened=false 且 err=ESP_OK 表示开前被停止水位取消；err!=ESP_OK 或 stop_reason=AUDIO_ERROR 表示音频故障。
    void (*on_closed)(uint32_t session_id, bool opened, int stop_reason, esp_err_t err,
                      void *ctx);
    void *ctx;
} beep_play_stream_cbs_t;

// 创建常驻流任务/队列/信号量（幂等）。任务优先级 4（介于 UI 3 与录音采集 5 之间），栈 4KB。
esp_err_t beep_play_stream_init(const beep_play_stream_cbs_t *cbs);
// 非阻塞投递新会话（内部分配单调 ticket）；0 已受理，<0 未受理（未计入活跃计数）。
esp_err_t beep_play_stream_start(int vol_pct, uint32_t session_id);
// 非阻塞幂等停止：把停止水位提升到当前最新 ticket（已排队未运行的旧 START 一并取消），并记录停止原因。
void beep_play_stream_request_stop(int stop_reason);
// 请求停止并有界等待所有已投递会话完成 close 与 on_closed；超时在 s_spk_mux 内强制 close 兜底。
esp_err_t beep_play_stream_stop_sync(int stop_reason, uint32_t timeout_ms);
// 运行中设置扬声器音量（仅当前持有者为流会话时生效）。
esp_err_t beep_play_stream_set_vol_pct(int vol_pct);
bool beep_play_stream_is_busy(void);
uint32_t beep_play_stream_get_active_count(void);
// 当前/最近一次流会话已写入的后会后（去前导静音）样本数，供实机背压速率核验。
uint32_t beep_play_stream_get_samples_written(void);
// 流任务历史最小栈余量（字节）；任务未创建返回 0。
uint32_t beep_play_stream_stack_hwm_bytes(void);
#endif

#ifdef __cplusplus
}
#endif
