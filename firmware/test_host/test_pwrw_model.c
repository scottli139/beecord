#include <string.h>

#include "../main/sys/pwrw_model.h"
#include "test.h"

static pwrw_card_input_t base_card_input(void)
{
    pwrw_card_input_t in;
    memset(&in, 0, sizeof(in));
    in.supply.vbus_present = false;
    in.supply.charging = false;
    in.supply.pct_known = true;
    in.supply.pct = 93;
    in.supply.vbat_valid = true;
    in.supply.vbat_mv = 4064;
    in.battery_interval_s = 2 * 3600 + 15 * 60;
    return in;
}

static void test_format_helpers_and_small_buffers(void)
{
    char b[32];
    CHECK_EQ_INT(pwrw_fmt_mv(4146, b, sizeof(b)), (long)strlen("4.14 V"));
    CHECK(strcmp(b, "4.14 V") == 0);
    CHECK_EQ_INT(pwrw_fmt_mv(4064, b, sizeof(b)), (long)strlen("4.06 V"));
    CHECK(strcmp(b, "4.06 V") == 0);
    CHECK_EQ_INT(pwrw_fmt_mv(4151, b, sizeof(b)), (long)strlen("4.15 V"));
    CHECK(strcmp(b, "4.15 V") == 0);

    CHECK_EQ_INT(pwrw_fmt_mv(4146, b, 4), 0);
    CHECK(b[0] == '\0');
    CHECK_EQ_INT(pwrw_fmt_mv(4146, NULL, 10), 0);

    CHECK_EQ_INT(pwrw_fmt_test_min_cn(0, b, sizeof(b)), (long)strlen("0 秒"));
    CHECK(strcmp(b, "0 秒") == 0);
    CHECK_EQ_INT(pwrw_fmt_test_min_cn(45, b, sizeof(b)), (long)strlen("45 秒"));
    CHECK(strcmp(b, "45 秒") == 0);
    CHECK_EQ_INT(pwrw_fmt_test_min_cn(60, b, sizeof(b)), (long)strlen("1 分钟"));
    CHECK(strcmp(b, "1 分钟") == 0);
    CHECK_EQ_INT(pwrw_fmt_test_min_cn(95, b, sizeof(b)), (long)strlen("1 分 35 秒"));
    CHECK(strcmp(b, "1 分 35 秒") == 0);
    CHECK_EQ_INT(pwrw_fmt_test_min_cn(444, b, sizeof(b)), (long)strlen("7 分 24 秒"));
    CHECK(strcmp(b, "7 分 24 秒") == 0);
    CHECK_EQ_INT(pwrw_fmt_test_min_cn(600, b, sizeof(b)), (long)strlen("10 分钟"));
    CHECK(strcmp(b, "10 分钟") == 0);

    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(12, b, sizeof(b)), (long)strlen("12 秒"));
    CHECK(strcmp(b, "12 秒") == 0);
    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(60, b, sizeof(b)), (long)strlen("1 分"));
    CHECK(strcmp(b, "1 分") == 0);
    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(8100, b, sizeof(b)), (long)strlen("2 小时 15 分"));
    CHECK(strcmp(b, "2 小时 15 分") == 0);
    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(3600, b, sizeof(b)), (long)strlen("1 小时 0 分"));
    CHECK(strcmp(b, "1 小时 0 分") == 0);
    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(35999, b, sizeof(b)), (long)strlen("9 小时 59 分"));
    CHECK(strcmp(b, "9 小时 59 分") == 0);
    CHECK_EQ_INT(pwrw_fmt_supply_dur_cn(36000, b, sizeof(b)), (long)strlen("10 小时"));
    CHECK(strcmp(b, "10 小时") == 0);
}

static void test_supply_classify_truth_table(void)
{
    pwrw_supply_input_t s;
    memset(&s, 0, sizeof(s));

    // 未接 USB 时即便 charging 位为脏值 1 也判电池供电。
    s.vbus_present = false;
    s.charging = true;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_BATTERY);

    s.vbus_present = true;
    s.charging = true;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_CHARGING);

    // VBUS 已接满充停充：charging=false 也归 USB_FULL，不显示「未充电」歧义。
    s.charging = false;
    s.pct_known = true;
    s.pct = 100;
    s.vbat_valid = true;
    s.vbat_mv = 4151;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_USB_FULL);

    // 85% 暂缓未充电。
    s.pct = 85;
    s.vbat_mv = 3950;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_USB_IDLE);

    // 电压阈值命中满充（即使百分比为 90）。
    s.pct = 90;
    s.vbat_mv = 4150;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_USB_FULL);

    // 电量未知但 VBAT 有效 ≥4150 也可判满充；两者都无效则 USB_IDLE。
    s.pct_known = false;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_USB_FULL);
    s.vbat_valid = false;
    CHECK_EQ_INT(pwrw_supply_classify(&s), PWRW_SUPPLY_USB_IDLE);

    CHECK_EQ_INT(pwrw_supply_classify(NULL), PWRW_SUPPLY_BATTERY);
}

