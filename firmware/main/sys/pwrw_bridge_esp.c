#include "pwrw_bridge_esp.h"
#include "pwrw_test_esp.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_core_dump.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"

#include "audio/buzz_recorder.h"
#include "ble/buzz_cmds.h"
#include "ble/buzz_dl.h"
#include "ota/buzz_fw.h"
#include "storage/buzz_sdcard.h"
#include "sys/diag_esp.h"
#include "sys/diag_history.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#ifdef BEECORD_HAS_METRONOME
#include "metronome/metronome_runtime.h"
#endif

static const char *TAG = "pwrw";

#define PWRW_NVS_NS "bee_diag"
#define PWRW_NVS_ACK_KEY "pwr_rev_ack"
#define PWRW_NVS_KV_KEY "pwr_ival"
#define PWRW_KV_MIN_WRITE_INTERVAL_MS 60000u
#define PWRW_NVS_RETRY_INTERVAL_MS 15000u

// 大缓冲放 PSRAM 静态区，避免占用 power_poll_task 的 6KB 内部 SRAM 栈。
static EXT_RAM_BSS_ATTR pwrw_bridge_snapshot_t s_pub;
static EXT_RAM_BSS_ATTR pwrw_bridge_snapshot_t s_stage;
static EXT_RAM_BSS_ATTR diag_boot_record_t s_boot_arr[DIAG_HISTORY_CAPACITY];
static EXT_RAM_BSS_ATTR diag_esp_power_slot_snap_t s_inc_snap;
static EXT_RAM_BSS_ATTR pwrw_review_input_t s_review_in_base;
static EXT_RAM_BSS_ATTR pwrw_recent_boot_t s_recent_cache[PWRW_BRIDGE_RECENT_CAP];

static portMUX_TYPE s_pub_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_pub_valid;
static uint32_t s_pub_version;

static nvs_handle_t s_nvs;
static uint32_t s_next_nvs_retry_ms;
static bool s_ack_loaded;
static pwrw_supply_timer_t s_timer;
static bool s_timer_inited;
static int64_t s_interval_start_rtc = -1;
static bool s_interval_restored;
static bool s_kv_dirty;
static uint32_t s_last_kv_write_ms;

static volatile uint32_t s_ack_seq;
static volatile bool s_ack_nvs_pending;

static bool s_review_ready;
static uint32_t s_review_seq;
static uint32_t s_last_next_seq_seen;
static uint32_t s_last_review_try_s;
static bool s_cache_rtc_valid;
static int64_t s_cache_rtc_epoch_s = -1;
static pwrw_review_result_t s_review_res_base;
static uint32_t s_recent_cache_count;

static bool s_core_meta_loaded;
static bool s_coredump_present;
static char s_core_panic_reason[160];
static char s_core_exc_task[32];

static void copy_cstr(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    size_t n = 0u;
    if (src != NULL) {
        while (n + 1u < cap && src[n] != '\0') {
            dst[n] = src[n];
            ++n;
        }
    }
    dst[n] = '\0';
}

static void load_core_meta_once(void)
{
    if (s_core_meta_loaded) {
        return;
    }
    s_core_meta_loaded = true;
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
    if (esp_core_dump_image_check() != ESP_OK) {
        return;
    }
    size_t addr = 0u, size = 0u;
    if (esp_core_dump_image_get(&addr, &size) != ESP_OK || size == 0u) {
        return;
    }
    s_coredump_present = true;
    esp_core_dump_summary_t summary;
    if (esp_core_dump_get_summary(&summary) == ESP_OK) {
        summary.exc_task[sizeof(summary.exc_task) - 1u] = '\0';
        copy_cstr(s_core_exc_task, sizeof(s_core_exc_task), summary.exc_task);
    }
    (void)esp_core_dump_get_panic_reason(s_core_panic_reason, sizeof(s_core_panic_reason));
#endif
}

