#include <string.h>

#include "../main/sys/power_guard.h"
#include "test.h"

static power_guard_out_t feed(power_guard_t *g, uint32_t now_s, bool ok, uint8_t reg34,
                              uint16_t vbat_mv, uint8_t pct, bool charging)
{
    power_guard_out_t out;
    power_guard_feed(g, now_s, ok, reg34, vbat_mv, pct, charging, &out);
    return out;
}

static uint8_t reg34_for_mv(uint16_t mv)
{
    return (uint8_t)((mv >> 8) & 0x3Fu);
}

static void test_adc_config_helpers(void)
{
    CHECK_EQ_INT(power_guard_adc_ctrl_target(0xFF), 0x1F);
    CHECK_EQ_INT(power_guard_adc_ctrl_target(0xFD), 0x1D);
    CHECK_EQ_INT(power_guard_adc_ctrl_target(0x00), 0x1D);
    CHECK_EQ_INT(power_guard_adc_ctrl_target(0x1D), 0x1D);
    CHECK_EQ_INT(power_guard_adc_ctrl_target(0x1F), 0x1F);
    CHECK(power_guard_adc_ctrl_bad(0xFF));
    CHECK(power_guard_adc_ctrl_bad(0x1C));
    CHECK(!power_guard_adc_ctrl_bad(0x1D));
    CHECK(!power_guard_adc_ctrl_bad(0x1F));
    CHECK(power_guard_vbat_h_bad(0xD0));
    CHECK(power_guard_vbat_h_bad(0x40));
    CHECK(!power_guard_vbat_h_bad(0x0D));
    CHECK(power_guard_ts_h_bad(0x40));
    CHECK(!power_guard_ts_h_bad(0xBF));

    CHECK(power_guard_values_valid(0x0D, 3499, 3));
    CHECK(power_guard_values_valid(reg34_for_mv(4157), 4157, 100));
    CHECK(!power_guard_values_valid(0x8D, 3499, 50));
    CHECK(!power_guard_values_valid(reg34_for_mv(2599), 2599, 50));
    CHECK(!power_guard_values_valid(reg34_for_mv(4601), 4601, 50));
    CHECK(power_guard_values_valid(reg34_for_mv(2600), 2600, 0));
    CHECK(power_guard_values_valid(reg34_for_mv(4600), 4600, 100));
    CHECK(!power_guard_values_valid(reg34_for_mv(3800), 3800, 101));
}

static void test_dirty_samples_not_fed_to_smooth_or_low_logic(void)
{
    power_guard_t g;
    power_guard_init(&g);
    power_guard_out_t out = feed(&g, 1, true, reg34_for_mv(4000), 4000, 40, false);
    CHECK_EQ_INT(out.ui_pct, 40);
    // 两拍真实低电（5%），low_count 应累积到 2
    feed(&g, 2, true, reg34_for_mv(3500), 3500, 5, false);
    feed(&g, 3, true, reg34_for_mv(3500), 3500, 5, false);
    CHECK_EQ_INT(g.power.low_count, 2);

    // 芯片返回带调试位的假 100%（VBAT 解析为 4157）：连续多拍也不能重置 low_count 或抬高 EMA
    const float ema_before = g.power.ema;
    for (uint32_t t = 4; t <= 15; ++t) {
        out = feed(&g, t, true, 0xD0, 4157, 100, false);
        CHECK_EQ_INT((out.actions & POWER_GUARD_ACT_REPAIR_ADC) != 0u, (t % 5u == 0u));
        CHECK((out.ui_events & POWER_EVT_LOW_OFF) == 0u);
        CHECK((out.ui_events & POWER_EVT_LOW_ON) == 0u);
    }
    CHECK_EQ_INT(g.power.low_count, 2);
    CHECK(g.power.ema < ema_before + 0.01f);
    CHECK_EQ_INT(out.ui_pct, POWER_PCT_UNKNOWN);
    // 前 2 拍偶发假数据不闪未知，第 3 拍才转未知
    power_guard_t g2;
    power_guard_init(&g2);
    feed(&g2, 1, true, reg34_for_mv(3900), 3900, 60, false);
    CHECK_EQ_INT(feed(&g2, 2, true, 0xD0, 4157, 100, false).ui_pct, 60);
    CHECK_EQ_INT(feed(&g2, 3, true, 0xD0, 4157, 100, false).ui_pct, 60);
    CHECK_EQ_INT(feed(&g2, 4, true, 0xD0, 4157, 100, false).ui_pct, POWER_PCT_UNKNOWN);

    // I2C 失败样本保持旧显示，不误报未知
    power_guard_t g3;
    power_guard_init(&g3);
    feed(&g3, 1, true, reg34_for_mv(3900), 3900, 77, false);
    for (uint32_t t = 2; t < 12; ++t) {
        out = feed(&g3, t, false, 0, 0, 0, false);
        CHECK_EQ_INT(out.ui_pct, 77);
    }
}