static void test_card_priorities_and_exact_strings(void)
{
    pwrw_card_input_t in = base_card_input();
    pwrw_card_view_t v;

    CHECK_EQ_INT(pwrw_card_build(&in, &v), 0);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_BATTERY);
    CHECK_EQ_INT(v.badge, PWRW_BADGE_BLUE);
    CHECK_EQ_INT(v.target, PWRW_CARD_TARGET_PWR);
    CHECK(strcmp(v.pill, "电量") == 0);
    CHECK(strcmp(v.big, "93%") == 0);
    CHECK(strcmp(v.sub, "电池供电") == 0);
    CHECK(strcmp(v.desc, "已用电池 2 小时 15 分") == 0);
    CHECK_EQ_INT(v.bar_pct, 93);

    // USB 充电卡（原型精确文案）。
    in.supply.vbus_present = true;
    in.supply.charging = true;
    in.supply.vbat_mv = 4140;
    in.battery_interval_s = 12 * 60;
    CHECK_EQ_INT(pwrw_card_build(&in, &v), 0);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_CHARGING);
    CHECK(strcmp(v.pill, "充电") == 0);
    CHECK(strcmp(v.big, "93%") == 0);
    CHECK(strcmp(v.sub, "充电中") == 0);
    CHECK(strcmp(v.desc, "USB 充电 12 分钟 · 4.14 V") == 0);

    // 充电中 VBAT 无效显示 -- 不伪造 0 V。
    in.supply.vbat_valid = false;
    pwrw_card_build(&in, &v);
    CHECK(strcmp(v.desc, "USB 充电 12 分钟 · --") == 0);

    // USB 满充与暂缓。
    in.supply.charging = false;
    in.supply.pct = 100;
    in.supply.vbat_valid = true;
    in.supply.vbat_mv = 4151;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_USB_IDLE);
    CHECK(strcmp(v.pill, "USB") == 0);
    CHECK(strcmp(v.big, "100%") == 0);
    CHECK(strcmp(v.sub, "USB 供电") == 0);
    CHECK(strcmp(v.desc, "满充停充 · 正在用 USB 供电") == 0);

    in.supply.pct = 85;
    in.supply.vbat_mv = 3950;
    pwrw_card_build(&in, &v);
    CHECK(strcmp(v.desc, "已接 USB · 暂未充电") == 0);

    // 低电优先级高于未知以外的常态，且与 USB 模式区分（充电中的低电显示充电不显示低电）。
    in = base_card_input();
    in.supply.pct = 12;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_LOW);
    CHECK_EQ_INT(v.badge, PWRW_BADGE_AMBER);
    CHECK(strcmp(v.pill, "低电") == 0);
    CHECK(strcmp(v.big, "12%") == 0);
    CHECK(strcmp(v.sub, "电量偏低") == 0);
    CHECK(strcmp(v.desc, "请接电源 · 低于 10% 将停录") == 0);
    CHECK_EQ_INT(v.bar_pct, 12);

    in.supply.pct = 14;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_LOW);
    in.supply.pct = 15;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_BATTERY);
    in.supply.pct = 10;
    pwrw_card_build(&in, &v);
    CHECK(strcmp(v.desc, "请接电源 · 低于 10% 将停录") == 0);

    in.supply.vbus_present = true;
    in.supply.charging = true;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_CHARGING);

    // 未知卡。
    in = base_card_input();
    in.supply.pct_known = false;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_UNKNOWN);
    CHECK(strcmp(v.big, "--%") == 0);
    CHECK(strcmp(v.sub, "读数暂不可用") == 0);
    CHECK(strcmp(v.desc, "采样异常 · 恢复后自动更新") == 0);
    CHECK_EQ_INT(v.bar_pct, 0);

    // 未读复盘卡优先于低电与未知，sub/desc 由 review 模块统一生成。
    in = base_card_input();
    in.supply.pct = 10;
    in.has_unread_review = true;
    in.review_class = PWRW_REVIEW_LOSS;
    in.review_has_vbat = true;
    in.review_vbat_mv = 4146;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_REVIEW);
    CHECK_EQ_INT(v.badge, PWRW_BADGE_AMBER);
    CHECK_EQ_INT(v.target, PWRW_CARD_TARGET_REVIEW);
    CHECK(strcmp(v.pill, "复盘") == 0);
    CHECK(strcmp(v.sub, "上次意外断电") == 0);
    CHECK(strcmp(v.desc, "断电前 4.14V · 点按查看") == 0);

    in.supply.pct_known = false;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_REVIEW);
    CHECK(strcmp(v.big, "--%") == 0);

    // 体检运行优先级最高（盖过未读复盘）。
    in.test_running = true;
    in.test_remain_s = 444;
    pwrw_card_build(&in, &v);
    CHECK_EQ_INT(v.state, PWRW_CARD_STATE_TEST_RUNNING);
    CHECK_EQ_INT(v.target, PWRW_CARD_TARGET_TEST);
    CHECK_EQ_INT(v.badge, PWRW_BADGE_BLUE);
    CHECK(strcmp(v.pill, "体检") == 0);
    CHECK(strcmp(v.sub, "待机体检中") == 0);
    CHECK(strcmp(v.desc, "剩余 7 分 24 秒 · 点按查看") == 0);

    // 所有组合 pill 长度满足 <= 7 字节。
    CHECK(strlen(v.pill) <= 7);
    CHECK(pwrw_card_build(NULL, &v) == -1);
    CHECK(pwrw_card_build(&in, NULL) == -1);
}