static void lazy_load_nvs_once(uint32_t now_ms, bool vbus_now, uint32_t now_s,
                               bool rtc_valid, int64_t rtc_epoch)
{
    if (s_nvs == 0) {
        nvs_handle_t h = 0;
        const esp_err_t er = nvs_open(PWRW_NVS_NS, NVS_READWRITE, &h);
        if (er == ESP_OK) {
            s_nvs = h;
        } else {
            s_next_nvs_retry_ms = now_ms + PWRW_NVS_RETRY_INTERVAL_MS;
        }
    }
    if (s_nvs != 0 && !s_ack_loaded) {
        uint32_t ack = 0u;
        if (nvs_get_u32(s_nvs, PWRW_NVS_ACK_KEY, &ack) == ESP_OK) {
            __atomic_store_n(&s_ack_seq, ack, __ATOMIC_RELAXED);
        }
        s_ack_loaded = true;
    }
    if (s_timer_inited) {
        return;
    }
    s_timer_inited = true;
    pwrw_supply_kv_t kv;
    memset(&kv, 0, sizeof(kv));
    kv.start_rtc_epoch_s = -1;
    bool saved_valid = false;
    if (s_nvs != 0) {
        uint8_t buf[PWRW_SUPPLY_KV_SIZE];
        size_t len = sizeof(buf);
        if (nvs_get_blob(s_nvs, PWRW_NVS_KV_KEY, buf, &len) == ESP_OK) {
            saved_valid = pwrw_supply_kv_decode(buf, len, &kv);
        }
    }
    s_interval_restored = pwrw_supply_timer_restore(&s_timer, saved_valid, kv.vbus_present,
                                                    kv.total_s, vbus_now, now_s);
    if (s_interval_restored && kv.start_rtc_epoch_s >= 0) {
        s_interval_start_rtc = kv.start_rtc_epoch_s;
    } else {
        s_interval_start_rtc = rtc_valid ? rtc_epoch : -1;
    }
    s_last_kv_write_ms = now_ms;
    ESP_LOGI(TAG, "bridge init: nvs=%d restored=%d ack=%lu",
             s_nvs != 0 ? 1 : 0, s_interval_restored ? 1 : 0, (unsigned long)s_ack_seq);
}

static void maybe_persist_kv(uint32_t now_ms, uint32_t dur_s)
{
    if (!s_kv_dirty || s_nvs == 0) {
        return;
    }
    if ((uint32_t)(now_ms - s_last_kv_write_ms) < PWRW_KV_MIN_WRITE_INTERVAL_MS) {
        return;
    }
    pwrw_supply_kv_t kv = {
        .vbus_present = s_timer.vbus_present,
        .total_s = dur_s,
        .start_rtc_epoch_s = s_interval_start_rtc,
    };
    uint8_t buf[PWRW_SUPPLY_KV_SIZE];
    if (pwrw_supply_kv_encode(&kv, buf, sizeof(buf)) != sizeof(buf)) {
        return;
    }
    if (nvs_set_blob(s_nvs, PWRW_NVS_KV_KEY, buf, sizeof(buf)) == ESP_OK &&
        nvs_commit(s_nvs) == ESP_OK) {
        s_kv_dirty = false;
        s_last_kv_write_ms = now_ms;
    } else {
        s_last_kv_write_ms = now_ms; // 失败也限频 60s 再试，防 NVS 异常期刷写
        ESP_LOGW(TAG, "supply kv persist failed");
    }
}

static const char *label_for_cls(pwrw_review_class_t cls)
{
    switch (cls) {
    case PWRW_REVIEW_LOSS: return "意外断电恢复";
    case PWRW_REVIEW_LOWVOLT: return "低电压恢复";
    case PWRW_REVIEW_PANIC: return "异常重启恢复";
    case PWRW_REVIEW_USB: return "USB 复位";
    case PWRW_REVIEW_SW_RESET: return "软件重启";
    case PWRW_REVIEW_NORMAL: return "手动关机后上电";
    default: return "重启（原因未确认）";
    }
}