static void test_vlow_hysteresis_and_edge_once(void)
{
    power_guard_t g;
    power_guard_init(&g);
    // 电量计报 50%，但真实 VBAT=3440mV <3450：8 拍确认触发一次 LOW_ON
    for (uint32_t t = 1; t <= 7; ++t) {
        power_guard_out_t out = feed(&g, t * 10, true, reg34_for_mv(3440), 3440, 50, false);
        CHECK((out.ui_events & POWER_EVT_LOW_ON) == 0u);
    }
    power_guard_out_t out = feed(&g, 80, true, reg34_for_mv(3440), 3440, 50, false);
    CHECK((out.ui_events & POWER_EVT_LOW_ON) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) != 0u);
    CHECK_EQ_INT(out.save_reason, DIAG_POWER_SAVE_LOW_VOLT);

    for (uint32_t t = 9; t <= 30; ++t) {
        out = feed(&g, t * 10, true, reg34_for_mv(3440), 3440, 50, false);
        CHECK((out.ui_events & POWER_EVT_LOW_ON) == 0u);
    }
    // 高于触发阈值但未达释放阈值（3550mV）保持迟滞不重复触发
    for (uint32_t t = 31; t <= 40; ++t) {
        out = feed(&g, t * 10, true, reg34_for_mv(3550), 3550, 50, false);
        CHECK((out.ui_events & POWER_EVT_LOW_ON) == 0u);
    }
    // 充电立即释放，不再发低电沿
    out = feed(&g, 410, true, reg34_for_mv(3440), 3440, 50, true);
    CHECK(!g.vlow_confirmed);
    CHECK((out.ui_events & POWER_EVT_LOW_ON) == 0u);

    // 非充电回升 >=3650 连续 5 拍释放后可再次触发；距上次强制落盘 >=5s 才能再次 FORCE_SAVE
    for (uint32_t t = 42; t <= 46; ++t) {
        feed(&g, t * 10, true, reg34_for_mv(3660), 3660, 50, false);
    }
    CHECK(!g.vlow_confirmed);
    for (uint32_t t = 47; t <= 54; ++t) {
        out = feed(&g, t * 10, true, reg34_for_mv(3430), 3430, 50, false);
    }
    CHECK((out.ui_events & POWER_EVT_LOW_ON) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) != 0u);
}

static void test_vlow_force_save_debounce_under_5s(void)
{
    power_guard_t g;
    power_guard_init(&g);
    for (uint32_t t = 1; t <= 8; ++t) {
        feed(&g, t, true, reg34_for_mv(3440), 3440, 50, false);
    }
    // t=8 已强制落盘；手动释放并在 t=10（<5s）再次触发沿，只采样不强制写 NVS
    g.vlow_confirmed = false;
    g.vlow_count = 7;
    power_guard_out_t out = feed(&g, 10, true, reg34_for_mv(3440), 3440, 50, false);
    CHECK((out.ui_events & POWER_EVT_LOW_ON) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) == 0u);
}

static void test_low_track_period_and_band_cross(void)
{
    power_guard_t g;
    power_guard_init(&g);
    // 首拍立即周期采样（普通 30s 周期路径，不强制）
    power_guard_out_t out = feed(&g, 1, true, reg34_for_mv(3950), 3950, 80, false);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) == 0u);
    // 电压未变 4s 后不再周期采样
    out = feed(&g, 5, true, reg34_for_mv(3950), 3950, 80, false);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) == 0u);
    // 跨 3800 档下跌（3950→3790，跌 160 且跨档）触发强制 LOW_VOLT 落盘
    out = feed(&g, 20, true, reg34_for_mv(3790), 3790, 75, false);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) != 0u);
    CHECK_EQ_INT(out.save_reason, DIAG_POWER_SAVE_LOW_VOLT);

    // 5s 内再次跨档只进 RAM 窗口不强制写 NVS
    out = feed(&g, 22, true, reg34_for_mv(3690), 3690, 70, false);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) == 0u);

    // 进入 <3600 低压区后周期变为 5s（受 5s 强制间隔约束）
    out = feed(&g, 25, true, reg34_for_mv(3550), 3550, 60, false);
    CHECK(g.low_track);
    out = feed(&g, 29, true, reg34_for_mv(3550), 3550, 60, false);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) == 0u || (out.actions & POWER_GUARD_ACT_FORCE_SAVE) == 0u);
    out = feed(&g, 31, true, reg34_for_mv(3550), 3550, 60, false);
    CHECK((out.actions & POWER_GUARD_ACT_SAMPLE) != 0u);
    CHECK((out.actions & POWER_GUARD_ACT_FORCE_SAVE) != 0u);
    CHECK_EQ_INT(out.save_reason, DIAG_POWER_SAVE_LOW_VOLT);

    // 充电退出低压跟踪
    feed(&g, 40, true, reg34_for_mv(3550), 3550, 60, true);
    CHECK(!g.low_track);
}

