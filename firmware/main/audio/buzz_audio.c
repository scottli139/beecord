// Beecord 音频采集封装实现（M2）。初始化序列与官方 05_Spec_Analyzer 的
// bsp_extra_codec_set_fs 同路径，参数取 16kHz/16bit/2ch（默认 33dB，用户增益记忆）。
#include "buzz_audio.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>

#include "beep_play.h"
#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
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
static uint32_t s_mic_hold_cnt;
static bool s_mic_was_idle_closed;
static uint32_t s_mic_idle_close_calls;
static uint32_t s_mic_idle_close_errs;
static uint32_t s_mic_idle_reopens;
static uint32_t s_mic_open_round_fails_total;
static uint8_t s_mic_consec_round_fails;
static uint32_t s_mic_last_open_hw_ms;
static uint32_t s_mic_max_open_hw_ms;
static uint32_t s_mic_idle_tx_quiesce_ok;

static void mic_note_open_hw_elapsed_locked(int64_t start_us)
{
    const int64_t dt = esp_timer_get_time() - start_us;
    const uint32_t ms = dt > 0 ? (uint32_t)(dt / 1000LL) : 0u;
    s_mic_last_open_hw_ms = ms;
    if (ms > s_mic_max_open_hw_ms) {
        s_mic_max_open_hw_ms = ms;
    }
}

static void mic_note_open_round_fail_locked(void)
{
    s_mic_open_round_fails_total++;
    if (s_mic_consec_round_fails < 255u) {
        s_mic_consec_round_fails++;
    }
}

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

// 麦硬件会话事件时间线环（st:1=CLOSE_B 2=CLOSE_E 3=OPEN_B 4=OPEN_OK 5=OPEN_FAIL）
#define MIC_EV_CAP 48u
static volatile uint32_t s_mic_ev_t[MIC_EV_CAP];
static volatile uint32_t s_mic_ev_seq[MIC_EV_CAP];
static volatile uint8_t s_mic_ev_st[MIC_EV_CAP];
static uint32_t s_mic_ev_next;

static void mic_ev_push(uint8_t kind)
{
    const uint32_t n = __atomic_fetch_add(&s_mic_ev_next, 1u, __ATOMIC_RELAXED);
    const uint32_t slot = n % MIC_EV_CAP;
    s_mic_ev_st[slot] = kind;
    s_mic_ev_t[slot] = (uint32_t)(esp_timer_get_time() / 1000LL);
    s_mic_ev_seq[slot] = n + 1u;
}

uint32_t buzz_audio_copy_mic_events(buzz_audio_mic_event_t *out, uint32_t max_items)
{
    if (out == NULL || max_items == 0u) {
        return 0u;
    }
    const uint32_t total = __atomic_load_n(&s_mic_ev_next, __ATOMIC_RELAXED);
    const uint32_t start = total > MIC_EV_CAP ? total - MIC_EV_CAP : 0u;
    uint32_t n_out = 0u;
    for (uint32_t n = start; n < total && n_out < max_items; n++) {
        for (uint32_t k = 0; k < MIC_EV_CAP; k++) {
            if (s_mic_ev_seq[k] == n + 1u) {
                out[n_out].seq = s_mic_ev_seq[k];
                out[n_out].t_ms = s_mic_ev_t[k];
                out[n_out].kind = s_mic_ev_st[k];
                n_out++;
                break;
            }
        }
    }
    return n_out;
}

void buzz_audio_dump_mic_events(void)
{
    static const char *const names[] = {"?", "CLOSE_B", "CLOSE_E", "OPEN_B", "OPEN_OK", "OPEN_FAIL"};
    const uint32_t total = __atomic_load_n(&s_mic_ev_next, __ATOMIC_RELAXED);
    const uint32_t start = total > MIC_EV_CAP ? total - MIC_EV_CAP : 0u;
    for (uint32_t n = start; n < total; n++) {
        for (uint32_t k = 0; k < MIC_EV_CAP; k++) {
            if (s_mic_ev_seq[k] == n + 1u) {
                const uint8_t kind = s_mic_ev_st[k];
                printf("micev t=%lums %s\n", (unsigned long)s_mic_ev_t[k],
                       kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "?");
                break;
            }
        }
    }
}

static int mic_close_hw_locked(void)
{
    mic_ev_push(1u);
    const int ret = esp_codec_dev_close(s_mic_handle);
    s_mic_close_calls++;
    s_mic_hw_open = false;
    mic_ev_push(2u);
    return ret;
}

