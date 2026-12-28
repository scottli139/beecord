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

    // 电压轨修复失败或连续采样失败 >=3 保持需检查，优先于已自愈。
    h.rail_fix_fail = 1u;
    h.i2c_resync_fail = 1u;
    h.consec_sample_errs = 0u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.rail_fix_fail = 0u;
    h.i2c_resync_fail = 0u;
    h.adc_repair_count = 1u;
    h.consec_sample_errs = 3u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);

    // I2C 重同步曾失败但最新采样已恢复成功（consec_sample_errs==0）：归已自愈而非锁存需检查。
    memset(&h, 0, sizeof(h));
    h.pct_known = true;
    h.i2c_resync_fail = 1u;
    h.consec_sample_errs = 0u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);
    h.i2c_resync_fail = 4u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);
    // 重同步失败后最近一次采样仍失败属当前仍异常，保持需检查；恢复成功（归 0）后自动转已自愈。
    h.consec_sample_errs = 1u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.consec_sample_errs = 2u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.consec_sample_errs = 3u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.consec_sample_errs = 0u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);

    // 实机时间线序列：resyncFail 置位且采样失败当拍需检查 -> 下一拍采样成功即已自愈并稳定保持。
    memset(&h, 0, sizeof(h));
    h.pct_known = true;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_OK);
    h.i2c_resync_fail = 1u;
    h.consec_sample_errs = 1u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_FAIL);
    h.consec_sample_errs = 0u;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_RECOVERED);

    // 采样未知优先于一切健康状态。
    h.rail_fix_fail = 1u;
    h.i2c_resync_fail = 5u;
    h.pct_known = false;
    CHECK_EQ_INT(pwrw_health_eval(&h), PWRW_HEALTH_UNKNOWN);
    CHECK_EQ_INT(pwrw_health_eval(NULL), PWRW_HEALTH_UNKNOWN);
}

static void test_boot_time_label_local_days(void)
{
    char buf[32];
    // 2026-12-25 12:00:00 UTC = 1798190400（2026-12-25 00:00:00 UTC = 1798156800 = 20812 * 86400）
    const int64_t day0 = 20812LL * 86400LL;
    CHECK(pwrw_format_boot_time_label(day0 + 8 * 3600 + 42 * 60, true, 99u,
                                      day0 + 18 * 3600, true, buf, sizeof(buf)) > 0u);
    CHECK(strcmp(buf, "今天 08:42") == 0);
    pwrw_format_boot_time_label(day0 + 23 * 3600 + 59 * 60, true, 1u,
                                day0 + 86400 + 60, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "昨天 23:59") == 0);
    // 跨日边界：23:59:59 与次日 00:00:00 相差 1 秒也算昨天
    pwrw_format_boot_time_label(day0 + 86399, true, 1u, day0 + 86400, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "昨天 23:59") == 0);
    // 其他日期走 MM-DD HH:MM（2026-12-20 = day0 - 5*86400）
    pwrw_format_boot_time_label(day0 - 5 * 86400 + 3600, true, 1u, day0, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "12-20 01:00") == 0);
    // now RTC 无效时退化为 MM-DD HH:MM；boot RTC 无效回退 启动 #seq
    pwrw_format_boot_time_label(day0 + 3661, true, 1u, 0, false, buf, sizeof(buf));
    CHECK(strcmp(buf, "12-25 01:01") == 0);
    pwrw_format_boot_time_label(-1, false, 391u, day0, true, buf, sizeof(buf));
    CHECK(strcmp(buf, "启动 #391") == 0);
    CHECK_EQ_INT(pwrw_format_boot_time_label(-1, false, 7u, day0, true, buf, 4u), 0u);
    CHECK_EQ_INT(buf[0], '\0');
}