static void test_repair_cooldown_and_backoff(void)
{
    power_guard_t g;
    power_guard_init(&g);
    // 1Hz 连续 2 拍 ch_dbg_en 异常才触发 REPAIR_ADC，单拍偶发毛刺不触发，5s 冷却内不重复
    power_guard_out_t out = feed(&g, 9, true, 0xD0, 4157, 100, false);
    CHECK((out.actions & POWER_GUARD_ACT_REPAIR_ADC) == 0u);
    out = feed(&g, 9, true, 0x0D, 3900, 50, false); // 恢复正常即清零连续异常计数
    CHECK_EQ_INT(g.vbat_h_bad_streak, 0);
    out = feed(&g, 10, true, 0xD0, 4157, 100, false);
    CHECK((out.actions & POWER_GUARD_ACT_REPAIR_ADC) == 0u);
    out = feed(&g, 11, true, 0xD0, 4157, 100, false);
    CHECK((out.actions & POWER_GUARD_ACT_REPAIR_ADC) != 0u);
    out = feed(&g, 12, true, 0xD0, 4157, 100, false);
    CHECK((out.actions & POWER_GUARD_ACT_REPAIR_ADC) == 0u);
    power_guard_note_repair_result(&g, 11, false);
    CHECK_EQ_INT(g.repair_fails, 1);
    feed(&g, 15, true, 0xD0, 4157, 100, false);
    out = feed(&g, 16, true, 0xD0, 4157, 100, false);
    CHECK((out.actions & POWER_GUARD_ACT_REPAIR_ADC) != 0u);
    power_guard_note_repair_result(&g, 16, false);
    feed(&g, 21, true, 0xD0, 4157, 100, false);
    out = feed(&g, 21, true, 0xD0, 4157, 100, false);
    power_guard_note_repair_result(&g, 22, false);
    power_guard_note_repair_result(&g, 23, false); // 第 4 次失败 → 30s 退避
    CHECK_EQ_INT(g.repair_fails, 4);
    CHECK(!power_guard_request_repair(&g, 40));
    CHECK(power_guard_request_repair(&g, 53));
    power_guard_note_repair_result(&g, 53, true);
    CHECK_EQ_INT(g.repair_fails, 0);
    CHECK(!power_guard_request_repair(&g, 55));
    CHECK(power_guard_request_repair(&g, 58));
}

static void test_dcdc_cfg_baseline_guard(void)
{
    uint8_t cfg[POWER_GUARD_DCDC_CFG_LEN];
    power_guard_dcdc_cfg_expected(cfg);
    CHECK_EQ_INT(cfg[0], 0x0F);
    CHECK_EQ_INT(cfg[1], 0x00);
    CHECK_EQ_INT(cfg[2], 0x12);
    CHECK_EQ_INT(cfg[3], 0x28);
    CHECK_EQ_INT(cfg[4], 0x46);
    CHECK_EQ_INT(cfg[5], 0x64);
    CHECK(!power_guard_dcdc_cfg_bad(cfg));
    uint8_t bad[POWER_GUARD_DCDC_CFG_LEN];
    memcpy(bad, cfg, sizeof(bad));
    bad[2] = 0x10u; // 实测总线错写把 DCDC1 从 3.3V(0x12) 改成 3.1V(0x10)
    CHECK(power_guard_dcdc_cfg_bad(bad));
    memcpy(bad, cfg, sizeof(bad));
    bad[0] = 0x7Fu; // 实测错写同时把 0x80 改成 0x7F
    CHECK(power_guard_dcdc_cfg_bad(bad));
    CHECK(power_guard_dcdc_cfg_bad(NULL));
}

static uint8_t step_key(pwr_key_fsm_t *fsm, bool ok, uint8_t irq, int64_t now_ms, uint8_t *clear)
{
    return pwr_key_fsm_step(fsm, ok, irq, now_ms, clear);
}

