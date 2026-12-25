#include "pwrw_model.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    size_t n = src != NULL ? strlen(src) : 0u;
    if (n >= cap) {
        n = cap - 1u;
    }
    if (n > 0u) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static size_t write_fmt(char *buf, size_t cap, const char *fmt, ...)
{
    if (buf == NULL || cap == 0u) {
        return 0u;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap) {
        buf[0] = '\0';
        return 0u;
    }
    return (size_t)n;
}

size_t pwrw_fmt_mv(uint16_t mv, char *buf, size_t cap)
{
    return write_fmt(buf, cap, "%u.%02u V", (unsigned)(mv / 1000u), (unsigned)(mv % 1000u / 10u));
}

size_t pwrw_fmt_test_min_cn(uint32_t sec, char *buf, size_t cap)
{
    const uint32_t m = sec / 60u;
    const uint32_t s = sec % 60u;
    if (m > 0u && s > 0u) {
        return write_fmt(buf, cap, "%u 分 %u 秒", (unsigned)m, (unsigned)s);
    }
    if (m > 0u) {
        return write_fmt(buf, cap, "%u 分钟", (unsigned)m);
    }
    return write_fmt(buf, cap, "%u 秒", (unsigned)s);
}

size_t pwrw_fmt_supply_dur_cn(uint32_t sec, char *buf, size_t cap)
{
    if (sec < 60u) {
        return write_fmt(buf, cap, "%u 秒", (unsigned)sec);
    }
    if (sec < 3600u) {
        return write_fmt(buf, cap, "%u 分", (unsigned)(sec / 60u));
    }
    const uint32_t h = sec / 3600u;
    const uint32_t m = (sec % 3600u) / 60u;
    if (sec < 10u * 3600u) {
        return write_fmt(buf, cap, "%u 小时 %u 分", (unsigned)h, (unsigned)m);
    }
    return write_fmt(buf, cap, "%u 小时", (unsigned)h);
}

pwrw_supply_mode_t pwrw_supply_classify(const pwrw_supply_input_t *in)
{
    if (in == NULL || !in->vbus_present) {
        return PWRW_SUPPLY_BATTERY;
    }
    if (in->charging) {
        return PWRW_SUPPLY_CHARGING;
    }
    if ((in->pct_known && in->pct >= PWRW_USB_FULL_PCT) ||
        (in->vbat_valid && in->vbat_mv >= PWRW_USB_FULL_VBAT_MV)) {
        return PWRW_SUPPLY_USB_FULL;
    }
    return PWRW_SUPPLY_USB_IDLE;
}

