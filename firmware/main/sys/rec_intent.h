// Beecord 录音启停意图状态机（rec_intent.h）。硬件无关纯逻辑，宿主可测。
// 解决“停止用相对 TOGGLE + 同步提示音阻塞队列”导致的补按重开问题：
//   - 用户停止意图幂等去重：STOPPING 期间重复 toggle 一律忽略；
//   - 停止完成后设冷却窗口：拦截因反馈延迟产生的补按，防止停完被旧补按重开；
//   - 开录提示音阶段不立即起录，持 token 等 cue_done；期间再按或超时取消则作废旧 token，
//     迟到的 cue_done 绝不触发启动。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    REC_INTENT_IDLE = 0,
    REC_INTENT_CUE_WAIT,
    REC_INTENT_ACTIVE,
    REC_INTENT_STOPPING,
} rec_intent_state_t;

enum {
    REC_INTENT_ACT_NONE = 0,
    REC_INTENT_ACT_PLAY_START_CUE = 1u << 0,
    REC_INTENT_ACT_START_REC = 1u << 1,
    REC_INTENT_ACT_STOP_REC = 1u << 2,
};

#define REC_INTENT_STOP_COOLDOWN_MS 1500LL
#define REC_INTENT_CUE_TIMEOUT_MS 4000LL

typedef struct {
    rec_intent_state_t state;
    uint32_t token;
    int64_t last_stop_ms;
    int64_t cue_start_ms;
} rec_intent_t;

void rec_intent_init(rec_intent_t *s);

uint8_t rec_intent_user_toggle(rec_intent_t *s, bool recorder_idle, bool sound_enabled,
                               int64_t now_ms, uint32_t *out_token);
uint8_t rec_intent_cue_done(rec_intent_t *s, uint32_t token, bool recorder_idle);
void rec_intent_note_started(rec_intent_t *s, bool ok, int64_t now_ms);
void rec_intent_note_stopped(rec_intent_t *s, int64_t now_ms);

#ifdef __cplusplus
}
#endif