static void test_key_fsm_measured_replay(void)
{
    // 直接回放 ktrace_r1 实机测得的事件序列（高 5 位带 0xA0 历史位）
    pwr_key_fsm_t fsm;
    pwr_key_fsm_init(&fsm);
    uint8_t clear = 0;
    CHECK_EQ_INT(step_key(&fsm, true, 0xA3, 0, &clear), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(clear, 0x03);
    CHECK_EQ_INT(step_key(&fsm, true, 0xA2, 2095, &clear), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(clear, 0x02);
    CHECK(fsm.down);
    CHECK_EQ_INT(step_key(&fsm, true, 0xA9, 2245, &clear), PWR_KEY_FSM_ACT_CLICK);
    CHECK_EQ_INT(clear, 0x09);
    CHECK(!fsm.down);

    CHECK_EQ_INT(step_key(&fsm, true, 0xA2, 5345, &clear), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0xA4, 6845, &clear), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(fsm.down_ms, 5345);
    // 按住满 2.5s 触发警告，之后松手返回取消提示而非单击
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 7845, &clear), PWR_KEY_FSM_ACT_LONG_WARN);
    CHECK_EQ_INT(step_key(&fsm, true, 0xA1, 9395, &clear), PWR_KEY_FSM_ACT_CANCEL_WARN);
    CHECK(!fsm.down);
}

static void test_key_fsm_long_warn_25s_cancel_and_next_press_reset(void)
{
    pwr_key_fsm_t fsm;
    pwr_key_fsm_init(&fsm);
    CHECK_EQ_INT(step_key(&fsm, true, 0x02, 1000, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x04, 2500, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 3495, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 3500, NULL), PWR_KEY_FSM_ACT_LONG_WARN);
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 3600, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x01, 3700, NULL), PWR_KEY_FSM_ACT_CANCEL_WARN);
    CHECK(!fsm.down);

    CHECK_EQ_INT(step_key(&fsm, true, 0x02, 10000, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK(!fsm.warn_fired);
    CHECK_EQ_INT(step_key(&fsm, true, 0x09, 10100, NULL), PWR_KEY_FSM_ACT_CLICK);

    // 1.5s~2.5s 中按松手：不弹警告也不发单击
    CHECK_EQ_INT(step_key(&fsm, true, 0x02, 20000, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x04, 21500, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x01, 22000, NULL), PWR_KEY_FSM_ACT_NONE);
}

static void test_key_fsm_edge_compensation_and_read_error(void)
{
    pwr_key_fsm_t fsm;
    pwr_key_fsm_init(&fsm);
    CHECK_EQ_INT(step_key(&fsm, true, 0x04, 2000, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(fsm.down_ms, 500);
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 2999, NULL), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, true, 0x00, 3000, NULL), PWR_KEY_FSM_ACT_LONG_WARN);

    pwr_key_fsm_init(&fsm);
    uint8_t clear = 0xFF;
    CHECK_EQ_INT(step_key(&fsm, true, 0x02, 1000, &clear), PWR_KEY_FSM_ACT_NONE);
    CHECK_EQ_INT(step_key(&fsm, false, 0, 3500, &clear), PWR_KEY_FSM_ACT_LONG_WARN);
    CHECK_EQ_INT(clear, 0);
    CHECK_EQ_INT(step_key(&fsm, true, 0x01, 3700, &clear), PWR_KEY_FSM_ACT_CANCEL_WARN);
}

static void test_key_fsm_same_tick_tap_and_null_safety(void)
{
    pwr_key_fsm_t fsm;
    pwr_key_fsm_init(&fsm);
    CHECK_EQ_INT(step_key(&fsm, true, 0x0B, 100, NULL), PWR_KEY_FSM_ACT_CLICK);
    CHECK(!fsm.down);
    CHECK_EQ_INT(step_key(&fsm, true, 0x08, 200, NULL), PWR_KEY_FSM_ACT_CLICK);
    CHECK(!fsm.down);
    CHECK_EQ_INT(step_key(NULL, true, 0x02, 0, NULL), PWR_KEY_FSM_ACT_NONE);
}

int main(void)
{
    RUN_TEST(test_adc_config_helpers);
    RUN_TEST(test_dirty_samples_not_fed_to_smooth_or_low_logic);
    RUN_TEST(test_vlow_hysteresis_and_edge_once);
    RUN_TEST(test_vlow_force_save_debounce_under_5s);
    RUN_TEST(test_low_track_period_and_band_cross);
    RUN_TEST(test_repair_cooldown_and_backoff);
    RUN_TEST(test_dcdc_cfg_baseline_guard);
    RUN_TEST(test_key_fsm_measured_replay);
    RUN_TEST(test_key_fsm_long_warn_25s_cancel_and_next_press_reset);
    RUN_TEST(test_key_fsm_edge_compensation_and_read_error);
    RUN_TEST(test_key_fsm_same_tick_tap_and_null_safety);
    return test_report();
}
