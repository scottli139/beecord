#include "test.h"

#include <string.h>

#include "lpm_policy.h"

static lpm_policy_in_t base_in(uint64_t now_ms)
{
    lpm_policy_in_t in;
    memset(&in, 0, sizeof(in));
    in.now_ms = now_ms;
    in.recorder_idle = true;
    return in;
}

static void test_mode_and_cap_mask_presets(void)
{
    lpm_policy_t s;
    // P0 骨架能力掩码为 0：任何 mode 都压成 0（纯观测）
    lpm_policy_init(&s, 0, 0);
    CHECK_EQ_INT(s.mask, 0);
    CHECK(lpm_policy_set_mode(&s, 1, 0));
    CHECK_EQ_INT(s.mask, 0);
    CHECK(lpm_policy_set_mode(&s, 2, 0));
    CHECK_EQ_INT(s.mask, 0);
    CHECK(!lpm_policy_set_mode(&s, 3, 0));

    // P1a 能力仅 bit0：mode 1 自动裁剪为 bit0
    CHECK(lpm_policy_set_mode(&s, 1, LPM_MASK_LVGL_PAUSE));
    CHECK_EQ_INT(s.mask, LPM_MASK_LVGL_PAUSE);

    // P1b 全能力：mode 0/1/2 预设与自定义掩码裁剪
    CHECK(lpm_policy_set_mode(&s, 1, LPM_MASK_P1));
    CHECK_EQ_INT(s.mask, LPM_MASK_P1);
    CHECK(lpm_policy_set_mode(&s, 2, LPM_MASK_P1)); // P1b 固件未开 P2 能力时 mode 2 裁剪回 P1
    CHECK_EQ_INT(s.mask, LPM_MASK_P1);
    CHECK(lpm_policy_set_mode(&s, 2, LPM_MASK_P2));
    CHECK_EQ_INT(s.mask, LPM_MASK_P2);
    CHECK_EQ_INT(lpm_policy_set_mask(&s, 0xffffffffu, LPM_MASK_P1), LPM_MASK_P1);

    // mode 0 硬回退清熔断
    s.mic_idle_fused = true;
    s.mic_consec_fail = 3u;
    CHECK(lpm_policy_set_mode(&s, 0, LPM_MASK_P2));
    CHECK(!s.mic_idle_fused);
    CHECK_EQ_INT(s.mic_consec_fail, 0u);
}

static void test_state_matrix_and_locks(void)
{
    lpm_policy_t s;
    lpm_policy_init(&s, 1, LPM_MASK_P2);

    // 亮屏非忙：S_ACTIVE，双锁持，不暂停 LVGL 不关麦
    lpm_policy_in_t in = base_in(1000);
    in.screen_off = false;
    lpm_policy_out_t o = lpm_policy_step(&s, &in);
    CHECK_EQ_INT(o.state, LPM_STATE_ACTIVE);
    CHECK(o.hold_cpu_freq_max && o.hold_no_light_sleep);
    CHECK(!o.want_lvgl_pause && !o.mic_allow_idle_close);

    // 熄屏但录音暂停中（recorder_idle=false）：S_BUSY，双锁、不关麦
    in.screen_off = true;
    in.recorder_idle = false;
    o = lpm_policy_step(&s, &in);
    CHECK_EQ_INT(o.state, LPM_STATE_BUSY);
    CHECK(o.hold_cpu_freq_max && o.hold_no_light_sleep);
    CHECK(!o.want_lvgl_pause && !o.mic_allow_idle_close);

    // 起录窗口 / BLE 活跃 / OTA / 浮层任一成立即 S_BUSY
    const int flags_tested = 4;
    for (int i = 0; i < flags_tested; i++) {
        in = base_in(2000);
        in.screen_off = true;
        if (i == 0) in.rec_starting = true;
        if (i == 1) in.ble_active = true;
        if (i == 2) in.fw_busy = true;
        if (i == 3) in.overlay_active = true;
        o = lpm_policy_step(&s, &in);
        CHECK_EQ_INT(o.state, LPM_STATE_BUSY);
        CHECK(!o.want_lvgl_pause && !o.mic_allow_idle_close);
        CHECK(o.hold_no_light_sleep);
    }

    // 纯熄屏非忙（未开 P2 bit）：S_LP_PREP
    in = base_in(3000);
    in.screen_off = true;
    o = lpm_policy_step(&s, &in);
    CHECK_EQ_INT(o.state, LPM_STATE_LP_PREP);
    CHECK(o.want_lvgl_pause);
    CHECK(!o.hold_cpu_freq_max && !o.hold_no_light_sleep);
    CHECK(!o.pm_tickless_active);

    // P2 bit 开启但编译未开 PM_TICKLESS：仍停在 S_LP_PREP（能力守卫）
    lpm_policy_init(&s, 2, LPM_MASK_P2);
    o = lpm_policy_step(&s, &in);
    CHECK_EQ_INT(o.state, LPM_STATE_LP_PREP);
    CHECK(!o.pm_tickless_active);

    // P2 bit + 编译开启：S_LP_TICKLESS
    in.pm_tickless_compiled = true;
    o = lpm_policy_step(&s, &in);
    CHECK_EQ_INT(o.state, LPM_STATE_LP_TICKLESS);
    CHECK(o.pm_tickless_active);
    CHECK(o.want_lvgl_pause);
    CHECK(!o.hold_cpu_freq_max && !o.hold_no_light_sleep);
}

