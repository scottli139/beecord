#include <stdio.h>
#include <string.h>

#include "../main/sys/pwrw_review.h"
#include "test.h"

static pwrw_review_input_t base_input(void)
{
    pwrw_review_input_t in;
    memset(&in, 0, sizeof(in));
    in.seq = 391;
    in.reset_reason = PWRW_RESET_POWERON;
    in.expected_manual_poweroff = false;
    in.rtc_valid = true;
    in.boot_rtc_epoch_s = 1798189745;
    in.incident_valid = true;
    in.incident_vbat_valid = true;
    in.incident_vbat_mv = 4146;
    in.incident_pct = 93;
    in.incident_uptime_s = 7 * 3600 + 42 * 60;
    in.incident_rtc_valid = true;
    in.incident_rtc_epoch_s = in.boot_rtc_epoch_s - 120;
    in.coredump_present = true;
    (void)snprintf(in.panic_reason, sizeof(in.panic_reason),
                   "***ERROR*** A stack overflow in task ui_task has been detected.");
    (void)snprintf(in.exc_task, sizeof(in.exc_task), "ui_task");
    (void)snprintf(in.time_label, sizeof(in.time_label), "今天 08:42");
    in.cur_vbat_valid = true;
    in.cur_vbat_mv = 4150;
    in.cur_pct = 93;
    in.cur_vbus_good = true;
    in.cur_vbus_mv = 4960;
    return in;
}

static void test_truth_table_classes_and_flags(void)
{
    pwrw_review_result_t r;

    pwrw_review_input_t in = base_input();
    in.expected_manual_poweroff = true;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_NORMAL);
    CHECK(!r.trigger_unread_card);
    CHECK(!pwrw_review_is_unread(&r, in.seq, 0));
    pwrw_review_view_t view;
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), -1);

    in = base_input();
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_LOSS);
    CHECK(r.trigger_unread_card);
    CHECK(r.has_aligned_pre_power);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_AMPLE);

    in.reset_reason = PWRW_RESET_BROWNOUT;
    in.incident_vbat_mv = 3440;
    in.incident_pct = 6;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_LOWVOLT);
    CHECK(r.trigger_unread_card);

    in = base_input();
    in.reset_reason = PWRW_RESET_PANIC;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_PANIC);
    CHECK(r.trigger_unread_card);
    CHECK(r.stack_overflow);

    in.reset_reason = PWRW_RESET_INT_WDT;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_PANIC);
    in.reset_reason = PWRW_RESET_TASK_WDT;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_PANIC);
    in.reset_reason = PWRW_RESET_WDT;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_PANIC);

    in = base_input();
    in.reset_reason = PWRW_RESET_USB;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_USB);
    CHECK(!r.trigger_unread_card);
    CHECK(!pwrw_review_is_unread(&r, 1000, 1));

    in.reset_reason = PWRW_RESET_SW;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_SW_RESET);
    CHECK(!r.trigger_unread_card);

    const uint8_t unknown_reasons[] = {0u, 2u, 8u, 10u, 12u, 13u, 14u, 15u, 255u};
    for (size_t i = 0; i < sizeof(unknown_reasons) / sizeof(unknown_reasons[0]); ++i) {
        in.reset_reason = unknown_reasons[i];
        pwrw_review_classify(&in, &r);
        CHECK_EQ_INT(r.cls, PWRW_REVIEW_UNKNOWN_RESET);
        CHECK(!r.trigger_unread_card);
    }
}

static void test_threshold_gradients_for_unexpected_poweron(void)
{
    pwrw_review_result_t r;

    // <3600 mV 的非预期 POWERON 归 lowvolt（即使不是 BROWNOUT 复位码）。
    pwrw_review_input_t in = base_input();
    in.incident_vbat_mv = 3599;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_LOWVOLT);
    CHECK(r.trigger_unread_card);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_LOW);

    // 3600..3699 mV 仍是 loss 类，但详情给偏低提示。
    in.incident_vbat_mv = 3600;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_LOSS);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_LOW);
    in.incident_vbat_mv = 3699;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_LOSS);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_LOW);

    // >=3700 mV 走充足文案。
    in.incident_vbat_mv = 3700;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_AMPLE);
}