static void test_supply_timer_edges_persist_restore_wrap(void)
{
    pwrw_supply_timer_t t;
    pwrw_supply_timer_reset(&t, false, 100u);
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, false, 220u), 120u);
    // VBUS 沿：重新从 0 计。
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, true, 220u), 0u);
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, true, 280u), 60u);

    bool saved_vbus = false;
    uint32_t saved_total = 0;
    pwrw_supply_timer_persist(&t, 280u, &saved_vbus, &saved_total);
    CHECK(saved_vbus);
    CHECK_EQ_INT(saved_total, 60);

    // 重启后类型一致恢复累计，feed 后续累加。
    pwrw_supply_timer_t r;
    CHECK(pwrw_supply_timer_restore(&r, true, saved_vbus, saved_total, true, 10u));
    CHECK_EQ_INT(pwrw_supply_timer_feed(&r, true, 30u), 80u);

    // 重启后类型不一致不恢复，从 0 计。
    pwrw_supply_timer_reset(&t, true, 280u);
    CHECK(!pwrw_supply_timer_restore(&t, true, false, 3600u, true, 500u));
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, true, 510u), 10u);

    // 无效存档不恢复。
    CHECK(!pwrw_supply_timer_restore(&t, false, true, 500u, true, 600u));
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, true, 605u), 5u);

    // uptime 回绕：start 在回绕前 0xFFFFFF00，now 为 0x00000064，差值应为 356s。
    pwrw_supply_timer_reset(&t, false, 0xFFFFFF00u);
    CHECK_EQ_INT(pwrw_supply_timer_feed(&t, false, 0x00000064u), 356u);
}

static void test_health_four_grades_and_noise_immunity(void)
{
    pwrw_health_input_t h;
    memset(&h, 0, sizeof(h));
    h.pct_known = true;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_OK);

    // 普通瞬时采样偶发失败 1～2 次不判 fail（未达到连续 3 次阈值）。
    h.consec_sample_errs = 2u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_OK);
    h.consec_sample_errs = 3u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);

    // 轨漂移或 ADC 自修复归已自愈（哪怕 recover_ok 很高也不单独影响本输入）。
    memset(&h, 0, sizeof(h));
    h.pct_known = true;
    h.rail_drift_events = 1u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);
    h.rail_drift_events = 0u;
    h.adc_repair_count = 2u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);

    // 修复失败或重同步失败优先于已自愈。
    h.rail_fix_fail = 1u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.rail_fix_fail = 0u;
    h.i2c_resync_fail = 1u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);

    // 采样未知优先于一切健康状态。
    h.pct_known = false;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_UNKNOWN);
    CHECK_EQ_INT(pwrw_health_eval(NULL), PWRW_HEALTH_UNKNOWN);
}

int main(void)
{
    RUN_TEST(test_format_helpers_and_small_buffers);
    RUN_TEST(test_supply_classify_truth_table);
    RUN_TEST(test_card_priorities_and_exact_strings);
    RUN_TEST(test_supply_timer_edges_persist_restore_wrap);
    RUN_TEST(test_health_four_grades_and_noise_immunity);
    return test_report();
}