static void test_review_cache_refresh_due_cross_day(void)
{
    const int64_t day0 = 20812LL * 86400LL; // 2026-12-25 00:00:00 本地 epoch
    const pwrw_review_refresh_input_t base = {
        .review_ready = true,
        .next_seq = 12u,
        .last_next_seq = 12u,
        .now_s = 120u,
        .last_try_s = 115u,
        .now_rtc_valid = true,
        .now_rtc_epoch_s = day0 + 20 * 3600,
        .cached_rtc_valid = true,
        .cached_rtc_epoch_s = day0 + 20 * 3600,
    };
    CHECK(!pwrw_review_cache_refresh_due(NULL));

    pwrw_review_refresh_input_t in = base;
    CHECK(!pwrw_review_cache_refresh_due(&in));

    // 原有触发条件保持不变：未就绪、next_seq 变化、开机 60s 内每 5s 兜底重试。
    in = base;
    in.review_ready = false;
    CHECK(pwrw_review_cache_refresh_due(&in));
    in = base;
    in.next_seq = 13u;
    CHECK(pwrw_review_cache_refresh_due(&in));
    in = base;
    in.now_s = 10u;
    in.last_try_s = 5u;
    CHECK(pwrw_review_cache_refresh_due(&in));
    in.now_s = 9u;
    CHECK(!pwrw_review_cache_refresh_due(&in));
    in.now_s = 60u;
    in.last_try_s = 55u;
    CHECK(!pwrw_review_cache_refresh_due(&in));

    // 回归场景：连续运行跨天（uptime 已远超 60s、无新重启），必须触发刷新重算 time_label。
    // Day0 20:00 开机并缓存「今天 20:00」；跨到 Day1 00:00（只差 1 秒跨日界）即触发。
    in = base;
    in.now_s = 3600u * 5u;
    in.last_try_s = in.now_s - 1u;
    in.cached_rtc_epoch_s = day0 + 23 * 3600 + 23 * 60;
    in.now_rtc_epoch_s = day0 + 86400; // 次日 00:00:00
    CHECK(pwrw_review_cache_refresh_due(&in));

    // 完整串联：Day0 22:10 开机缓存「今天 22:10」，设备不重启运行到 Day1、Day2。
    const int64_t boot_ep = day0 + 22 * 3600 + 10 * 60;
    char label[32];
    pwrw_format_boot_time_label(boot_ep, true, 12u, boot_ep, true, label, sizeof(label));
    CHECK(strcmp(label, "今天 22:10") == 0);
    pwrw_review_refresh_input_t day1 = base;
    day1.now_s = 26u * 3600u; // 连续运行 26 小时
    day1.last_try_s = day1.now_s - 1u;
    day1.cached_rtc_epoch_s = boot_ep;
    day1.now_rtc_epoch_s = day0 + 86400 + 10 * 60; // Day1 00:10
    CHECK(pwrw_review_cache_refresh_due(&day1));
    if (pwrw_review_cache_refresh_due(&day1)) {
        pwrw_format_boot_time_label(boot_ep, true, 12u, day1.now_rtc_epoch_s, day1.now_rtc_valid,
                                    label, sizeof(label));
    }
    CHECK(strcmp(label, "昨天 22:10") == 0);

    // 模拟刷新后缓存基准推进到 Day1 00:10；继续运行到 Day2 应再次触发并显示 MM-DD。
    day1.cached_rtc_epoch_s = day1.now_rtc_epoch_s;
    day1.last_try_s = day1.now_s;
    day1.now_s += 24u * 3600u; // Day2 00:10
    day1.now_rtc_epoch_s += 86400;
    CHECK(pwrw_review_cache_refresh_due(&day1));
    pwrw_format_boot_time_label(boot_ep, true, 12u, day1.now_rtc_epoch_s, day1.now_rtc_valid,
                                label, sizeof(label));
    CHECK(strcmp(label, "12-25 22:10") == 0);

    // RTC 有效标志翻转（对时恢复 / 失效）即使同日也触发；RTC 无效时不按日期误触发。
    in = base;
    in.cached_rtc_valid = false;
    in.cached_rtc_epoch_s = -1;
    in.now_rtc_valid = true;
    CHECK(pwrw_review_cache_refresh_due(&in));
    in = base;
    in.now_rtc_valid = false;
    CHECK(pwrw_review_cache_refresh_due(&in));
    in = base;
    in.now_rtc_valid = false;
    in.cached_rtc_valid = false;
    in.now_rtc_epoch_s = -1;
    in.cached_rtc_epoch_s = -1;
    CHECK(!pwrw_review_cache_refresh_due(&in));

    // 同日 BLE 对时只调时分（未跨天）且有效标志不变：无需重算「今天/昨天」标签。
    in = base;
    in.now_rtc_epoch_s = base.cached_rtc_epoch_s + 3600;
    CHECK(!pwrw_review_cache_refresh_due(&in));
    // 对时跨天后跳（往前拨到前一天）同样触发。
    in.now_rtc_epoch_s = base.cached_rtc_epoch_s - 86400;
    CHECK(pwrw_review_cache_refresh_due(&in));
}

static void test_supply_kv_roundtrip_and_crc_reject(void)
{
    pwrw_supply_kv_t kv = {.vbus_present = true, .total_s = 7321u, .start_rtc_epoch_s = 1798190400LL};
    uint8_t raw[PWRW_SUPPLY_KV_SIZE];
    CHECK_EQ_INT(pwrw_supply_kv_encode(&kv, raw, sizeof(raw)), PWRW_SUPPLY_KV_SIZE);
    pwrw_supply_kv_t dec;
    memset(&dec, 0, sizeof(dec));
    CHECK(pwrw_supply_kv_decode(raw, sizeof(raw), &dec));
    CHECK(dec.vbus_present);
    CHECK_EQ_INT(dec.total_s, 7321u);
    CHECK(dec.start_rtc_epoch_s == 1798190400LL);

    kv.vbus_present = false;
    kv.total_s = 0u;
    kv.start_rtc_epoch_s = -1;
    CHECK_EQ_INT(pwrw_supply_kv_encode(&kv, raw, sizeof(raw)), PWRW_SUPPLY_KV_SIZE);
    CHECK(pwrw_supply_kv_decode(raw, sizeof(raw), &dec));
    CHECK(!dec.vbus_present);
    CHECK_EQ_INT(dec.total_s, 0u);
    CHECK_EQ_INT(dec.start_rtc_epoch_s, -1);

    raw[5] ^= 0x40u;
    CHECK(!pwrw_supply_kv_decode(raw, sizeof(raw), &dec));
    raw[5] ^= 0x40u;
    raw[3] |= 0x80u;
    // flags 高位非 0 拒绝（同时 CRC 也会变，双重校验）
    CHECK(!pwrw_supply_kv_decode(raw, sizeof(raw), &dec));
    raw[3] &= 0x01u;
    CHECK(!pwrw_supply_kv_decode(raw, sizeof(raw) - 1u, &dec));
    CHECK_EQ_INT(pwrw_supply_kv_encode(&kv, raw, sizeof(raw) - 1u), 0u);
}

int main(void)
{
    RUN_TEST(test_format_helpers_and_small_buffers);
    RUN_TEST(test_supply_classify_truth_table);
    RUN_TEST(test_card_priorities_and_exact_strings);
    RUN_TEST(test_supply_timer_edges_persist_restore_wrap);
    RUN_TEST(test_health_four_grades_and_noise_immunity);
    RUN_TEST(test_boot_time_label_local_days);
    RUN_TEST(test_review_cache_refresh_due_cross_day);
    RUN_TEST(test_supply_kv_roundtrip_and_crc_reject);
    return test_report();
}
