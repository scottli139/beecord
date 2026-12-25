#include "diag_esp.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "audio/buzz_recorder.h"
#include "ble/buzz_ble.h"
#include "diag_history.h"
#include "fw_version.h"
#include "power_axp.h"
#include "rtc.h"
#include "rtc_pcf.h"
#include "settings.h"
#ifdef BEECORD_HAS_PWR_WIDGET
#include "sys/pwrw_log_ring_esp.h"
#endif
#include "storage/buzz_sdcard.h"
#include "ui/screen_pwr.h"

static const char *TAG = "diag";
#define NVS_NS "bee_diag"
#define NVS_KEY "boots"

static nvs_handle_t s_h;
static SemaphoreHandle_t s_mux;
static temperature_sensor_handle_t s_temp_sensor;
static bool s_temp_valid;
static volatile bool s_expected_manual_poweroff_consumed;

static bool diag_lock(void)
{
    return s_mux == NULL || xSemaphoreTake(s_mux, pdMS_TO_TICKS(5000)) == pdTRUE;
}

static void diag_unlock(void)
{
    if (s_mux != NULL) {
        xSemaphoreGive(s_mux);
    }
}

static int blob_load(void *ctx, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    if (s_h == 0) {
        return -1;
    }
    size_t len = cap;
    if (nvs_get_blob(s_h, NVS_KEY, buf, &len) != ESP_OK || len > cap) {
        return -1;
    }
    return (int)len;
}

static int blob_save(void *ctx, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (s_h == 0 || nvs_set_blob(s_h, NVS_KEY, buf, len) != ESP_OK) {
        return -1;
    }
    return nvs_commit(s_h) == ESP_OK ? 0 : -1;
}

static const char *power_blob_key(uint8_t slot)
{
    static const char *const keys[] = {"pwr_a", "pwr_b", "pwr_c", "pwr_d", "pwr_inc"};
    return slot < sizeof(keys) / sizeof(keys[0]) ? keys[slot] : NULL;
}

static int power_blob_load(void *ctx, uint8_t slot, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    const char *key = power_blob_key(slot);
    if (s_h == 0 || key == NULL) {
        return -1;
    }
    size_t len = cap;
    if (nvs_get_blob(s_h, key, buf, &len) != ESP_OK || len > cap) {
        return -1;
    }
    return (int)len;
}

static int power_blob_save(void *ctx, uint8_t slot, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    const char *key = power_blob_key(slot);
    if (s_h == 0 || key == NULL) {
        return -1;
    }
    if (nvs_set_blob(s_h, key, buf, len) != ESP_OK) {
        return -1;
    }
    return nvs_commit(s_h) == ESP_OK ? 0 : -1;
}

static void diag_temperature_init(void)
{
    temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    esp_err_t ret = temperature_sensor_install(&config, &s_temp_sensor);
    if (ret == ESP_OK) {
        ret = temperature_sensor_enable(s_temp_sensor);
    }
    if (ret == ESP_OK) {
        s_temp_valid = true;
        ESP_LOGI(TAG, "ESP temperature sensor enabled");
    } else {
        ESP_LOGW(TAG, "ESP temperature sensor unavailable: %s", esp_err_to_name(ret));
    }
}

esp_err_t diag_esp_init(void)
{
#ifdef BEECORD_HAS_PWR_WIDGET
    pwrw_log_ring_esp_init_early();
#endif
    if (s_h != 0) {
        return ESP_OK;
    }
    diag_temperature_init();
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
    }
    if (s_mux == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &s_h);
    if (ret != ESP_OK) {
        diag_history_init(NULL, NULL);
        diag_power_init(NULL, NULL);
        ESP_LOGE(TAG, "nvs open %s failed (%s), runtime-only", NVS_NS, esp_err_to_name(ret));
        return ret;
    }
    static const diag_history_store_t store = {.load = blob_load, .save = blob_save};
    static const diag_power_store_t power_store = {
        .load = power_blob_load,
        .save = power_blob_save,
    };
    diag_history_init(&store, NULL);
    diag_power_init(&power_store, NULL);
    ESP_LOGI(TAG, "boot history loaded: %u/%u rejected=%u nextSeq=%lu",
             (unsigned)diag_history_count(), (unsigned)DIAG_HISTORY_CAPACITY,
             (unsigned)diag_history_rejected(), (unsigned long)diag_history_next_seq());
    for (uint8_t slot = 0; slot < DIAG_POWER_SLOT_COUNT; ++slot) {
        diag_power_slot_info_t info;
        if (diag_power_slot_info(slot, &info)) {
            ESP_LOGI(TAG, "power window slot=%u boot=%lu samples=%lu saves=%lu",
                     (unsigned)slot, (unsigned long)info.boot_seq, (unsigned long)info.count,
                     (unsigned long)info.saves);
        }
    }
    if (diag_power_rejected() > 0u) {
        ESP_LOGW(TAG, "power history rejected=%lu", (unsigned long)diag_power_rejected());
    }
    return ESP_OK;
}

