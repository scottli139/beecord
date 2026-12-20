#include "diag_esp.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "diag_history.h"
#include "fw_version.h"
#include "power_axp.h"
#include "rtc.h"
#include "rtc_pcf.h"
#include "settings.h"

static const char *TAG = "diag";
#define NVS_NS "bee_diag"
#define NVS_KEY "boots"

static nvs_handle_t s_h;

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

esp_err_t diag_esp_init(void)
{
    if (s_h != 0) {
        return ESP_OK;
    }
    const esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &s_h);
    if (ret != ESP_OK) {
        diag_history_init(NULL, NULL);
        ESP_LOGE(TAG, "nvs open %s failed (%s), runtime-only", NVS_NS, esp_err_to_name(ret));
        return ret;
    }
    static const diag_history_store_t store = {.load = blob_load, .save = blob_save};
    diag_history_init(&store, NULL);
    ESP_LOGI(TAG, "boot history loaded: %u/%u rejected=%u nextSeq=%lu",
             (unsigned)diag_history_count(), (unsigned)DIAG_HISTORY_CAPACITY,
             (unsigned)diag_history_rejected(), (unsigned long)diag_history_next_seq());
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
        record.vbat_mv = (uint16_t)(((uint16_t)(raw[2] & 0x1Fu) << 8) | raw[3]);
        record.battery_pct = raw[4];
        if ((raw[0] & 0x08u) != 0u && raw[4] <= 100u) {
            record.flags |= DIAG_FLAG_BATTERY_VALID;
            if (((raw[1] >> 5) & 0x03u) == 0x01u) {
                record.flags |= DIAG_FLAG_CHARGING;
            }
        }
    }

    const int rc = diag_history_append(&record);
    const uint32_t seq = diag_history_next_seq() - 1u;
    if (rc < 0) {
        ESP_LOGW(TAG, "boot history save failed rc=%d seq=%lu", rc, (unsigned long)seq);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "boot history seq=%lu reset=%u pmic_on=0x%02X pmic_off=0x%02X",
             (unsigned long)seq, (unsigned)record.reset_reason,
             (unsigned)record.pmic_on, (unsigned)record.pmic_off);
    return ESP_OK;
}
