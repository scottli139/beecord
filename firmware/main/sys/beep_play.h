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

#ifdef __cplusplus
}
#endif
