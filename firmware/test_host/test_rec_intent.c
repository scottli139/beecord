#include <stdint.h>

#include "../main/sys/rec_intent.h"
#include "test.h"

static void test_normal_cue_then_start_and_stop(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    uint32_t token = 0;
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 1000, &token),
                 REC_INTENT_ACT_PLAY_START_CUE);
    CHECK(s.state == REC_INTENT_CUE_WAIT);
    CHECK(token != 0u);
    // 提示音尚未播完前底层仍未起录
    CHECK_EQ_INT(rec_intent_cue_done(&s, token, true), REC_INTENT_ACT_START_REC);
    CHECK(s.state == REC_INTENT_ACTIVE);
    rec_intent_note_started(&s, true, 2000);
    CHECK(s.state == REC_INTENT_ACTIVE);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, false, true, 8000, &token), REC_INTENT_ACT_STOP_REC);
    CHECK(s.state == REC_INTENT_STOPPING);
    rec_intent_note_stopped(&s, 8200);
    CHECK(s.state == REC_INTENT_IDLE);
}

static void test_stop_idempotent_and_cooldown_blocks_makeup_presses(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    s.state = REC_INTENT_ACTIVE;
    uint32_t token = 0;
    // 实测复现：31.134s 第一次按停止，33.594s 补按一次
    CHECK_EQ_INT(rec_intent_user_toggle(&s, false, true, 31134, &token), REC_INTENT_ACT_STOP_REC);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, false, true, 32000, &token), REC_INTENT_ACT_NONE);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 33300, &token), REC_INTENT_ACT_NONE);
    rec_intent_note_stopped(&s, 33474);
    // 停止完成后 1.5s 冷却期内的补按全部忽略，绝不重开
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 33594, &token), REC_INTENT_ACT_NONE);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 34000, &token), REC_INTENT_ACT_NONE);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 34900, &token), REC_INTENT_ACT_NONE);
    // 冷却期过后用户明确想再录一段可正常开始
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 35000, &token),
                 REC_INTENT_ACT_PLAY_START_CUE);
    CHECK(s.state == REC_INTENT_CUE_WAIT);
}

static void test_cancel_during_start_cue_invalidates_late_token(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    uint32_t token = 0;
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 1000, &token),
                 REC_INTENT_ACT_PLAY_START_CUE);
    const uint32_t old_token = token;
    // 开录提示音播放期间用户反悔再按 → 取消本次开录，回 IDLE
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 1400, &token), REC_INTENT_ACT_NONE);
    CHECK(s.state == REC_INTENT_IDLE);
    // 迟到的旧 token 提示音完成回调绝不触发启动
    CHECK_EQ_INT(rec_intent_cue_done(&s, old_token, true), REC_INTENT_ACT_NONE);
    CHECK(s.state == REC_INTENT_IDLE);
}

static void test_muted_direct_start_and_cue_timeout_guard(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    uint32_t token = 0;
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, false, 1000, &token), REC_INTENT_ACT_START_REC);
    CHECK(s.state == REC_INTENT_ACTIVE);

    rec_intent_init(&s);
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 1000, &token),
                 REC_INTENT_ACT_PLAY_START_CUE);
    const uint32_t t1 = token;
    // 超过 4s 未收到提示音完成回调（异常丢失）→ 再按时按超时清理回 IDLE，不被旧回调误开
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 5200, &token), REC_INTENT_ACT_NONE);
    CHECK(s.state == REC_INTENT_IDLE);
    CHECK_EQ_INT(rec_intent_cue_done(&s, t1, true), REC_INTENT_ACT_NONE);
}

static void test_external_stop_and_start_failure_resync(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    s.state = REC_INTENT_ACTIVE;
    // 外部低电/错误已把 recorder 停成 IDLE，状态机自动对齐为停止冷却
    uint32_t token = 0;
    CHECK_EQ_INT(rec_intent_user_toggle(&s, true, true, 5000, &token), REC_INTENT_ACT_NONE);
    CHECK(s.state == REC_INTENT_IDLE);
    // 起录失败回 IDLE
    rec_intent_note_started(&s, false, 8000);
    CHECK(s.state == REC_INTENT_IDLE);
    // 过期 token 与非 CUE_WAIT 状态的 cue_done 一律忽略
    CHECK_EQ_INT(rec_intent_cue_done(&s, 999, true), REC_INTENT_ACT_NONE);
    rec_intent_note_stopped(NULL, 0);
    rec_intent_init(NULL);
}

static void test_external_recording_syncs_to_stop_on_toggle(void)
{
    rec_intent_t s;
    rec_intent_init(&s);
    // 模拟仿真场景或直接恢复：底层已在录音但状态机初值为 IDLE，按一下应停止而非再次起录
    uint32_t token = 0;
    CHECK_EQ_INT(rec_intent_user_toggle(&s, false, true, 1000, &token), REC_INTENT_ACT_STOP_REC);
    CHECK(s.state == REC_INTENT_STOPPING);
    rec_intent_note_stopped(&s, 1200);
    CHECK(s.state == REC_INTENT_IDLE);
}

int main(void)
{
    RUN_TEST(test_normal_cue_then_start_and_stop);
    RUN_TEST(test_stop_idempotent_and_cooldown_blocks_makeup_presses);
    RUN_TEST(test_cancel_during_start_cue_invalidates_late_token);
    RUN_TEST(test_muted_direct_start_and_cue_timeout_guard);
    RUN_TEST(test_external_stop_and_start_failure_resync);
    RUN_TEST(test_external_recording_syncs_to_stop_on_toggle);
    return test_report();
}