int pwrw_card_build(const pwrw_card_input_t *in, pwrw_card_view_t *out)
{
    if (in == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    const bool known = in->supply.pct_known && in->supply.pct <= 100u;
    const uint8_t pct = known ? in->supply.pct : PWRW_PCT_UNKNOWN;
    out->bar_pct = known ? pct : 0u;
    if (known) {
        (void)write_fmt(out->big, sizeof(out->big), "%u%%", (unsigned)pct);
    } else {
        copy_text(out->big, sizeof(out->big), "--%");
    }

    const pwrw_supply_mode_t mode = pwrw_supply_classify(&in->supply);

    // 1. 体检运行中优先展示进度。
    if (in->test_running) {
        char dur[32];
        (void)pwrw_fmt_test_min_cn(in->test_remain_s, dur, sizeof(dur));
        out->state = PWRW_CARD_STATE_TEST_RUNNING;
        out->badge = PWRW_BADGE_BLUE;
        out->target = PWRW_CARD_TARGET_TEST;
        copy_text(out->pill, sizeof(out->pill), "体检");
        copy_text(out->sub, sizeof(out->sub), "待机体检中");
        (void)write_fmt(out->desc, sizeof(out->desc), "剩余 %s · 点按查看", dur);
        return 0;
    }

    // 2. 未读异常复盘。
    if (in->has_unread_review) {
        pwrw_review_input_t rin;
        memset(&rin, 0, sizeof(rin));
        pwrw_review_result_t rres;
        memset(&rres, 0, sizeof(rres));
        rres.cls = in->review_class;
        rres.has_aligned_pre_power = in->review_has_vbat;
        rres.pre_vbat_mv = in->review_vbat_mv;
        out->state = PWRW_CARD_STATE_REVIEW;
        out->badge = PWRW_BADGE_AMBER;
        out->target = PWRW_CARD_TARGET_REVIEW;
        copy_text(out->pill, sizeof(out->pill), "复盘");
        pwrw_review_card_text(&rin, &rres, out->sub, sizeof(out->sub), out->desc, sizeof(out->desc));
        return 0;
    }

    // 3. 电量未知。
    if (!known) {
        out->state = PWRW_CARD_STATE_UNKNOWN;
        out->badge = PWRW_BADGE_BLUE;
        out->target = PWRW_CARD_TARGET_PWR;
        copy_text(out->pill, sizeof(out->pill), "电量");
        copy_text(out->sub, sizeof(out->sub), "读数暂不可用");
        copy_text(out->desc, sizeof(out->desc), "采样异常 · 恢复后自动更新");
        return 0;
    }

    // 4. 低电预警（展示口径 <15% 且纯电池）。
    if (mode == PWRW_SUPPLY_BATTERY && pct < PWRW_LOW_PCT_DISPLAY) {
        out->state = PWRW_CARD_STATE_LOW;
        out->badge = PWRW_BADGE_AMBER;
        out->target = PWRW_CARD_TARGET_PWR;
        copy_text(out->pill, sizeof(out->pill), "低电");
        copy_text(out->sub, sizeof(out->sub), "电量偏低");
        copy_text(out->desc, sizeof(out->desc), "请接电源 · 低于 10% 将停录");
        return 0;
    }

    // 5～7. USB 充电 / USB 已接未充电 / 常态电池。
    out->target = PWRW_CARD_TARGET_PWR;
    if (mode == PWRW_SUPPLY_CHARGING) {
        char dur[32];
        char mv[16];
        char line[64];
        (void)pwrw_fmt_test_min_cn(in->battery_interval_s, dur, sizeof(dur));
        if (in->supply.vbat_valid) {
            (void)pwrw_fmt_mv(in->supply.vbat_mv, mv, sizeof(mv));
        } else {
            copy_text(mv, sizeof(mv), "--");
        }
        (void)snprintf(line, sizeof(line), "USB 充电 %s · %s", dur, mv);
        out->state = PWRW_CARD_STATE_CHARGING;
        out->badge = PWRW_BADGE_BLUE;
        copy_text(out->pill, sizeof(out->pill), "充电");
        copy_text(out->sub, sizeof(out->sub), "充电中");
        copy_text(out->desc, sizeof(out->desc), line);
    } else if (mode == PWRW_SUPPLY_USB_FULL || mode == PWRW_SUPPLY_USB_IDLE) {
        out->state = PWRW_CARD_STATE_USB_IDLE;
        out->badge = PWRW_BADGE_BLUE;
        copy_text(out->pill, sizeof(out->pill), "USB");
        copy_text(out->sub, sizeof(out->sub), "USB 供电");
        copy_text(out->desc, sizeof(out->desc),
                  mode == PWRW_SUPPLY_USB_FULL ? "满充停充 · 正在用 USB 供电" : "已接 USB · 暂未充电");
    } else {
        char dur[32];
        char line[64];
        (void)pwrw_fmt_supply_dur_cn(in->battery_interval_s, dur, sizeof(dur));
        (void)snprintf(line, sizeof(line), "已用电池 %s", dur);
        out->state = PWRW_CARD_STATE_BATTERY;
        out->badge = PWRW_BADGE_BLUE;
        copy_text(out->pill, sizeof(out->pill), "电量");
        copy_text(out->sub, sizeof(out->sub), "电池供电");
        copy_text(out->desc, sizeof(out->desc), line);
    }
    return 0;
}

void pwrw_supply_timer_reset(pwrw_supply_timer_t *t, bool vbus_present, uint32_t now_uptime_s)
{
    if (t == NULL) {
        return;
    }
    t->vbus_present = vbus_present;
    t->start_uptime_s = now_uptime_s;
    t->base_s = 0u;
}

uint32_t pwrw_supply_timer_feed(pwrw_supply_timer_t *t, bool vbus_present, uint32_t now_uptime_s)
{
    if (t == NULL) {
        return 0u;
    }
    if (vbus_present != t->vbus_present) {
        t->vbus_present = vbus_present;
        t->start_uptime_s = now_uptime_s;
        t->base_s = 0u;
    }
    return t->base_s + (uint32_t)(now_uptime_s - t->start_uptime_s);
}

void pwrw_supply_timer_persist(const pwrw_supply_timer_t *t, uint32_t now_uptime_s,
                               bool *saved_vbus, uint32_t *saved_total_s)
{
    if (t == NULL) {
        return;
    }
    if (saved_vbus != NULL) {
        *saved_vbus = t->vbus_present;
    }
    if (saved_total_s != NULL) {
        *saved_total_s = t->base_s + (uint32_t)(now_uptime_s - t->start_uptime_s);
    }
}

bool pwrw_supply_timer_restore(pwrw_supply_timer_t *t, bool saved_valid, bool saved_vbus,
                               uint32_t saved_total_s, bool now_vbus, uint32_t now_uptime_s)
{
    if (t == NULL) {
        return false;
    }
    if (saved_valid && saved_vbus == now_vbus) {
        t->vbus_present = now_vbus;
        t->start_uptime_s = now_uptime_s;
        t->base_s = saved_total_s;
        return true;
    }
    pwrw_supply_timer_reset(t, now_vbus, now_uptime_s);
    return false;
}

pwrw_health_t pwrw_health_eval(const pwrw_health_input_t *in)
{
    if (in == NULL || !in->pct_known) {
        return PWRW_HEALTH_UNKNOWN;
    }
    if (in->rail_fix_fail > 0u || in->i2c_resync_fail > 0u || in->consec_sample_errs >= 3u) {
        return PWRW_HEALTH_FAIL;
    }
    if (in->rail_drift_events > 0u || in->adc_repair_count > 0u) {
        return PWRW_HEALTH_RECOVERED;
    }
    return PWRW_HEALTH_OK;
}