static void refresh_review_cache(uint32_t now_s, int64_t now_rtc_epoch, bool now_rtc_valid)
{
    uint32_t next_seq = 0u;
    const uint32_t n = diag_esp_copy_boot_history(s_boot_arr, DIAG_HISTORY_CAPACITY,
                                                  &next_seq, NULL, NULL);
    s_last_next_seq_seen = next_seq;
    s_last_review_try_s = now_s;
    s_cache_rtc_valid = now_rtc_valid;
    s_cache_rtc_epoch_s = now_rtc_epoch;
    if (n == 0u) {
        return;
    }
    load_core_meta_once();
    const diag_boot_record_t *cur = &s_boot_arr[n - 1u];
    memset(&s_review_in_base, 0, sizeof(s_review_in_base));
    s_review_in_base.seq = cur->seq;
    s_review_in_base.reset_reason = cur->reset_reason;
    s_review_in_base.expected_manual_poweroff = diag_esp_expected_poweroff_consumed();
    s_review_in_base.rtc_valid = (cur->flags & DIAG_FLAG_RTC_VALID) != 0u;
    s_review_in_base.boot_rtc_epoch_s = cur->rtc_local_epoch_s;

    memset(&s_inc_snap, 0, sizeof(s_inc_snap));
    const bool inc_ok = diag_esp_copy_power_slot(DIAG_POWER_INCIDENT_SLOT, &s_inc_snap);
    s_review_in_base.incident_valid = inc_ok && s_inc_snap.valid && s_inc_snap.count > 0u;
    if (s_review_in_base.incident_valid) {
        const diag_power_sample_t *is = &s_inc_snap.samples[s_inc_snap.count - 1u];
        s_review_in_base.incident_vbat_valid = (is->adc_valid_mask & DIAG_ADC_VALID_VBAT) != 0u;
        s_review_in_base.incident_vbat_mv = is->vbat_mv;
        s_review_in_base.incident_pct = is->battery_pct;
        s_review_in_base.incident_uptime_s = is->uptime_s;
        s_review_in_base.incident_rtc_valid = (is->flags & DIAG_POWER_FLAG_RTC_VALID) != 0u;
        s_review_in_base.incident_rtc_epoch_s = is->rtc_local_epoch_s;
    }
    s_review_in_base.coredump_present = s_coredump_present;
    copy_cstr(s_review_in_base.panic_reason, sizeof(s_review_in_base.panic_reason),
              s_core_panic_reason);
    copy_cstr(s_review_in_base.exc_task, sizeof(s_review_in_base.exc_task), s_core_exc_task);
    (void)pwrw_format_boot_time_label(s_review_in_base.boot_rtc_epoch_s, s_review_in_base.rtc_valid,
                                      cur->seq, now_rtc_epoch, now_rtc_valid,
                                      s_review_in_base.time_label,
                                      sizeof(s_review_in_base.time_label));
    pwrw_review_classify(&s_review_in_base, &s_review_res_base);
    s_review_seq = cur->seq;
    s_review_ready = true;

    const uint32_t rc = n < PWRW_BRIDGE_RECENT_CAP ? n : PWRW_BRIDGE_RECENT_CAP;
    for (uint32_t i = 0u; i < rc; ++i) {
        const diag_boot_record_t *r = &s_boot_arr[n - 1u - i];
        pwrw_recent_boot_t *dst = &s_recent_cache[i];
        memset(dst, 0, sizeof(*dst));
        dst->valid = true;
        dst->seq = r->seq;
        dst->reset_reason = r->reset_reason;
        dst->slot = r->slot;
        dst->rtc_valid = (r->flags & DIAG_FLAG_RTC_VALID) != 0u;
        dst->rtc_local_epoch_s = r->rtc_local_epoch_s;
        dst->vbat_mv = r->vbat_mv;
        dst->battery_pct = r->battery_pct;
        (void)pwrw_format_boot_time_label(r->rtc_local_epoch_s, dst->rtc_valid, r->seq,
                                          now_rtc_epoch, now_rtc_valid, dst->time_label,
                                          sizeof(dst->time_label));
        if (i == 0u) {
            dst->cls = s_review_res_base.cls;
            copy_cstr(dst->type_label, sizeof(dst->type_label), label_for_cls(dst->cls));
            dst->detail_available = (dst->cls == PWRW_REVIEW_LOSS ||
                                     dst->cls == PWRW_REVIEW_LOWVOLT ||
                                     dst->cls == PWRW_REVIEW_PANIC ||
                                     dst->cls == PWRW_REVIEW_USB);
        } else {
            switch (r->reset_reason) {
            case PWRW_RESET_POWERON:
                dst->cls = PWRW_REVIEW_NORMAL;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "电源键开机");
                break;
            case PWRW_RESET_SW:
                dst->cls = PWRW_REVIEW_SW_RESET;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "软件重启");
                break;
            case PWRW_RESET_USB:
                dst->cls = PWRW_REVIEW_USB;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "USB 复位");
                break;
            case PWRW_RESET_PANIC:
            case PWRW_RESET_INT_WDT:
            case PWRW_RESET_TASK_WDT:
            case PWRW_RESET_WDT:
                dst->cls = PWRW_REVIEW_PANIC;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "异常重启恢复");
                break;
            case PWRW_RESET_BROWNOUT:
                dst->cls = PWRW_REVIEW_LOWVOLT;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "低电压恢复");
                break;
            default:
                dst->cls = PWRW_REVIEW_UNKNOWN_RESET;
                copy_cstr(dst->type_label, sizeof(dst->type_label), "重启（原因未确认）");
                break;
            }
            dst->detail_available = false;
        }
    }
    s_recent_cache_count = rc;
}