esp_err_t diag_esp_record_boot(void)
{
    diag_boot_record_t record;
    memset(&record, 0, sizeof(record));
    record.reset_reason = (uint8_t)esp_reset_reason();
    record.pmic_on = 0xFF;
    record.pmic_off = 0xFF;
    record.rtc_local_epoch_s = -1;
    record.battery_pct = 0xFF;
    record.fw_build = FW_BUILD;
    snprintf(record.fw_version, sizeof(record.fw_version), "%s", FW_VERSION);
    if (strcmp(BEECORD_BOARD_ID, "esp32_s3_touch_amoled_2_16") == 0) {
        record.board = DIAG_BOARD_AMOLED_2_16;
    } else if (strcmp(BEECORD_BOARD_ID, "esp32_s3_touch_amoled_2_06") == 0) {
        record.board = DIAG_BOARD_AMOLED_2_06;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != NULL) {
        if (running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
            record.slot = DIAG_SLOT_FACTORY;
        } else if (running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
            record.slot = DIAG_SLOT_OTA_0;
        } else if (running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) {
            record.slot = DIAG_SLOT_OTA_1;
        }
    }

    const settings_time_context_t time = settings_get_time_context();
    record.utc_offset_min = time.utc_offset_min;
    record.last_trusted_epoch_ms = time.last_trusted_epoch_ms;
    if (time.synced) {
        record.flags |= DIAG_FLAG_TIME_SYNCED;
    }

    rtc_datetime_t dt = {0};
    bool oscillator_stopped = false;
    const esp_err_t rtc_ret = rtc_pcf_read(&dt, &oscillator_stopped);
    record.rtc_err = (int32_t)rtc_ret;
    if (oscillator_stopped) {
        record.flags |= DIAG_FLAG_RTC_OS;
    }
    if (rtc_datetime_valid(&dt)) {
        record.rtc_local_epoch_s = rtc_datetime_to_epoch(&dt);
    }
    if (rtc_ret == ESP_OK && record.rtc_local_epoch_s >= 0) {
        record.flags |= DIAG_FLAG_RTC_VALID;
    }

    const esp_err_t pmic_ret = power_axp_power_source_debug_read(&record.pmic_on, &record.pmic_off);
    record.pmic_err = (int32_t)pmic_ret;
    if (pmic_ret == ESP_OK) {
        record.flags |= DIAG_FLAG_PMIC_VALID;
    }

    uint8_t raw[9];
    const esp_err_t power_ret = power_axp_raw_debug_read(raw);
    record.power_err = (int32_t)power_ret;
    if (power_ret == ESP_OK) {
        record.vbat_mv = (uint16_t)(((uint16_t)(raw[2] & 0x3Fu) << 8) | raw[3]);
        record.battery_pct = raw[4];
        if ((raw[0] & 0x08u) != 0u && raw[4] <= 100u && (raw[2] & 0xC0u) == 0u) {
            record.flags |= DIAG_FLAG_BATTERY_VALID;
            if (((raw[1] >> 5) & 0x03u) == 0x01u) {
                record.flags |= DIAG_FLAG_CHARGING;
            }
        }
    }

    diag_pmic_config_t config;
    (void)power_axp_get_boot_config(&config);
    if (!diag_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    const int rc = diag_history_append(&record);
    const uint32_t seq = diag_history_next_seq() - 1u;
    // 读取并消费一次性预期关机标记（PWR 长按警告写入，松手取消会清除；BOD 等残留 0x21 不影响判定）
    bool expected_off = false;
    if (s_h != 0) {
        uint8_t exp_u8 = 0;
        if (nvs_get_u8(s_h, "pwroff_exp", &exp_u8) == ESP_OK && exp_u8 != 0u) {
            expected_off = true;
            if (nvs_set_u8(s_h, "pwroff_exp", 0u) == ESP_OK) {
                (void)nvs_commit(s_h);
            }
        }
    }
    __atomic_store_n(&s_expected_manual_poweroff_consumed, expected_off, __ATOMIC_RELEASE);
    int capture_rc = 0;
    if (diag_power_should_capture_incident(record.reset_reason == ESP_RST_POWERON, expected_off)) {
        capture_rc = diag_power_capture_poweron(seq);
    } else if (record.reset_reason == ESP_RST_POWERON) {
        ESP_LOGI(TAG, "expected manual PWR off flag, keep prior incident snapshot");
    }
    const int power_rc = diag_power_start(seq, &config);
    diag_unlock();
    if (rc < 0 || capture_rc < 0 || power_rc < 0) {
        ESP_LOGW(TAG, "boot diagnostics save failed history=%d capture=%d power=%d seq=%lu",
                 rc, capture_rc, power_rc, (unsigned long)seq);
        return ESP_FAIL;
    }
    if (capture_rc > 0) {
        ESP_LOGI(TAG, "power incident snapshot saved before boot=%lu", (unsigned long)seq);
    }
    ESP_LOGI(TAG, "boot history seq=%lu reset=%u pmic_on=0x%02X pmic_off=0x%02X",
             (unsigned long)seq, (unsigned)record.reset_reason,
             (unsigned)record.pmic_on, (unsigned)record.pmic_off);
    return ESP_OK;
}


static bool diag_power_local(const diag_power_sample_t *sample, char out[32])
{
    if ((sample->flags & DIAG_POWER_FLAG_RTC_VALID) == 0u || sample->rtc_local_epoch_s < 0) {
        return false;
    }
    rtc_datetime_t dt;
    if (!rtc_epoch_to_datetime(sample->rtc_local_epoch_s, &dt)) {
        return false;
    }
    snprintf(out, 32, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
             (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    return true;
}

static const char *diag_power_save_reason_name(uint8_t reason)
{
    static const char *const names[] = {
        "periodic", "manual", "state", "error", "voltage", "temperature", "lowvolt", "repair",
    };
    return reason < sizeof(names) / sizeof(names[0]) ? names[reason] : "unknown";
}

static void diag_print_hex(const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; ++i) {
        printf("%02X", data[i]);
    }
}

void diag_esp_fill_power_sample(diag_power_sample_t *sample)
{
    if (sample == NULL) {
        return;
    }
    sample->uptime_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
    rtc_datetime_t local;
    bool rtc_valid = false;
    rtc_pcf_clock_snapshot(&local, &rtc_valid);
    if (rtc_valid && rtc_datetime_valid(&local)) {
        sample->rtc_local_epoch_s = rtc_datetime_to_epoch(&local);
        sample->flags |= DIAG_POWER_FLAG_RTC_VALID;
    }
    if (buzz_ble_is_running()) {
        sample->flags |= DIAG_POWER_FLAG_BLE_RUNNING;
    }
    if (buzz_ble_is_connected()) {
        sample->flags |= DIAG_POWER_FLAG_BLE_CONNECTED;
    }
    if (buzz_ble_notify_subscribed()) {
        sample->flags |= DIAG_POWER_FLAG_BLE_SUBSCRIBED;
    }
    if (buzz_sdcard_mounted()) {
        sample->flags |= DIAG_POWER_FLAG_SD_MOUNTED;
    }
    if (screen_pwr_is_off()) {
        sample->flags |= DIAG_POWER_FLAG_SCREEN_OFF;
    }
    sample->rec_state = (uint8_t)buzz_recorder_state();
    sample->internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    sample->internal_min = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    if (s_temp_valid) {
        float celsius = 0.0f;
        if (temperature_sensor_get_celsius(s_temp_sensor, &celsius) == ESP_OK) {
            sample->esp_temp_cdec = (int16_t)(celsius * 10.0f + (celsius >= 0.0f ? 0.5f : -0.5f));
            sample->flags |= DIAG_POWER_FLAG_ESP_TEMP_VALID;
        }
    }
}

int diag_esp_record_power(diag_power_sample_t *sample)
{
    return diag_esp_record_power_reason(sample, DIAG_POWER_SAVE_PERIODIC, false);
}

int diag_esp_record_power_reason(diag_power_sample_t *sample, uint8_t save_reason,
                                 bool force_save)
{
    if (sample == NULL) {
        return -1;
    }
    diag_esp_fill_power_sample(sample);
    if (!diag_lock()) {
        return -2;
    }
    const int rc = diag_power_record_reason(sample, save_reason, force_save);
    const uint8_t slot = diag_power_current_slot();
    diag_power_slot_info_t info = {0};
    const diag_power_sample_t *stored = NULL;
    if (diag_power_slot_info(slot, &info) && info.count > 0u) {
        stored = diag_power_at(slot, info.count - 1u);
    }
    const uint32_t seq = stored != NULL ? stored->seq : 0u;
    const uint8_t reason = stored != NULL ? stored->save_reason : DIAG_POWER_SAVE_PERIODIC;
    diag_unlock();

    char local_text[32] = "invalid";
    diag_power_local(sample, local_text);
    ESP_LOGI(TAG,
             "PWR_DIAG boot=%lu seq=%lu rtc=%s up=%lus vbat=%u vsys=%u vbus=%u pct=%u flags=0x%04X err=%ld",
             (unsigned long)info.boot_seq, (unsigned long)seq, local_text,
             (unsigned long)sample->uptime_s, (unsigned)sample->vbat_mv,
             (unsigned)sample->vsys_mv, (unsigned)sample->vbus_mv,
             (unsigned)sample->battery_pct, (unsigned)sample->flags, (long)sample->sample_err);
    ESP_LOGI(TAG,
             "PWR_DIAG dieRaw=%u tsRaw=%u espDeci=%d irqEn=%02X%02X%02X irqSts=%02X%02X%02X rec=%u heap=%lu/%lu",
             (unsigned)sample->die_raw, (unsigned)sample->ts_raw, (int)sample->esp_temp_cdec,
             sample->irq_enable[0], sample->irq_enable[1], sample->irq_enable[2],
             sample->irq_status[0], sample->irq_status[1], sample->irq_status[2],
             (unsigned)sample->rec_state, (unsigned long)sample->internal_free,
             (unsigned long)sample->internal_min);
    ESP_LOGI(TAG,
             "PWR_DIAG adcRaw=%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X adcErr=0x%lX reads=%lu/%lu save=%s",
             sample->adc_raw[0], sample->adc_raw[1], sample->adc_raw[2], sample->adc_raw[3],
             sample->adc_raw[4], sample->adc_raw[5], sample->adc_raw[6], sample->adc_raw[7],
             sample->adc_raw[8], sample->adc_raw[9], (unsigned long)sample->adc_error_mask,
             (unsigned long)sample->read_ok, (unsigned long)sample->read_errs,
             diag_power_save_reason_name(reason));
    ESP_LOGI(TAG,
             "PWR_DIAG status=%02X%02X valid=0x%02X debug=%u protection=%02X%02X%02X dcdc=%02X%02X%02X%02X%02X%02X%02X",
             sample->status[0], sample->status[1], (unsigned)sample->adc_valid_mask,
             (unsigned)sample->adc_debug, sample->protection[0], sample->protection[1],
             sample->protection[2], sample->dcdc[0], sample->dcdc[1], sample->dcdc[2],
             sample->dcdc[3], sample->dcdc[4], sample->dcdc[5], sample->dcdc[6]);
    if (rc < 0) {
        ESP_LOGW(TAG, "power history save failed rc=%d boot=%lu seq=%lu",
                 rc, (unsigned long)info.boot_seq, (unsigned long)seq);
    }
    return rc;
}

esp_err_t diag_esp_set_expected_poweroff(bool expected)
{
    if (!diag_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t ret = ESP_ERR_INVALID_STATE;
    if (s_h != 0) {
        ret = nvs_set_u8(s_h, "pwroff_exp", expected ? 1u : 0u);
        if (ret == ESP_OK) {
            ret = nvs_commit(s_h);
        }
    }
    diag_unlock();
    return ret;
}

int diag_esp_flush_power(void)
{
    if (!diag_lock()) {
        return -2;
    }
    const int rc = diag_power_flush(DIAG_POWER_SAVE_MANUAL);
    diag_unlock();
    if (rc < 0) {
        ESP_LOGW(TAG, "manual power history save failed rc=%d", rc);
    } else {
        ESP_LOGI(TAG, "power history flushed");
    }
    return rc;
}

static void diag_print_power_sample_json(uint8_t slot, uint32_t boot_seq,
                                         const diag_power_sample_t *sample)
{
    char local[32];
    const bool has_local = diag_power_local(sample, local);
    const bool adc_valid = (sample->flags & DIAG_POWER_FLAG_ADC_VALID) != 0u;
    const uint8_t valid_mask = sample->adc_valid_mask;
    const bool die_valid = (valid_mask & DIAG_ADC_VALID_DIE) != 0u;
    const bool ts_valid = (valid_mask & DIAG_ADC_VALID_TS) != 0u;
    const bool esp_valid = (sample->flags & DIAG_POWER_FLAG_ESP_TEMP_VALID) != 0u;
    printf("{\"type\":\"powerSample\",\"slot\":%u,\"bootSeq\":%" PRIu32 ",\"seq\":%" PRIu32
           ",\"rtcValid\":%s,\"rtcLocal\":",
           (unsigned)slot, boot_seq, sample->seq, has_local ? "true" : "false");
    if (has_local) {
        printf("\"%s\"", local);
    } else {
        printf("null");
    }
    printf(",\"rtcLocalEpochS\":%" PRId64 ",\"uptimeS\":%" PRIu32
           ",\"vbatMv\":%u,\"vbatValid\":%s,\"vbusMv\":%u,\"vbusValid\":%s,"
           "\"vsysMv\":%u,\"vsysValid\":%s,\"adcValid\":%s,\"adcCtrlValid\":%s,"
           "\"statusValid\":%s,\"vbusGood\":%s,\"dieRaw\":%u,\"dieTempValid\":%s,\"dieTempC\":",
           sample->rtc_local_epoch_s, sample->uptime_s, (unsigned)sample->vbat_mv,
           (valid_mask & DIAG_ADC_VALID_VBAT) != 0u ? "true" : "false",
           (unsigned)sample->vbus_mv, (valid_mask & DIAG_ADC_VALID_VBUS) != 0u ? "true" : "false",
           (unsigned)sample->vsys_mv, (valid_mask & DIAG_ADC_VALID_VSYS) != 0u ? "true" : "false",
           adc_valid ? "true" : "false",
           (valid_mask & DIAG_ADC_VALID_CTRL) != 0u ? "true" : "false",
           (sample->flags & DIAG_POWER_FLAG_STATUS_VALID) != 0u ? "true" : "false",
           (sample->flags & DIAG_POWER_FLAG_VBUS_GOOD) != 0u ? "true" : "false",
           (unsigned)sample->die_raw, die_valid ? "true" : "false");
    if (die_valid) {
        printf("%.1f", 22.0 + (7274.0 - (double)sample->die_raw) / 20.0);
    } else {
        printf("null");
    }
    printf(",\"tsRaw\":%u,\"tsVoltageValid\":%s,\"tsVoltageMv\":",
           (unsigned)sample->ts_raw, ts_valid ? "true" : "false");
    if (ts_valid) {
        printf("%u", (unsigned)((sample->ts_raw + 1u) / 2u));
    } else {
        printf("null");
    }
    printf(",\"espTempValid\":%s,\"espTempC\":", esp_valid ? "true" : "false");
    if (esp_valid) {
        printf("%.1f", (double)sample->esp_temp_cdec / 10.0);
    } else {
        printf("null");
    }
    printf(",\"batteryPct\":%u,\"flags\":%u,\"charging\":%s,\"recState\":%u,"
           "\"irqEnable\":\"",
           (unsigned)sample->battery_pct, (unsigned)sample->flags,
           (sample->flags & DIAG_POWER_FLAG_CHARGING) != 0u ? "true" : "false",
           (unsigned)sample->rec_state);
    diag_print_hex(sample->irq_enable, sizeof(sample->irq_enable));
    printf("\",\"irqStatus\":\"");
    diag_print_hex(sample->irq_status, sizeof(sample->irq_status));
    printf("\",\"adcCtrl\":%u,\"adcRaw\":\"", (unsigned)sample->adc_ctrl);
    diag_print_hex(sample->adc_raw, sizeof(sample->adc_raw));
    printf("\",\"adcErrorMask\":%" PRIu32 ",\"sampleErr\":%" PRId32
           ",\"readOk\":%" PRIu32 ",\"readErrs\":%" PRIu32 ",\"internalFree\":%" PRIu32
           ",\"internalMin\":%" PRIu32 ",\"saveReason\":\"%s\",\"status\":\"",
           sample->adc_error_mask, sample->sample_err, sample->read_ok, sample->read_errs,
           sample->internal_free, sample->internal_min,
           diag_power_save_reason_name(sample->save_reason));
    diag_print_hex(sample->status, sizeof(sample->status));
    printf("\",\"protection\":\"");
    diag_print_hex(sample->protection, sizeof(sample->protection));
    printf("\",\"dcdc\":\"");
    diag_print_hex(sample->dcdc, sizeof(sample->dcdc));
    printf("\",\"adcValidMask\":%u,\"adcDebug\":%u}\n",
           (unsigned)sample->adc_valid_mask, (unsigned)sample->adc_debug);
}

static void diag_print_power_window_json(uint8_t slot, const diag_power_slot_info_t *info,
                                         const diag_pmic_config_t *config, int current)
{
    printf("{\"type\":\"powerWindow\",\"slot\":%u,\"current\":%s,\"incident\":%s,"
           "\"formatVersion\":%u,\"bootSeq\":%" PRIu32
           ",\"count\":%" PRIu32 ",\"nextSampleSeq\":%" PRIu32 ",\"saves\":%" PRIu32
           ",\"lastSavedUptimeS\":%" PRIu32 ",\"lastSaveReason\":\"%s\","
           "\"pmic\":{\"firstErr\":%" PRId32 ",\"errorMask\":%" PRIu32 ",\"reg20_27\":\"",
           (unsigned)slot, (int)slot == current ? "true" : "false",
           slot == DIAG_POWER_INCIDENT_SLOT ? "true" : "false", info->format_version,
           info->boot_seq, info->count, info->next_sample_seq, info->saves,
           info->last_saved_uptime_s,
           diag_power_save_reason_name(info->last_save_reason), config->first_err,
           config->error_mask);
    diag_print_hex(config->power, sizeof(config->power));
    printf("\",\"reg80_86\":\"");
    diag_print_hex(config->dcdc, sizeof(config->dcdc));
    printf("\",\"reg50_57\":\"");
    diag_print_hex(config->thermal, sizeof(config->thermal));
    printf("\",\"irqEnable\":\"");
    diag_print_hex(config->irq_enable, sizeof(config->irq_enable));
    printf("\",\"irqStatusBeforeInit\":\"");
    diag_print_hex(config->irq_status, sizeof(config->irq_status));
    printf("\",\"adcCtrl\":%u}}\n", (unsigned)config->adc_ctrl);
}

int diag_esp_print_power(bool json)
{
    if (!diag_lock()) {
        return -2;
    }
    const uint8_t current = diag_power_current_slot();
    if (json) {
        printf("{\"type\":\"powerHistory\",\"historySlots\":%u,\"incidentSlot\":%u,"
               "\"capacityPerWindow\":%u,\"currentSlot\":%d,\"saveOk\":%s,\"saveErrors\":%" PRIu32
               ",\"rejected\":%" PRIu32
               ",\"periodicSaveS\":%u}\n",
               (unsigned)DIAG_POWER_HISTORY_SLOTS, (unsigned)DIAG_POWER_INCIDENT_SLOT,
               (unsigned)DIAG_POWER_CAPACITY,
               current < DIAG_POWER_HISTORY_SLOTS ? (int)current : -1,
               diag_power_last_save_ok() ? "true" : "false",
               (unsigned long)diag_power_save_failure_count(), diag_power_rejected(),
               (unsigned)DIAG_POWER_PERIODIC_SAVE_S);
    } else {
        printf("power history: windows=%u incidentSlot=%u capacity=%u/window current=%d periodic=%lus saveOk=%u saveErrors=%lu rejected=%lu\n",
               (unsigned)DIAG_POWER_HISTORY_SLOTS, (unsigned)DIAG_POWER_INCIDENT_SLOT,
               (unsigned)DIAG_POWER_CAPACITY, current < DIAG_POWER_HISTORY_SLOTS ? (int)current : -1,
               (unsigned long)DIAG_POWER_PERIODIC_SAVE_S, diag_power_last_save_ok(),
               (unsigned long)diag_power_save_failure_count(),
               (unsigned long)diag_power_rejected());
    }
    for (uint8_t slot = 0; slot < DIAG_POWER_SLOT_COUNT; ++slot) {
        diag_power_slot_info_t info;
        if (!diag_power_slot_info(slot, &info)) {
            continue;
        }
        const diag_pmic_config_t *config = diag_power_config(slot);
        if (json) {
            diag_print_power_window_json(slot, &info, config, (int)current);
        } else {
            printf("slot=%u kind=%s format=%u boot=%lu current=%u samples=%u nextSeq=%lu saves=%lu lastSave=%s@%lus\n",
                   (unsigned)slot, slot == DIAG_POWER_INCIDENT_SLOT ? "incident" : "history",
                   info.format_version, (unsigned long)info.boot_seq, slot == current,
                   (unsigned)info.count, (unsigned long)info.next_sample_seq,
                   (unsigned long)info.saves, diag_power_save_reason_name(info.last_save_reason),
                   (unsigned long)info.last_saved_uptime_s);
            printf("  pmic err=%ld mask=0x%lX reg20..27=", (long)config->first_err,
                   (unsigned long)config->error_mask);
            diag_print_hex(config->power, sizeof(config->power));
            printf(" reg80..86=");
            diag_print_hex(config->dcdc, sizeof(config->dcdc));
            printf("\n  reg50..57=");
            diag_print_hex(config->thermal, sizeof(config->thermal));
            printf(" adc=%02X irqEn=", (unsigned)config->adc_ctrl);
            diag_print_hex(config->irq_enable, sizeof(config->irq_enable));
            printf(" irqBeforeInit=");
            diag_print_hex(config->irq_status, sizeof(config->irq_status));
            printf("\n");
        }
        for (uint32_t i = 0; i < info.count; ++i) {
            const diag_power_sample_t *sample = diag_power_at(slot, i);
            if (json) {
                diag_print_power_sample_json(slot, info.boot_seq, sample);
            } else {
                char local[32] = "invalid";
                diag_power_local(sample, local);
                printf("  [%lu] rtc=%s up=%lus vbat=%u vsys=%u vbus=%u dieRaw=%u tsRaw=%u "
                       "pct=%u rec=%u flags=0x%04X err=%ld save=%s\n",
                       (unsigned long)sample->seq, local, (unsigned long)sample->uptime_s,
                       (unsigned)sample->vbat_mv, (unsigned)sample->vsys_mv,
                       (unsigned)sample->vbus_mv, (unsigned)sample->die_raw,
                       (unsigned)sample->ts_raw, (unsigned)sample->battery_pct,
                       (unsigned)sample->rec_state, (unsigned)sample->flags,
                       (long)sample->sample_err,
                       diag_power_save_reason_name(sample->save_reason));
                printf("       irqEn=%02X%02X%02X irqSts=%02X%02X%02X adc=%02X "
                       "reads=%lu/%lu heap=%lu/%lu\n",
                       sample->irq_enable[0], sample->irq_enable[1], sample->irq_enable[2],
                       sample->irq_status[0], sample->irq_status[1], sample->irq_status[2],
                       (unsigned)sample->adc_ctrl, (unsigned long)sample->read_ok,
                       (unsigned long)sample->read_errs, (unsigned long)sample->internal_free,
                       (unsigned long)sample->internal_min);
                printf("       adcRaw=");
                diag_print_hex(sample->adc_raw, sizeof(sample->adc_raw));
                printf(" adcErr=0x%lX espDeci=%d valid=0x%02X debug=%u\n",
                       (unsigned long)sample->adc_error_mask, (int)sample->esp_temp_cdec,
                       (unsigned)sample->adc_valid_mask, (unsigned)sample->adc_debug);
                printf("       status=%02X%02X protection=", sample->status[0], sample->status[1]);
                diag_print_hex(sample->protection, sizeof(sample->protection));
                printf(" dcdc=");
                diag_print_hex(sample->dcdc, sizeof(sample->dcdc));
                printf("\n");
            }
        }
    }
    diag_unlock();
    return 0;
}

bool diag_esp_expected_poweroff_consumed(void)
{
    return __atomic_load_n(&s_expected_manual_poweroff_consumed, __ATOMIC_ACQUIRE);
}

uint32_t diag_esp_copy_boot_history(diag_boot_record_t *out, uint32_t max_count,
                                    uint32_t *out_next_seq, bool *out_save_ok,
                                    uint32_t *out_rejected)
{
    if (!diag_lock()) {
        return 0u;
    }
    const uint32_t total = diag_history_count();
    const uint32_t n = (out != NULL && total > max_count) ? max_count : (out != NULL ? total : 0u);
    const uint32_t start = total - n;
    if (out != NULL) {
        for (uint32_t i = 0u; i < n; ++i) {
            const diag_boot_record_t *p = diag_history_at(start + i);
            if (p != NULL) {
                out[i] = *p;
            }
        }
    }
    if (out_next_seq != NULL) {
        *out_next_seq = diag_history_next_seq();
    }
    if (out_save_ok != NULL) {
        *out_save_ok = diag_history_last_save_ok();
    }
    if (out_rejected != NULL) {
        *out_rejected = diag_history_rejected();
    }
    diag_unlock();
    return n;
}

static bool diag_esp_copy_power_slot_locked(uint8_t slot, diag_esp_power_slot_snap_t *out)
{
    memset(out, 0, sizeof(*out));
    out->current_slot = diag_power_current_slot();
    out->valid = diag_power_slot_info(slot, &out->info);
    if (!out->valid) {
        return false;
    }
    const diag_pmic_config_t *cfg = diag_power_config(slot);
    if (cfg != NULL) {
        out->config = *cfg;
    }
    uint32_t c = out->info.count < DIAG_POWER_CAPACITY ? out->info.count : DIAG_POWER_CAPACITY;
    for (uint32_t i = 0u; i < c; ++i) {
        const diag_power_sample_t *s = diag_power_at(slot, i);
        if (s != NULL) {
            out->samples[i] = *s;
        } else {
            c = i;
            break;
        }
    }
    out->count = c;
    return true;
}

bool diag_esp_copy_power_slot(uint8_t slot, diag_esp_power_slot_snap_t *out)
{
    if (out == NULL || slot >= DIAG_POWER_SLOT_COUNT) {
        return false;
    }
    if (!diag_lock()) {
        return false;
    }
    const bool ok = diag_esp_copy_power_slot_locked(slot, out);
    diag_unlock();
    return ok;
}

uint32_t diag_esp_copy_all_power_slots(diag_esp_power_slot_snap_t *out_slots, uint32_t max_slots)
{
    if (out_slots == NULL || max_slots == 0u) {
        return 0u;
    }
    if (!diag_lock()) {
        return 0u;
    }
    const uint32_t n = max_slots < DIAG_POWER_SLOT_COUNT ? max_slots : DIAG_POWER_SLOT_COUNT;
    for (uint32_t i = 0u; i < n; ++i) {
        (void)diag_esp_copy_power_slot_locked((uint8_t)i, &out_slots[i]);
    }
    diag_unlock();
    return n;
}

void diag_esp_get_store_stats(diag_esp_store_stats_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!diag_lock()) {
        memset(out, 0, sizeof(*out));
        return;
    }
    out->last_save_ok = diag_power_last_save_ok();
    out->save_errors = diag_power_save_failure_count();
    out->rejected = diag_power_rejected();
    out->history_rejected = diag_history_rejected();
    out->history_save_ok = diag_history_last_save_ok();
    out->current_slot = diag_power_current_slot();
    diag_unlock();
}
