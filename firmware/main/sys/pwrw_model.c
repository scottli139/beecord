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
    if (in->rail_fix_fail > 0u || in->consec_sample_errs >= 3u) {
        return PWRW_HEALTH_FAIL;
    }
    if (in->i2c_resync_fail > 0u) {
        return in->consec_sample_errs == 0u ? PWRW_HEALTH_RECOVERED : PWRW_HEALTH_FAIL;
    }
    if (in->rail_drift_events > 0u || in->adc_repair_count > 0u) {
        return PWRW_HEALTH_RECOVERED;
    }
    return PWRW_HEALTH_OK;
}

static void civil_from_days(int64_t z, unsigned *month, unsigned *day)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const uint32_t doe = (uint32_t)(z - era * 146097);
    const uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint32_t mp = (5u * doy + 2u) / 153u;
    *day = (unsigned)(doy - (153u * mp + 2u) / 5u + 1u);
    *month = (unsigned)(mp < 10u ? mp + 3u : mp - 9u);
}

size_t pwrw_format_boot_time_label(int64_t boot_rtc_epoch_s, bool rtc_valid, uint32_t seq,
                                   int64_t now_rtc_epoch_s, bool now_rtc_valid,
                                   char *out, size_t cap)
{
    if (out == NULL || cap == 0u) {
        return 0u;
    }
    out[0] = '\0';
    int n = -1;
    if (!rtc_valid || boot_rtc_epoch_s < 0) {
        n = snprintf(out, cap, "启动 #%u", (unsigned)seq);
    } else {
        const int64_t bdays = boot_rtc_epoch_s / 86400;
        const uint32_t sod = (uint32_t)(boot_rtc_epoch_s - bdays * 86400);
        const unsigned hh = (unsigned)(sod / 3600u);
        const unsigned mm = (unsigned)((sod % 3600u) / 60u);
        if (now_rtc_valid && now_rtc_epoch_s >= 0) {
            const int64_t ndays = now_rtc_epoch_s / 86400;
            const int64_t diff = ndays - bdays;
            if (diff == 0) {
                n = snprintf(out, cap, "今天 %02u:%02u", hh, mm);
            } else if (diff == 1) {
                n = snprintf(out, cap, "昨天 %02u:%02u", hh, mm);
            }
        }
        if (n < 0) {
            unsigned mon = 0u, day = 0u;
            civil_from_days(bdays, &mon, &day);
            n = snprintf(out, cap, "%02u-%02u %02u:%02u", mon, day, hh, mm);
        }
    }
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0u;
    }
    return (size_t)n;
}

bool pwrw_review_cache_refresh_due(const pwrw_review_refresh_input_t *in)
{
    if (in == NULL) {
        return false;
    }
    if (!in->review_ready || in->next_seq != in->last_next_seq) {
        return true;
    }
    if (in->now_s < 60u && (uint32_t)(in->now_s - in->last_try_s) >= 5u) {
        return true;
    }
    if (in->now_rtc_valid != in->cached_rtc_valid) {
        return true;
    }
    if (in->now_rtc_valid) {
        if (in->cached_rtc_epoch_s < 0 || in->now_rtc_epoch_s < 0) {
            return true;
        }
        if (in->now_rtc_epoch_s / 86400 != in->cached_rtc_epoch_s / 86400) {
            return true;
        }
    }
    return false;
}

static uint16_t crc16_ccitt_false(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (unsigned b = 0u; b < 8u; ++b) {
            crc = (crc & 0x8000u) != 0u ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

size_t pwrw_supply_kv_encode(const pwrw_supply_kv_t *kv, uint8_t *out, size_t cap)
{
    if (kv == NULL || out == NULL || cap < PWRW_SUPPLY_KV_SIZE) {
        return 0u;
    }
    memset(out, 0, PWRW_SUPPLY_KV_SIZE);
    out[0] = 'P';
    out[1] = 'I';
    out[2] = 1u;
    out[3] = kv->vbus_present ? 1u : 0u;
    out[4] = (uint8_t)(kv->total_s & 0xFFu);
    out[5] = (uint8_t)((kv->total_s >> 8) & 0xFFu);
    out[6] = (uint8_t)((kv->total_s >> 16) & 0xFFu);
    out[7] = (uint8_t)((kv->total_s >> 24) & 0xFFu);
    const uint64_t ep = (uint64_t)kv->start_rtc_epoch_s;
    for (unsigned i = 0u; i < 8u; ++i) {
        out[8u + i] = (uint8_t)((ep >> (8u * i)) & 0xFFu);
    }
    const uint16_t crc = crc16_ccitt_false(out, 18u);
    out[18] = (uint8_t)(crc & 0xFFu);
    out[19] = (uint8_t)((crc >> 8) & 0xFFu);
    return PWRW_SUPPLY_KV_SIZE;
}

bool pwrw_supply_kv_decode(const uint8_t *data, size_t len, pwrw_supply_kv_t *out)
{
    if (data == NULL || out == NULL || len != PWRW_SUPPLY_KV_SIZE) {
        return false;
    }
    if (data[0] != 'P' || data[1] != 'I' || data[2] != 1u || (data[3] & 0xFEu) != 0u ||
        data[16] != 0u || data[17] != 0u) {
        return false;
    }
    const uint16_t crc = (uint16_t)((uint16_t)data[18] | ((uint16_t)data[19] << 8));
    if (crc != crc16_ccitt_false(data, 18u)) {
        return false;
    }
    uint32_t total_s = 0u;
    for (unsigned i = 0u; i < 4u; ++i) {
        total_s |= (uint32_t)data[4u + i] << (8u * i);
    }
    uint64_t ep = 0u;
    for (unsigned i = 0u; i < 8u; ++i) {
        ep |= (uint64_t)data[8u + i] << (8u * i);
    }
    out->vbus_present = (data[3] & 1u) != 0u;
    out->total_s = total_s;
    out->start_rtc_epoch_s = (int64_t)ep;
    return true;
}