static void test_time_alignment_and_sample_validity(void)
{
    pwrw_review_result_t r;
    pwrw_review_input_t in = base_input();

    // 恰好 24h 对齐，超过 1s 不对齐。
    in.incident_rtc_epoch_s = in.boot_rtc_epoch_s - PWRW_REVIEW_MAX_ALIGN_GAP_S;
    pwrw_review_classify(&in, &r);
    CHECK(r.has_aligned_pre_power);
    in.incident_rtc_epoch_s = in.boot_rtc_epoch_s - PWRW_REVIEW_MAX_ALIGN_GAP_S - 1;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);
    CHECK_EQ_INT(r.hint, PWRW_LOSS_HINT_NO_DATA);

    // 事故时间晚于上电时间不对齐（陈旧槽不能误配到本次）。
    in.incident_rtc_epoch_s = in.boot_rtc_epoch_s + 1;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);

    // RTC 无效时不对齐。
    in = base_input();
    in.rtc_valid = false;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);
    in = base_input();
    in.incident_rtc_valid = false;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);

    // incident_valid=false 或 vbat_valid=false 不对齐。
    in = base_input();
    in.incident_valid = false;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);
    in = base_input();
    in.incident_vbat_valid = false;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);

    // VBAT 异常超范围不对齐。
    in.incident_vbat_mv = 6000;
    pwrw_review_classify(&in, &r);
    CHECK(!r.has_aligned_pre_power);

    // 电压对齐但电量字节 >100：电压有效、电量降级 --。
    in = base_input();
    in.incident_pct = 255;
    pwrw_review_classify(&in, &r);
    CHECK(r.has_aligned_pre_power);
    CHECK(!r.pre_pct_valid);
    pwrw_review_view_t view;
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[1].val, "4.14 V") == 0);
    CHECK(strcmp(view.rows[2].val, "--") == 0);
}

static void test_loss_view_exact_and_degraded_texts(void)
{
    pwrw_review_input_t in = base_input();
    pwrw_review_result_t r;
    pwrw_review_view_t view;
    char sub[40];
    char desc[64];

    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK_EQ_INT(view.badge_tone, PWRW_TONE_WARN);
    CHECK(strcmp(view.badge_label, "非预期断电") == 0);
    CHECK(strcmp(view.title, "上次发生了意外断电") == 0);
    CHECK(strcmp(view.desc, "设备经历了一次非人为操作的断电后再上电。断电前电池仍有充足电量，多见于电池接触瞬断或外部供电瞬断。") == 0);
    CHECK(strcmp(view.rows[0].key, "恢复开机时间") == 0);
    CHECK(strcmp(view.rows[0].val, "今天 08:42") == 0);
    CHECK(strcmp(view.rows[1].key, "断电前电池电压") == 0);
    CHECK(strcmp(view.rows[1].val, "4.14 V") == 0);
    CHECK(strcmp(view.rows[2].val, "93%") == 0);
    CHECK(strcmp(view.rows[3].key, "断电前持续运行") == 0);
    CHECK(strcmp(view.rows[3].val, "7 小时 42 分") == 0);
    CHECK(strcmp(view.note, "注：电压为断电前最后落盘值（常规最多滞后约 30 秒）") == 0);

    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(sub, "上次意外断电") == 0);
    CHECK(strcmp(desc, "断电前 4.14V · 点按查看") == 0);

    // 无 time_label 回退 #seq。
    in.time_label[0] = '\0';
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[0].val, "启动 #391") == 0);

    // 偏低分支文案与无样本降级。
    in = base_input();
    in.incident_vbat_mv = 3650;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strstr(view.desc, "断电前电池电压已偏低") != NULL);

    in = base_input();
    in.incident_rtc_epoch_s = in.boot_rtc_epoch_s + 100;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[1].val, "--") == 0);
    CHECK(strstr(view.desc, "未找到时间可对齐") != NULL);
    CHECK(strcmp(view.note, "注：事故样本缺失或时间不可对齐，未显示具体电压") == 0);
    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(desc, "点按查看断电详情") == 0);
}