static void test_mic_idle_timer_and_disturbances(void)
{
    lpm_policy_t s;
    lpm_policy_init(&s, 1, LPM_MASK_P1); // bit0+bit1 开，bit2 关

    lpm_policy_in_t in = base_in(10000);
    in.screen_off = true;
    lpm_policy_out_t o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close); // t=10000 刚进入空闲计时，不到 3s

    in.now_ms = 10000 + LPM_MIC_IDLE_CLOSE_DELAY_MS - 1u;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);

    in.now_ms = 10000 + LPM_MIC_IDLE_CLOSE_DELAY_MS;
    o = lpm_policy_step(&s, &in);
    CHECK(o.mic_allow_idle_close);

    // 提示音占用期间不允许关麦；提示音结束后重新计满 3s
    in.now_ms = 14000;
    in.beep_busy = true;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);
    in.beep_busy = false;
    in.now_ms = 14050;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close); // 重新从 14050 计时
    in.now_ms = 14050 + LPM_MIC_IDLE_CLOSE_DELAY_MS;
    o = lpm_policy_step(&s, &in);
    CHECK(o.mic_allow_idle_close);

    // 熄屏→亮屏→再熄屏必须重新计满 3s 冷却
    in.screen_off = false;
    in.now_ms = 20000;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);
    in.screen_off = true;
    in.now_ms = 20100;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);

    // 自定义 mask 清 bit1 后立即禁止关麦
    (void)lpm_policy_set_mask(&s, LPM_MASK_LVGL_PAUSE, LPM_MASK_P1);
    in.now_ms = 30000;
    o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);
    CHECK(o.want_lvgl_pause);
}

static void test_mic_failure_fuse_and_recovery(void)
{
    lpm_policy_t s;
    lpm_policy_init(&s, 1, LPM_MASK_P1);
    lpm_policy_in_t in = base_in(0);
    in.screen_off = true;
    (void)lpm_policy_step(&s, &in);
    in.now_ms = 5000;

    lpm_policy_note_mic_open_result(&s, false);
    lpm_policy_note_mic_open_result(&s, false);
    CHECK(!s.mic_idle_fused);
    lpm_policy_note_mic_open_result(&s, true); // 成功一次清零连续失败
    CHECK_EQ_INT(s.mic_consec_fail, 0u);
    lpm_policy_note_mic_open_result(&s, false);
    lpm_policy_note_mic_open_result(&s, false);
    CHECK(!s.mic_idle_fused);
    lpm_policy_note_mic_open_result(&s, false); // 连续第 3 次失败熔断
    CHECK(s.mic_idle_fused);
    lpm_policy_out_t o = lpm_policy_step(&s, &in);
    CHECK(!o.mic_allow_idle_close);

    lpm_policy_clear_fuse(&s);
    CHECK(!s.mic_idle_fused);
    o = lpm_policy_step(&s, &in); // 清熔断后重新起 3s 冷却计时
    CHECK(!o.mic_allow_idle_close);
    in.now_ms += LPM_MIC_IDLE_CLOSE_DELAY_MS;
    o = lpm_policy_step(&s, &in);
    CHECK(o.mic_allow_idle_close);
}

static void test_null_arguments_safe(void)
{
    lpm_policy_init(NULL, 1, LPM_MASK_P2);
    lpm_policy_clear_fuse(NULL);
    lpm_policy_note_mic_open_result(NULL, true);
    CHECK(!lpm_policy_set_mode(NULL, 1, LPM_MASK_P1));
    CHECK_EQ_INT(lpm_policy_set_mask(NULL, 3, LPM_MASK_P1), 0);
    lpm_policy_in_t in = base_in(0);
    lpm_policy_out_t o = lpm_policy_step(NULL, &in);
    CHECK(!o.want_lvgl_pause && !o.mic_allow_idle_close);
}

static void test_lvgl_pause_predicate_truth_table(void)
{
    // 穷举 5 个布尔输入共 32 种组合，真值与且仅与期望条件一致
    for (int bits = 0; bits < 32; bits++) {
        const bool allow = (bits & 1) != 0;
        const bool off = (bits & 2) != 0;
        const bool empty = (bits & 4) != 0;
        const bool ovly = (bits & 8) != 0;
        const bool paused = (bits & 16) != 0;
        const bool expected = allow && off && empty && !ovly && !paused;
        CHECK_EQ_INT(lpm_policy_should_pause_lvgl(allow, off, empty, ovly, paused), expected);
    }
}

int main(void)
{
    RUN_TEST(test_lvgl_pause_predicate_truth_table);
    RUN_TEST(test_null_arguments_safe);
    RUN_TEST(test_mode_and_cap_mask_presets);
    RUN_TEST(test_state_matrix_and_locks);
    RUN_TEST(test_mic_idle_timer_and_disturbances);
    RUN_TEST(test_mic_failure_fuse_and_recovery);
    return test_report();
}
