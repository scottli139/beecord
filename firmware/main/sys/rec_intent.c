#include "rec_intent.h"

#include <string.h>

static uint32_t next_token(rec_intent_t *s)
{
    s->token++;
    if (s->token == 0u) {
        s->token = 1u;
    }
    return s->token;
}

void rec_intent_init(rec_intent_t *s)
{
    if (s != NULL) {
        memset(s, 0, sizeof(*s));
        s->state = REC_INTENT_IDLE;
    }
}

uint8_t rec_intent_user_toggle(rec_intent_t *s, bool recorder_idle, bool sound_enabled,
                               int64_t now_ms, uint32_t *out_token)
{
    if (out_token != NULL) {
        *out_token = 0u;
    }
    if (s == NULL) {
        return REC_INTENT_ACT_NONE;
    }

    // 与底层真实状态双向对齐（仅在边界状态不一致时）：
    // 1) 外部停止（低电自动停／存储满错误等）使底层已回空闲 → 状态机进 IDLE 冷却；
    // 2) 外部／恢复直接启动的录音使底层已在录而内部仍为 IDLE → 对齐为 ACTIVE，确保本次按键执行停止。
    if (recorder_idle && s->state == REC_INTENT_ACTIVE) {
        s->state = REC_INTENT_IDLE;
        s->last_stop_ms = now_ms;
    } else if (!recorder_idle && s->state == REC_INTENT_IDLE) {
        s->state = REC_INTENT_ACTIVE;
    }

    switch (s->state) {
    case REC_INTENT_IDLE: {
        const int64_t since_stop = now_ms - s->last_stop_ms;
        if (s->last_stop_ms > 0 && since_stop >= 0 && since_stop < REC_INTENT_STOP_COOLDOWN_MS) {
            return REC_INTENT_ACT_NONE;
        }
        const uint32_t token = next_token(s);
        if (sound_enabled) {
            s->state = REC_INTENT_CUE_WAIT;
            s->cue_start_ms = now_ms;
            if (out_token != NULL) {
                *out_token = token;
            }
            return REC_INTENT_ACT_PLAY_START_CUE;
        }
        s->state = REC_INTENT_ACTIVE;
        return REC_INTENT_ACT_START_REC;
    }
    case REC_INTENT_CUE_WAIT:
        // 提示音播放期间再按（取消）或超过窗口仍无回调（异常兜底）处理一致：
        // 作废当前 token 并进入停止冷却，后续迟到的 cue_done 因 token 不匹配被忽略
        s->state = REC_INTENT_IDLE;
        s->last_stop_ms = now_ms;
        (void)next_token(s);
        return REC_INTENT_ACT_NONE;
    case REC_INTENT_ACTIVE:
        if (recorder_idle) {
            s->state = REC_INTENT_IDLE;
            s->last_stop_ms = now_ms;
            return REC_INTENT_ACT_NONE;
        }
        s->state = REC_INTENT_STOPPING;
        return REC_INTENT_ACT_STOP_REC;
    case REC_INTENT_STOPPING:
    default:
        return REC_INTENT_ACT_NONE;
    }
}

uint8_t rec_intent_cue_done(rec_intent_t *s, uint32_t token, bool recorder_idle)
{
    if (s == NULL || token == 0u || s->state != REC_INTENT_CUE_WAIT || token != s->token) {
        return REC_INTENT_ACT_NONE;
    }
    if (recorder_idle) {
        s->state = REC_INTENT_ACTIVE;
        return REC_INTENT_ACT_START_REC;
    }
    s->state = REC_INTENT_IDLE;
    s->last_stop_ms = 0;
    return REC_INTENT_ACT_NONE;
}

void rec_intent_note_started(rec_intent_t *s, bool ok, int64_t now_ms)
{
    if (s == NULL) {
        return;
    }
    if (ok) {
        s->state = REC_INTENT_ACTIVE;
    } else {
        s->state = REC_INTENT_IDLE;
        s->last_stop_ms = now_ms;
    }
}

void rec_intent_note_stopped(rec_intent_t *s, int64_t now_ms)
{
    if (s == NULL) {
        return;
    }
    s->state = REC_INTENT_IDLE;
    s->last_stop_ms = now_ms;
}
