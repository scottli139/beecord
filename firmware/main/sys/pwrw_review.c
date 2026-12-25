#include "pwrw_review.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void set_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1u;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c;
}

static bool contains_ci(const char *hay, const char *needle)
{
    if (hay == NULL || needle == NULL || needle[0] == '\0') {
        return false;
    }
    const size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t i = 0u;
        while (i < nlen && p[i] != '\0' && ascii_lower((unsigned char)p[i]) == ascii_lower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static void fmt_mv_spaced(char *buf, size_t cap, uint16_t mv)
{
    (void)snprintf(buf, cap, "%u.%02u V", (unsigned)(mv / 1000u), (unsigned)(mv % 1000u / 10u));
}

static size_t fmt_dur_hm_cn(uint32_t sec, char *buf, size_t cap)
{
    const uint32_t h = sec / 3600u;
    const uint32_t m = (sec % 3600u) / 60u;
    int n;
    if (sec < 60u) {
        n = snprintf(buf, cap, "%u 秒", (unsigned)sec);
    } else if (h == 0u) {
        n = snprintf(buf, cap, "%u 分", (unsigned)m);
    } else if (sec < 10u * 3600u) {
        n = snprintf(buf, cap, "%u 小时 %u 分", (unsigned)h, (unsigned)m);
    } else {
        n = snprintf(buf, cap, "%u 小时", (unsigned)h);
    }
    return n > 0 ? (size_t)n : 0u;
}

static void set_kv(pwrw_kv_row_t *row, const char *key, const char *val)
{
    set_text(row->key, sizeof(row->key), key);
    set_text(row->val, sizeof(row->val), val);
}

static void set_kv_fmt(pwrw_kv_row_t *row, const char *key, const char *fmt, ...)
{
    char tmp[96];
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    tmp[sizeof(tmp) - 1u] = '\0';
    set_text(row->key, sizeof(row->key), key);
    set_text(row->val, sizeof(row->val), tmp);
}

void pwrw_review_classify(const pwrw_review_input_t *in, pwrw_review_result_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->cls = PWRW_REVIEW_UNKNOWN_RESET;
    out->hint = PWRW_LOSS_HINT_NONE;
    if (in == NULL) {
        return;
    }

    bool pre_ok = false;
    uint16_t pre_mv = 0u;
    uint8_t pre_pct = 0u;
    uint32_t pre_up = 0u;
    bool pre_pct_ok = false;
    if (in->incident_valid && in->incident_vbat_valid &&
        in->incident_vbat_mv >= 2500u && in->incident_vbat_mv <= 5000u) {
        bool time_aligned = false;
        if (in->rtc_valid && in->incident_rtc_valid &&
            in->boot_rtc_epoch_s >= 0 && in->incident_rtc_epoch_s >= 0 &&
            in->incident_rtc_epoch_s <= in->boot_rtc_epoch_s) {
            time_aligned = (in->boot_rtc_epoch_s - in->incident_rtc_epoch_s) <= PWRW_REVIEW_MAX_ALIGN_GAP_S;
        }
        if (time_aligned) {
            pre_ok = true;
            pre_mv = in->incident_vbat_mv;
            pre_pct_ok = (in->incident_pct <= 100u);
            pre_pct = in->incident_pct;
            pre_up = in->incident_uptime_s;
        }
    }

    switch (in->reset_reason) {
    case PWRW_RESET_POWERON:
        if (in->expected_manual_poweroff) {
            out->cls = PWRW_REVIEW_NORMAL;
        } else if (pre_ok && pre_mv < PWRW_REVIEW_LOWVOLT_MV) {
            out->cls = PWRW_REVIEW_LOWVOLT;
        } else {
            out->cls = PWRW_REVIEW_LOSS;
        }
        break;
    case PWRW_RESET_BROWNOUT:
        out->cls = PWRW_REVIEW_LOWVOLT;
        break;
    case PWRW_RESET_PANIC:
    case PWRW_RESET_INT_WDT:
    case PWRW_RESET_TASK_WDT:
    case PWRW_RESET_WDT:
        out->cls = PWRW_REVIEW_PANIC;
        break;
    case PWRW_RESET_USB:
        out->cls = PWRW_REVIEW_USB;
        break;
    case PWRW_RESET_SW:
        out->cls = PWRW_REVIEW_SW_RESET;
        break;
    default:
        out->cls = PWRW_REVIEW_UNKNOWN_RESET;
        break;
    }

    out->trigger_unread_card = (out->cls == PWRW_REVIEW_LOSS ||
                                out->cls == PWRW_REVIEW_LOWVOLT ||
                                out->cls == PWRW_REVIEW_PANIC);
    if (out->cls == PWRW_REVIEW_LOSS || out->cls == PWRW_REVIEW_LOWVOLT) {
        out->has_aligned_pre_power = pre_ok;
        out->pre_vbat_mv = pre_mv;
        out->pre_pct_valid = pre_pct_ok;
        out->pre_pct = pre_pct;
        out->pre_uptime_s = pre_up;
    }

    if (out->cls == PWRW_REVIEW_LOWVOLT) {
        out->hint = PWRW_LOSS_HINT_LOW;
    } else if (out->cls == PWRW_REVIEW_LOSS) {
        if (!out->has_aligned_pre_power) {
            out->hint = PWRW_LOSS_HINT_NO_DATA;
        } else if (out->pre_vbat_mv < PWRW_REVIEW_LOW_HINT_MV) {
            out->hint = PWRW_LOSS_HINT_LOW;
        } else {
            out->hint = PWRW_LOSS_HINT_AMPLE;
        }
    }

    if (out->cls == PWRW_REVIEW_PANIC) {
        out->stack_overflow = contains_ci(in->panic_reason, "stack overflow");
    }
}

bool pwrw_review_is_unread(const pwrw_review_result_t *res, uint32_t seq, uint32_t ack_seq)
{
    if (res == NULL || !res->trigger_unread_card) {
        return false;
    }
    return (int32_t)(seq - ack_seq) > 0;
}

void pwrw_review_card_text(const pwrw_review_input_t *in, const pwrw_review_result_t *res,
                           char *sub_out, size_t sub_cap, char *desc_out, size_t desc_cap)
{
    (void)in;
    const pwrw_review_class_t cls = res != NULL ? res->cls : PWRW_REVIEW_UNKNOWN_RESET;
    char line[80];
    switch (cls) {
    case PWRW_REVIEW_LOSS:
        set_text(sub_out, sub_cap, "上次意外断电");
        if (res != NULL && res->has_aligned_pre_power) {
            (void)snprintf(line, sizeof(line), "断电前 %u.%02uV · 点按查看",
                           (unsigned)(res->pre_vbat_mv / 1000u), (unsigned)(res->pre_vbat_mv % 1000u / 10u));
            set_text(desc_out, desc_cap, line);
        } else {
            set_text(desc_out, desc_cap, "点按查看断电详情");
        }
        break;
    case PWRW_REVIEW_LOWVOLT:
        set_text(sub_out, sub_cap, "低电压关机");
        if (res != NULL && res->has_aligned_pre_power) {
            (void)snprintf(line, sizeof(line), "断电前 %u.%02uV · 请充电后使用",
                           (unsigned)(res->pre_vbat_mv / 1000u), (unsigned)(res->pre_vbat_mv % 1000u / 10u));
            set_text(desc_out, desc_cap, line);
        } else {
            set_text(desc_out, desc_cap, "低电保护关机 · 请充电后使用");
        }
        break;
    case PWRW_REVIEW_PANIC:
        set_text(sub_out, sub_cap, "上次异常重启");
        set_text(desc_out, desc_cap, "系统异常已恢复 · 点按查看");
        break;
    case PWRW_REVIEW_USB:
        set_text(sub_out, sub_cap, "USB 触发重启");
        set_text(desc_out, desc_cap, "非电池掉电 · 点按查看详情");
        break;
    default:
        set_text(sub_out, sub_cap, "");
        set_text(desc_out, desc_cap, "");
        break;
    }
}

int pwrw_review_build_view(const pwrw_review_input_t *in, const pwrw_review_result_t *res,
                           pwrw_review_view_t *out)
{
    if (in == NULL || res == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    char time_buf[32];
    if (in->time_label[0] != '\0') {
        set_text(time_buf, sizeof(time_buf), in->time_label);
    } else {
        (void)snprintf(time_buf, sizeof(time_buf), "启动 #%u", (unsigned)in->seq);
    }

    switch (res->cls) {
    case PWRW_REVIEW_LOSS:
        out->badge_tone = PWRW_TONE_WARN;
        set_text(out->badge_label, sizeof(out->badge_label), "非预期断电");
        set_text(out->title, sizeof(out->title), "上次发生了意外断电");
        if (res->hint == PWRW_LOSS_HINT_LOW) {
            set_text(out->desc, sizeof(out->desc),
                     "设备经历了一次非人为操作的断电后再上电。断电前电池电压已偏低，可能与电量不足或瞬时负载拉低有关，建议检查充电与供电线材。");
        } else if (res->hint == PWRW_LOSS_HINT_NO_DATA) {
            set_text(out->desc, sizeof(out->desc),
                     "设备经历了一次非人为操作的断电后再上电，但未找到时间可对齐的断电前电源样本。建议导出诊断包核对完整启动与电源记录。");
        } else {
            set_text(out->desc, sizeof(out->desc),
                     "设备经历了一次非人为操作的断电后再上电。断电前电池仍有充足电量，多见于电池接触瞬断或外部供电瞬断。");
        }
        set_kv(&out->rows[0], "恢复开机时间", time_buf);
        if (res->has_aligned_pre_power) {
            char vbuf[16];
            fmt_mv_spaced(vbuf, sizeof(vbuf), res->pre_vbat_mv);
            set_kv(&out->rows[1], "断电前电池电压", vbuf);
            if (res->pre_pct_valid) {
                set_kv_fmt(&out->rows[2], "断电前表显电量", "%u%%", (unsigned)res->pre_pct);
            } else {
                set_kv(&out->rows[2], "断电前表显电量", "--");
            }
            char dbuf[32];
            (void)fmt_dur_hm_cn(res->pre_uptime_s, dbuf, sizeof(dbuf));
            set_kv(&out->rows[3], "断电前持续运行", dbuf);
        } else {
            set_kv(&out->rows[1], "断电前电池电压", "--");
            set_kv(&out->rows[2], "断电前表显电量", "--");
            set_kv(&out->rows[3], "断电前持续运行", "--");
        }
        if (res->has_aligned_pre_power) {
            set_text(out->note, sizeof(out->note), "注：电压为断电前最后落盘值（常规最多滞后约 30 秒）");
        } else {
            set_text(out->note, sizeof(out->note), "注：事故样本缺失或时间不可对齐，未显示具体电压");
        }
        return 0;

    case PWRW_REVIEW_LOWVOLT:
        out->badge_tone = PWRW_TONE_DANGER;
        set_text(out->badge_label, sizeof(out->badge_label), "低电压关机");
        set_text(out->title, sizeof(out->title), "上次因电池电量过低关机");
        set_text(out->desc, sizeof(out->desc),
                 "断电前电池已跌至低电保护区。请连接 USB 充电后再开机；若轻度使用也常低电关机，建议导出诊断排查。");
        set_kv(&out->rows[0], "发生时间", time_buf);
        if (res->has_aligned_pre_power) {
            char vbuf[16];
            fmt_mv_spaced(vbuf, sizeof(vbuf), res->pre_vbat_mv);
            set_kv(&out->rows[1], "断电前电池电压", vbuf);
            if (res->pre_pct_valid) {
                set_kv_fmt(&out->rows[2], "断电前表显电量", "%u%%", (unsigned)res->pre_pct);
            } else {
                set_kv(&out->rows[2], "断电前表显电量", "--");
            }
        } else {
            set_kv(&out->rows[1], "断电前电池电压", "--");
            set_kv(&out->rows[2], "断电前表显电量", "--");
        }
        set_kv(&out->rows[3], "保护机制", "低电压确认保护已触发");
        set_text(out->note, sizeof(out->note),
                 res->has_aligned_pre_power ? "注：电压取自断电前最后落盘样本，设备另有低压确认保护"
                                            : "注：事故样本缺失或时间不可对齐，未显示具体电压");
        return 0;

    case PWRW_REVIEW_PANIC:
        out->badge_tone = PWRW_TONE_DANGER;
        set_text(out->badge_label, sizeof(out->badge_label), "系统异常");
        set_text(out->title, sizeof(out->title), "上次固件异常中止后自动重启");
        set_text(out->desc, sizeof(out->desc),
                 "设备检测到严重软件异常并自动重启恢复。崩溃现场已保存在设备转储区，导出诊断时会原样写入 TF 卡供符号解析。");
        set_kv(&out->rows[0], "发生时间", time_buf);
        set_kv(&out->rows[1], "异常原因", res->stack_overflow ? "程序栈空间溢出" : "固件异常中止");
        set_kv(&out->rows[2], "异常任务", in->exc_task[0] != '\0' ? in->exc_task : "--");
        set_kv(&out->rows[3], "崩溃转储文件",
               in->coredump_present ? "已保存 · 导出时包含" : "未检测到有效转储");
        set_text(out->note, sizeof(out->note), "注：指令地址、原始异常码与 ELF 哈希均写入诊断包 manifest");
        return 0;

    case PWRW_REVIEW_USB:
        out->badge_tone = PWRW_TONE_BLUE;
        set_text(out->badge_label, sizeof(out->badge_label), "USB 复位");
        set_text(out->title, sizeof(out->title), "上次由 USB 主机侧触发重启");
        set_text(out->desc, sizeof(out->desc),
                 "该复位类型由电脑串口工具连接、调试器或固件刷写触发，与电池掉电无关。复位时电池与 USB 电压均正常。");
        set_kv(&out->rows[0], "发生时间", time_buf);
        set_kv(&out->rows[1], "复位类型", "USB 接口复位（非掉电）");
        if (in->cur_vbat_valid && in->cur_pct <= 100u) {
            set_kv_fmt(&out->rows[2], "当时电池电压", "%u.%02u V（%u%%）",
                       (unsigned)(in->cur_vbat_mv / 1000u), (unsigned)(in->cur_vbat_mv % 1000u / 10u),
                       (unsigned)in->cur_pct);
        } else {
            set_kv(&out->rows[2], "当时电池电压", "--");
        }
        if (in->cur_vbus_good && in->cur_vbus_mv > 0u && in->cur_vbus_mv <= 10000u) {
            set_kv_fmt(&out->rows[3], "当时 USB 输入", "正常（约 %u.%02u V）",
                       (unsigned)(in->cur_vbus_mv / 1000u), (unsigned)(in->cur_vbus_mv % 1000u / 10u));
        } else {
            set_kv(&out->rows[3], "当时 USB 输入", "--");
        }
        set_text(out->note, sizeof(out->note), "注：此类复位常见于串口工具或刷写，与电池电量无关");
        return 0;

    default:
        return -1;
    }
}
