// Beecord 音频采集封装实现（M2）。初始化序列与官方 05_Spec_Analyzer 的
// bsp_extra_codec_set_fs 同路径，参数取 16kHz/16bit/2ch（默认 33dB，用户增益记忆）。
#include "buzz_audio.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "buzz_audio";

#define BUZA_CREATE_MAX_ATTEMPTS 3u
#define BUZA_OPEN_MAX_ATTEMPTS 3u
#define BUZA_RETRY_DELAY_MS 20u

// 实例常驻：buzz_recorder_init 缓存同一 esp_codec_dev_handle_t 指针，进程内只 close/open 复用，绝不 delete。
static esp_codec_dev_handle_t s_mic_handle;
static SemaphoreHandle_t s_mic_mux;
static portMUX_TYPE s_mic_mux_init_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_mic_hw_open;
static float s_mic_gain_db = BUZA_MIC_GAIN_DEFAULT_DB;
static uint32_t s_mic_create_calls;
static uint32_t s_mic_create_failures;
static uint32_t s_mic_open_calls;
static uint32_t s_mic_open_failures;
static uint32_t s_mic_close_calls;

static bool mic_mux_ensure(void)
{
    if (s_mic_mux != NULL) {
        return true;
    }
    portENTER_CRITICAL(&s_mic_mux_init_lock);
    if (s_mic_mux == NULL) {
        s_mic_mux = xSemaphoreCreateMutex();
    }
    portEXIT_CRITICAL(&s_mic_mux_init_lock);
    return s_mic_mux != NULL;
}

static bool mic_lock(void)
{
    return mic_mux_ensure() && xSemaphoreTake(s_mic_mux, portMAX_DELAY) == pdTRUE;
}

static void mic_unlock(void)
{
    (void)xSemaphoreGive(s_mic_mux);
}

static esp_err_t mic_create_once_locked(void)
{
    if (s_mic_handle != NULL) {
        return ESP_OK;
    }
    for (uint32_t i = 0; i < BUZA_CREATE_MAX_ATTEMPTS; i++) {
        s_mic_create_calls++;
        esp_codec_dev_handle_t mic = board_audio_codec_microphone_init();
        if (mic != NULL) {
            s_mic_handle = mic;
            return ESP_OK;
        }
        s_mic_create_failures++;
        ESP_LOGW(TAG, "mic create attempt %" PRIu32 " failed", i + 1u);
        if (i + 1u < BUZA_CREATE_MAX_ATTEMPTS) {
            vTaskDelay(pdMS_TO_TICKS(BUZA_RETRY_DELAY_MS));
        }
    }
    ESP_LOGE(TAG, "mic create failed after %u attempts", (unsigned)BUZA_CREATE_MAX_ATTEMPTS);
    return ESP_FAIL;
}

static int mic_close_hw_locked(void)
{
    const int ret = esp_codec_dev_close(s_mic_handle);
    s_mic_close_calls++;
    s_mic_hw_open = false;
    return ret;
}

static esp_err_t mic_open_hw_locked(void)
{
    if (s_mic_hw_open && s_mic_handle != NULL) {
        return ESP_OK;
    }
    const esp_err_t cr = mic_create_once_locked();
    if (cr != ESP_OK) {
        return cr;
    }

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = BUZZ_AUDIO_SAMPLE_RATE,
        .channel = BUZZ_AUDIO_CHANNELS,
        .bits_per_sample = BUZZ_AUDIO_BITS,
        // channel_mask = 0：不过滤通道（双麦全收，软件混单声道）
    };
    for (uint32_t i = 0; i < BUZA_OPEN_MAX_ATTEMPTS; i++) {
        s_mic_open_calls++;
        const int ret = esp_codec_dev_open(s_mic_handle, &fs);
        if (ret == ESP_CODEC_DEV_OK) {
            const int gr = esp_codec_dev_set_in_gain(s_mic_handle, s_mic_gain_db);
            if (gr == ESP_CODEC_DEV_OK) {
                s_mic_hw_open = true;
                ESP_LOGI(TAG, "mic ready: %uHz/%ubit/%uch gain=%.1fdB%s",
                         BUZZ_AUDIO_SAMPLE_RATE, BUZZ_AUDIO_BITS, BUZZ_AUDIO_CHANNELS,
                         (double)s_mic_gain_db, i > 0u ? " (retried)" : "");
                return ESP_OK;
            }
            ESP_LOGW(TAG, "set_in_gain failed (%d) on attempt %" PRIu32, gr, i + 1u);
        } else {
            ESP_LOGW(TAG, "esp_codec_dev_open failed: %d on attempt %" PRIu32, ret, i + 1u);
        }
        // esp_codec_dev_open 部分失败可能留下 input_opened=true 和已 enable 的 I2S RX，
        // close 会将 opened 标志清零并关闭底层通道，保证下次重试不被“已打开”短路。
        (void)mic_close_hw_locked();
        s_mic_open_failures++;
        if (i + 1u < BUZA_OPEN_MAX_ATTEMPTS) {
            vTaskDelay(pdMS_TO_TICKS(BUZA_RETRY_DELAY_MS));
        }
    }
    ESP_LOGE(TAG, "mic open failed after %u attempts", (unsigned)BUZA_OPEN_MAX_ATTEMPTS);
    return ESP_FAIL;
}

esp_err_t buzz_audio_open_mic(esp_codec_dev_handle_t *out_handle)
{
    if (out_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!mic_lock()) {
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t ret = mic_open_hw_locked();
    const esp_codec_dev_handle_t handle = s_mic_handle;
    mic_unlock();
    if (ret != ESP_OK) {
        return ret;
    }
    *out_handle = handle;
    return ESP_OK;
}

esp_err_t buzz_audio_set_in_gain(float db)
{
    if (db < 0.0f || db > 37.5f) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!mic_lock()) {
        return ESP_ERR_NO_MEM;
    }
    if (s_mic_handle == NULL) {
        mic_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_mic_hw_open) {
        s_mic_gain_db = db;
        mic_unlock();
        return ESP_OK;
    }
    const int ret = esp_codec_dev_set_in_gain(s_mic_handle, db);
    if (ret == ESP_CODEC_DEV_OK) {
        s_mic_gain_db = db;
    }
    mic_unlock();
    return ret == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t buzz_audio_close_mic(esp_codec_dev_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!mic_lock()) {
        return ESP_ERR_NO_MEM;
    }
    int ret;
    if (handle == s_mic_handle) {
        ret = mic_close_hw_locked();
    } else {
        ret = esp_codec_dev_close(handle);
    }
    mic_unlock();
    return ret == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t buzz_audio_deinit_mic(esp_codec_dev_handle_t handle)
{
    return buzz_audio_close_mic(handle);
}

void buzz_audio_get_diag(buzz_audio_diag_t *out)
{
    if (out == NULL) {
        return;
    }
    const bool locked = (s_mic_mux != NULL) && mic_lock();
    out->hw_open = s_mic_hw_open;
    out->gain_db = s_mic_gain_db;
    out->create_calls = s_mic_create_calls;
    out->create_failures = s_mic_create_failures;
    out->open_calls = s_mic_open_calls;
    out->open_failures = s_mic_open_failures;
    out->close_calls = s_mic_close_calls;
    if (locked) {
        mic_unlock();
    }
}