bool pwrw_bridge_get_snapshot(pwrw_bridge_snapshot_t *out)
{
    if (out == NULL) {
        return false;
    }
    portENTER_CRITICAL(&s_pub_mux);
    if (s_pub_valid) {
        *out = s_pub;
        portEXIT_CRITICAL(&s_pub_mux);
        return true;
    }
    portEXIT_CRITICAL(&s_pub_mux);
    memset(out, 0, sizeof(*out));
    return false;
}

void pwrw_bridge_tick_1hz(void)
{
    pwrw_export_esp_tick_1hz();

    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    const uint32_t now_s = now_ms / 1000u;
    power_axp_status_snapshot_t pwr;
    power_axp_get_status_snapshot(&pwr);

    rtc_datetime_t rtc_now;
    bool rtc_now_ok = false;
    rtc_pcf_clock_snapshot(&rtc_now, &rtc_now_ok);
    const bool now_rtc_valid = rtc_now_ok && rtc_datetime_valid(&rtc_now);
    const int64_t now_rtc_epoch = now_rtc_valid ? rtc_datetime_to_epoch(&rtc_now) : -1;

    const bool vbus_now = pwr.vbus_valid ? pwr.vbus_present
                                         : (pwr.diag_valid &&
                                            (pwr.diag.flags & DIAG_POWER_FLAG_VBUS_GOOD) != 0u);
    if (s_nvs == 0 && s_timer_inited && (int32_t)(now_ms - s_next_nvs_retry_ms) >= 0) {
        s_next_nvs_retry_ms = now_ms + PWRW_NVS_RETRY_INTERVAL_MS;
        nvs_handle_t h = 0;
        if (nvs_open(PWRW_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
            s_nvs = h;
        }
    }
    lazy_load_nvs_once(now_ms, vbus_now, now_s, now_rtc_valid, now_rtc_epoch);

    if (s_ack_nvs_pending && s_nvs != 0) {
        s_ack_nvs_pending = false;
        const uint32_t ack = __atomic_load_n(&s_ack_seq, __ATOMIC_RELAXED);
        if (nvs_set_u32(s_nvs, PWRW_NVS_ACK_KEY, ack) != ESP_OK || nvs_commit(s_nvs) != ESP_OK) {
            ESP_LOGW(TAG, "review ack persist failed (RAM ack kept)");
        }
    }

    const bool prev_vbus = s_timer.vbus_present;
    const uint32_t dur_s = pwrw_supply_timer_feed(&s_timer, vbus_now, now_s);
    if (prev_vbus != vbus_now) {
        s_kv_dirty = true;
        s_interval_restored = false;
        s_interval_start_rtc = now_rtc_valid ? now_rtc_epoch : -1;
    }
    maybe_persist_kv(now_ms, dur_s);

    const uint32_t next_seq_now = diag_history_next_seq();
    const pwrw_review_refresh_input_t rin = {
        .review_ready = s_review_ready,
        .next_seq = next_seq_now,
        .last_next_seq = s_last_next_seq_seen,
        .now_s = now_s,
        .last_try_s = s_last_review_try_s,
        .now_rtc_valid = now_rtc_valid,
        .now_rtc_epoch_s = now_rtc_epoch,
        .cached_rtc_valid = s_cache_rtc_valid,
        .cached_rtc_epoch_s = s_cache_rtc_epoch_s,
    };
    if (pwrw_review_cache_refresh_due(&rin)) {
        refresh_review_cache(now_s, now_rtc_epoch, now_rtc_valid);
    }

    memset(&s_stage, 0, sizeof(s_stage));
    s_stage.version = s_pub_version + 1u;
    s_stage.uptime_ms = now_ms;
    s_stage.pwr = pwr;

    pwrw_supply_input_t *si = &s_stage.supply_in;
    si->vbus_present = vbus_now;
    si->charging = pwr.charging;
    si->pct_known = pwr.pct_known;
    si->pct = pwr.pct_known ? pwr.ui_pct : PWRW_PCT_UNKNOWN;
    si->vbat_valid = pwr.sample_ok && pwr.vbat_mv >= 2500u && pwr.vbat_mv <= 4500u;
    si->vbat_mv = pwr.vbat_mv;
    s_stage.supply_mode = pwrw_supply_classify(si);
    s_stage.interval_duration_s = dur_s;
    s_stage.interval_start_rtc_epoch_s = s_interval_start_rtc;
    s_stage.interval_restored = s_interval_restored;

    pwrw_health_input_t hin = {
        .pct_known = pwr.pct_known,
        .consec_sample_errs = pwr.consec_sample_errs,
        .rail_fix_fail = pwr.rail_fix_fail,
        .i2c_resync_fail = pwr.i2c_resync_fail,
        .rail_drift_events = pwr.rail_drift_events,
        .adc_repair_count = pwr.adc_repair_count,
    };
    s_stage.health = pwrw_health_eval(&hin);

    if (s_review_ready) {
        s_stage.review_in = s_review_in_base;
        s_stage.review_in.cur_vbat_valid = pwr.sample_ok && pwr.pct_known;
        s_stage.review_in.cur_vbat_mv = pwr.vbat_mv;
        s_stage.review_in.cur_pct = pwr.pct_known ? pwr.ui_pct
                                                 : (pwr.raw_pct <= 100u ? pwr.raw_pct : PWRW_PCT_UNKNOWN);
        s_stage.review_in.cur_vbus_good = vbus_now;
        s_stage.review_in.cur_vbus_mv = (pwr.diag_valid && vbus_now) ? pwr.diag.vbus_mv : 0u;
        pwrw_review_classify(&s_stage.review_in, &s_stage.review_res);
        const uint32_t ack = __atomic_load_n(&s_ack_seq, __ATOMIC_RELAXED);
        s_stage.review_ack_seq = ack;
        s_stage.has_unread_review = pwrw_review_is_unread(&s_stage.review_res, s_review_seq, ack);
        s_stage.review_ready = true;
    }
    s_stage.recent_count = s_recent_cache_count;
    for (uint32_t i = 0u; i < s_recent_cache_count && i < PWRW_BRIDGE_RECENT_CAP; ++i) {
        s_stage.recent[i] = s_recent_cache[i];
    }

    s_stage.rec_busy = buzz_recorder_rec_busy_or_starting();
    s_stage.ota_busy = buzz_fw_busy();
    s_stage.ble_dl_busy = buzz_dl_busy();
    s_stage.format_busy = buzz_cmds_storage_formatting();
    s_stage.sd_mounted = buzz_sdcard_mounted();
#ifdef BEECORD_HAS_METRONOME
    s_stage.metronome_running = metronome_app_is_running_atomic();
#endif
    s_stage.pslog_running = power_axp_pslog_running();
    pwrw_export_esp_get_status(&s_stage.export_st);
    pwrw_log_ring_esp_snapshot_begin(&s_stage.log_ring);

    portENTER_CRITICAL(&s_pub_mux);
    s_stage.version = ++s_pub_version;
    s_pub = s_stage;
    s_pub_valid = true;
    portEXIT_CRITICAL(&s_pub_mux);

    // W2 待机体检后台状态机 1Hz 控制 tick（本任务上下文；测试用 pslog suppress_med=false 不静默提醒）。
    const uint32_t cur_boot_seq = s_review_ready ? s_review_in_base.seq : 0u;
    pwrw_test_esp_tick_1hz(cur_boot_seq);
}

void pwrw_bridge_request_refresh(void)
{
    power_axp_request_diag_sample_refresh();
}

void pwrw_bridge_request_ack_review(void)
{
    portENTER_CRITICAL(&s_pub_mux);
    if (s_pub_valid && s_pub.review_ready) {
        const uint32_t target = s_pub.review_in.seq;
        __atomic_store_n(&s_ack_seq, target, __ATOMIC_RELAXED);
        __atomic_store_n(&s_ack_nvs_pending, true, __ATOMIC_RELEASE);
        s_pub.has_unread_review = false;
        s_pub.review_ack_seq = target;
        s_pub.version = ++s_pub_version;
    }
    portEXIT_CRITICAL(&s_pub_mux);
}