static esp_err_t mic_open_hw_locked(void)
{
    if (s_mic_hw_open && s_mic_handle != NULL) {
        s_mic_consec_round_fails = 0u;
        return ESP_OK;
    }
    const int64_t t_start_us = esp_timer_get_time();
    const esp_err_t cr = mic_create_once_locked();
    if (cr != ESP_OK) {
        mic_note_open_hw_elapsed_locked(t_start_us);
        mic_note_open_round_fail_locked();
        return cr;
    }

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = BUZZ_AUDIO_SAMPLE_RATE,
        .channel = BUZZ_AUDIO_CHANNELS,
        .bits_per_sample = BUZZ_AUDIO_BITS,
        // channel_mask = 0：不过滤通道（双麦全收，软件混单声道）
    };
    mic_ev_push(3u);
    for (uint32_t i = 0; i < BUZA_OPEN_MAX_ATTEMPTS; i++) {
        s_mic_open_calls++;
        const int ret = esp_codec_dev_open(s_mic_handle, &fs);
        if (ret == ESP_CODEC_DEV_OK) {
            const int gr = esp_codec_dev_set_in_gain(s_mic_handle, s_mic_gain_db);
            if (gr == ESP_CODEC_DEV_OK) {
                mic_note_open_hw_elapsed_locked(t_start_us);
                s_mic_hw_open = true;
                mic_ev_push(4u);
                s_mic_consec_round_fails = 0u;
                if (s_mic_was_idle_closed) {
                    s_mic_idle_reopens++;
                    s_mic_was_idle_closed = false;
                }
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
    mic_note_open_hw_elapsed_locked(t_start_us);
    mic_note_open_round_fail_locked();
    mic_ev_push(5u);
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
    out->hold_cnt = s_mic_hold_cnt;
    out->was_idle_closed = s_mic_was_idle_closed;
    out->idle_close_calls = s_mic_idle_close_calls;
    out->idle_close_errs = s_mic_idle_close_errs;
    out->idle_reopens = s_mic_idle_reopens;
    out->open_round_fails_total = s_mic_open_round_fails_total;
    out->consec_round_fails = s_mic_consec_round_fails;
    out->last_open_hw_ms = s_mic_last_open_hw_ms;
    out->max_open_hw_ms = s_mic_max_open_hw_ms;
    out->idle_tx_quiesce_ok = s_mic_idle_tx_quiesce_ok;
    if (locked) {
        mic_unlock();
    }
}

esp_err_t buzz_audio_mic_acquire_for_start(void)
{
    if (!mic_lock()) {
        return ESP_ERR_NO_MEM;
    }
    s_mic_hold_cnt++;
    const esp_err_t ret = mic_open_hw_locked();
    if (ret != ESP_OK) {
        if (s_mic_hold_cnt > 0u) {
            s_mic_hold_cnt--;
        }
        mic_unlock();
        return ret;
    }
    mic_unlock();
    return ESP_OK;
}

void buzz_audio_mic_release_after_start(void)
{
    if (!mic_lock()) {
        return;
    }
    if (s_mic_hold_cnt > 0u) {
        s_mic_hold_cnt--;
    }
    mic_unlock();
}

bool buzz_audio_policy_mic_sync(bool allow_idle_close, bool reopen_closed)
{
    if (!mic_lock()) {
        return false;
    }
    if (allow_idle_close) {
        if (s_mic_hold_cnt != 0u || beep_is_busy()) {
            mic_unlock();
            return false;
        }
        bool closed_now = false;
        if (s_mic_hw_open) {
            s_mic_idle_close_calls++;
            const int ret = mic_close_hw_locked();
            if (ret != ESP_CODEC_DEV_OK) {
                s_mic_idle_close_errs++;
                s_mic_was_idle_closed = false;
                // close 返回异常时保守恢复打开，避免麦留在未知半关状态
                (void)mic_open_hw_locked();
                mic_unlock();
                return false;
            }
            s_mic_was_idle_closed = true;
            closed_now = true;
        }
        // P2：只要麦确认空闲关闭且无提示音占用，幂等静默 TX（本来就关着时也清理被 BSP 预使能等留下的 TX 使能）；
        // 幂等静默在已 disabled 通道上为纯状态检查无 I2C，计数只在本次新关麦时递增以保持与 idleClose 1:1。
        if (!beep_is_busy() && board_audio_quiesce_idle_tx() == ESP_OK && closed_now) {
            s_mic_idle_tx_quiesce_ok++;
        }
        mic_unlock();
        return closed_now;
    }
    if (!reopen_closed) {
        mic_unlock();
        return false;
    }
    if (!s_mic_hw_open && s_mic_was_idle_closed) {
        (void)mic_open_hw_locked();
        mic_unlock();
        return s_mic_hw_open;
    }
    mic_unlock();
    return false;
}

void buzz_audio_clear_mic_consec_fails(void)
{
    if (!mic_lock()) {
        return;
    }
    s_mic_consec_round_fails = 0u;
    mic_unlock();
}