static void test_lowvolt_panic_usb_views(void)
{
    pwrw_review_input_t in = base_input();
    pwrw_review_result_t r;
    pwrw_review_view_t view;
    char sub[40];
    char desc[64];

    in.reset_reason = PWRW_RESET_BROWNOUT;
    in.incident_vbat_mv = 3440;
    in.incident_pct = 6;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK_EQ_INT(view.badge_tone, PWRW_TONE_DANGER);
    CHECK(strcmp(view.badge_label, "低电压关机") == 0);
    CHECK(strcmp(view.title, "上次因电池电量过低关机") == 0);
    CHECK(strcmp(view.rows[1].val, "3.44 V") == 0);
    CHECK(strcmp(view.rows[2].val, "6%") == 0);
    CHECK(strcmp(view.rows[3].key, "保护机制") == 0);
    CHECK(strcmp(view.rows[3].val, "低电压确认保护已触发") == 0);
    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(sub, "低电压关机") == 0);
    CHECK(strcmp(desc, "断电前 3.44V · 请充电后使用") == 0);

    in = base_input();
    in.incident_valid = false;
    in.reset_reason = PWRW_RESET_BROWNOUT;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[1].val, "--") == 0);
    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(desc, "低电保护关机 · 请充电后使用") == 0);

    // panic：栈溢出映射与非栈溢出映射、任务名缺失与转储缺失。
    in = base_input();
    in.reset_reason = PWRW_RESET_PANIC;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK_EQ_INT(view.badge_tone, PWRW_TONE_DANGER);
    CHECK(strcmp(view.badge_label, "系统异常") == 0);
    CHECK(strcmp(view.title, "上次固件异常中止后自动重启") == 0);
    CHECK(strcmp(view.rows[1].val, "程序栈空间溢出") == 0);
    CHECK(strcmp(view.rows[2].val, "ui_task") == 0);
    CHECK(strcmp(view.rows[3].val, "已保存 · 导出时包含") == 0);
    CHECK(strcmp(view.note, "注：指令地址、原始异常码与 ELF 哈希均写入诊断包 manifest") == 0);
    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(sub, "上次异常重启") == 0);
    CHECK(strcmp(desc, "系统异常已恢复 · 点按查看") == 0);

    (void)snprintf(in.panic_reason, sizeof(in.panic_reason), "Guru Meditation Error: Core 0 panic'ed (Store access fault)");
    in.exc_task[0] = '\0';
    in.coredump_present = false;
    pwrw_review_classify(&in, &r);
    CHECK(!r.stack_overflow);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[1].val, "固件异常中止") == 0);
    CHECK(strcmp(view.rows[2].val, "--") == 0);
    CHECK(strcmp(view.rows[3].val, "未检测到有效转储") == 0);

    // 大小写不敏感栈溢出匹配。
    (void)snprintf(in.panic_reason, sizeof(in.panic_reason), "A STACK OVERFLOW detected");
    pwrw_review_classify(&in, &r);
    CHECK(r.stack_overflow);

    // USB 详情文案与当时电压行。
    in = base_input();
    in.reset_reason = PWRW_RESET_USB;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK_EQ_INT(view.badge_tone, PWRW_TONE_BLUE);
    CHECK(strcmp(view.badge_label, "USB 复位") == 0);
    CHECK(strcmp(view.title, "上次由 USB 主机侧触发重启") == 0);
    CHECK(strcmp(view.rows[1].val, "USB 接口复位（非掉电）") == 0);
    CHECK(strcmp(view.rows[2].val, "4.15 V（93%）") == 0);
    CHECK(strcmp(view.rows[3].val, "正常（约 4.96 V）") == 0);
    CHECK(strcmp(view.note, "注：此类复位常见于串口工具或刷写，与电池电量无关") == 0);
    pwrw_review_card_text(&in, &r, sub, sizeof(sub), desc, sizeof(desc));
    CHECK(strcmp(sub, "USB 触发重启") == 0);
    CHECK(strcmp(desc, "非电池掉电 · 点按查看详情") == 0);

    in.cur_vbus_good = false;
    in.cur_vbat_valid = false;
    pwrw_review_classify(&in, &r);
    CHECK_EQ_INT(pwrw_review_build_view(&in, &r, &view), 0);
    CHECK(strcmp(view.rows[2].val, "--") == 0);
    CHECK(strcmp(view.rows[3].val, "--") == 0);
}

static void test_ack_sequence_and_buffer_safety(void)
{
    pwrw_review_input_t in = base_input();
    pwrw_review_result_t r;
    pwrw_review_classify(&in, &r);

    CHECK(pwrw_review_is_unread(&r, 10, 9));
    CHECK(!pwrw_review_is_unread(&r, 10, 10));
    CHECK(!pwrw_review_is_unread(&r, 9, 10));
    // uint32 回绕：(uint32)(1 - 0xFFFFFFFE) == 3 > 0。
    CHECK(pwrw_review_is_unread(&r, 1u, 0xFFFFFFFEu));

    // 极小缓冲不越界且保持 NUL 结尾。
    char tiny_sub[4];
    char tiny_desc[5];
    memset(tiny_sub, 'X', sizeof(tiny_sub));
    memset(tiny_desc, 'Y', sizeof(tiny_desc));
    pwrw_review_card_text(&in, &r, tiny_sub, sizeof(tiny_sub), tiny_desc, sizeof(tiny_desc));
    CHECK(tiny_sub[sizeof(tiny_sub) - 1] == '\0');
    CHECK(tiny_desc[sizeof(tiny_desc) - 1] == '\0');
    pwrw_review_card_text(&in, &r, NULL, 0, NULL, 0);
    CHECK(pwrw_review_build_view(NULL, &r, NULL) == -1);

    pwrw_review_classify(NULL, &r);
    CHECK_EQ_INT(r.cls, PWRW_REVIEW_UNKNOWN_RESET);
    CHECK(!r.trigger_unread_card);
    pwrw_review_classify(&in, NULL);
    pwrw_review_card_text(&in, NULL, tiny_sub, sizeof(tiny_sub), tiny_desc, sizeof(tiny_desc));
}

int main(void)
{
    RUN_TEST(test_truth_table_classes_and_flags);
    RUN_TEST(test_threshold_gradients_for_unexpected_poweron);
    RUN_TEST(test_time_alignment_and_sample_validity);
    RUN_TEST(test_loss_view_exact_and_degraded_texts);
    RUN_TEST(test_lowvolt_panic_usb_views);
    RUN_TEST(test_ack_sequence_and_buffer_safety);
    return test_report();
}
