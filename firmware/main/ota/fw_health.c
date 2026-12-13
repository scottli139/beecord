#include "fw_health.h"

#include "buzz_sdcard.h"
#include "buzz_fw.h"
#include "esp_log.h"
#include "fw_update.h"
#include "fw_health_policy.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sys/power_axp.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "ui/ui_task.h"

static const char *TAG = "fw_health";
static TaskHandle_t s_task;

static bool sample_healthy(void)
{
    const bool ui_ready = ui_is_ready();
    const bool storage_ready = buzz_sdcard_mounted();
    rtc_datetime_t now;
    bool oscillator_stopped = false;
    const esp_err_t rtc_rc = rtc_pcf_read(&now, &oscillator_stopped);
    const bool rtc_valid = rtc_rc == ESP_OK && rtc_datetime_valid(&now);
    uint8_t pct = 0xFF;
    uint32_t read_ok = 0;
    uint32_t read_errors = 0;
    power_axp_get_debug(NULL, NULL, &pct, NULL, &read_ok, &read_errors);
    ESP_LOGI(TAG, "health ui=%d storage=%d rtc=%s valid=%d stopped=%d pct=%u pmic_ok=%lu pmic_err=%lu",
             ui_ready, storage_ready, esp_err_to_name(rtc_rc), rtc_valid, oscillator_stopped,
             pct, (unsigned long)read_ok, (unsigned long)read_errors);
    return ui_ready && storage_ready && rtc_valid && pct != 0xFF && read_ok > 0;
}

static void health_task(void *arg)
{
    (void)arg;
    fw_health_progress_t progress = {0};
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        const fw_health_result_t result = fw_health_policy_next(&progress, sample_healthy());
        if (result == FW_HEALTH_CONTINUE) {
            continue;
        }
        if (result == FW_HEALTH_ROLLBACK) {
            ESP_LOGE(TAG, "first-boot health check failed after %u samples", progress.samples);
            (void)fw_update_complete_health_check(buzz_fw_context(), false);
            break;
        }
        const fw_update_error_t rc = fw_update_complete_health_check(buzz_fw_context(), true);
        if (rc != FW_UPDATE_OK) {
            ESP_LOGE(TAG, "confirm new app failed: %s", fw_update_error_name(rc));
        } else {
            ESP_LOGI(TAG, "first-boot health check passed; new app confirmed");
        }
        break;
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t fw_health_start(void)
{
    if (fw_update_state(buzz_fw_context()) != FW_UPDATE_STATE_PENDING_VERIFY) {
        return ESP_OK;
    }
    if (s_task != NULL) {
        return ESP_OK;
    }
    const BaseType_t rc = xTaskCreate(health_task, "fw_health", 8192, NULL, 2, &s_task);
    if (rc != pdPASS) {
        (void)fw_update_complete_health_check(buzz_fw_context(), false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
