// Beecord 提示音 ESP 侧播放实现（beep_play.c，M5.2；PR0 句柄单例化与失败回滚）。
// 16kHz/16bit 单声道正弦 + 5ms 线性起止包络（防爆音）。
//
// 播放时序（M5.2 实机听辨失败后的定案，两次实验实锤）：
// - I2S DMA 缓冲深度 ~200ms：esp_codec_dev_write 只把数据顶进 DMA，立即 close
//   会把未播出的部分全部截掉（80ms 短音全灭、300ms 长音只剩 ~100ms 碎片）。
//   故收尾再写 250ms 静音——write 的阻塞特性会把真实音频全部顶出去播完。
// - ES8311 模拟上电/解静音有爬坡：open 后紧跟的短音会被吞，前导先写 100ms 静音。
//
// PR0 生命周期约束：bsp_audio_codec_speaker_init 每次都会新建 spk/es8311/i2c_ctrl/gpio_if 四块
// 堆对象且 esp_codec_dev_delete 不释放子接口——因此扬声器实例只在首次创建一次并常驻复用，
// 每次播放仅 esp_codec_dev_open/set_out_vol/write/close；多任务调用方由 s_spk_mux 串行化。
#include "beep_play.h"

#include <inttypes.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>

#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// M_PI 在严格 ANSI 下不可见（newlib），自定义常量稳妥
#define BEEP_PI 3.14159265358979323846

static const char *TAG = "beep";

#define BEEP_SAMPLE_RATE 16000u
#define BEEP_CHANNELS 1u
#define BEEP_BITS 16u
#define BEEP_ENV_MS 5u            // 起止包缘时长（防爆音）
#define BEEP_OUT_VOL 60           // 默认扬声器音量 0~100（听辨后用户觉得轻再调）
#define BEEP_LEAD_IN_MS 100u      // 前导静音：等 ES8311 模拟爬坡过去（M5.2 实锤）
#define BEEP_TAIL_MS 250u         // 收尾静音：把 DMA 里未播出的真实音频顶完（M5.2 实锤）
#define BEEP_SPK_MAX_ATTEMPTS 3u
#define BEEP_SPK_RETRY_DELAY_MS 20u
// 缓冲按调试上限 2000ms 音长分配（64KB PSRAM；事件音最长仅 300ms）——
// 曾按事件最长 420ms 分配，beep t 1000（1s 音）越界写堆 → queue assert 实锤
#define BEEP_TONE_MAX_SAMPLES (2000u * BEEP_SAMPLE_RATE / 1000)

// 单音 PCM 缓冲（按 2000ms 上限 64KB；静态内部 RAM 会把 LVGL DMA 行缓冲挤出
// 分配失败——M5.2 实机实锤，改 PSRAM 惰性分配）
static int16_t *s_pcm;
static esp_codec_dev_handle_t s_spk_handle;
static SemaphoreHandle_t s_spk_mux;
static portMUX_TYPE s_spk_mux_init_lock = portMUX_INITIALIZER_UNLOCKED;
static atomic_int s_players_active = 0;
static uint32_t s_spk_create_calls;
static uint32_t s_spk_open_calls;
static uint32_t s_spk_open_failures;
static uint32_t s_spk_play_errors;

static int16_t *beep_pcm_buf(void)
{
    if (s_pcm == NULL) {
        s_pcm = heap_caps_malloc(BEEP_TONE_MAX_SAMPLES * sizeof(int16_t),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return s_pcm;
}

// 生成单个正音：freq 正弦 + 线性起止包络
static size_t synth_tone(uint16_t freq_hz, uint16_t dur_ms)
{
    size_t n = (size_t)dur_ms * BEEP_SAMPLE_RATE / 1000;
    size_t env = (size_t)BEEP_ENV_MS * BEEP_SAMPLE_RATE / 1000;
    if (env * 2 > n) {
        env = n / 4; // 极短音（40ms）包络收窄
    }
    for (size_t i = 0; i < n; i++) {
        double ph = 2.0 * BEEP_PI * (double)freq_hz * (double)i / (double)BEEP_SAMPLE_RATE;
        double amp = 0.6; // 振幅余量（防爆音）
        if (i < env) {
            amp *= (double)i / (double)env;
        } else if (i >= n - env) {
            amp *= (double)(n - 1 - i) / (double)env;
        }
        s_pcm[i] = (int16_t)(32767.0 * amp * sin(ph));
    }
    return n;
}

// 写一段静音（前导/收尾/音间共用）
static esp_err_t write_silence(esp_codec_dev_handle_t spk, uint16_t dur_ms)
{
    size_t bytes = (size_t)dur_ms * BEEP_SAMPLE_RATE / 1000 * sizeof(int16_t);
    memset(s_pcm, 0, bytes);
    return esp_codec_dev_write(spk, s_pcm, (int)bytes) == ESP_CODEC_DEV_OK ? ESP_OK
                                                                           : ESP_FAIL;
}

static bool spk_mux_ensure(void)
{
    if (s_spk_mux != NULL) {
        return true;
    }
    portENTER_CRITICAL(&s_spk_mux_init_lock);
    if (s_spk_mux == NULL) {
        s_spk_mux = xSemaphoreCreateMutex();
    }
    portEXIT_CRITICAL(&s_spk_mux_init_lock);
    return s_spk_mux != NULL;
}

static esp_err_t spk_create_once_locked(void)
{
    if (s_spk_handle != NULL) {
        return ESP_OK;
    }
    for (uint32_t i = 0; i < BEEP_SPK_MAX_ATTEMPTS; i++) {
        s_spk_create_calls++;
        esp_codec_dev_handle_t spk = board_audio_codec_speaker_init();
        if (spk != NULL) {
            s_spk_handle = spk;
            return ESP_OK;
        }
        ESP_LOGW(TAG, "speaker create attempt %" PRIu32 " failed", i + 1u);
        if (i + 1u < BEEP_SPK_MAX_ATTEMPTS) {
            vTaskDelay(pdMS_TO_TICKS(BEEP_SPK_RETRY_DELAY_MS));
        }
    }
    ESP_LOGE(TAG, "speaker create failed after %u attempts", (unsigned)BEEP_SPK_MAX_ATTEMPTS);
    return ESP_FAIL;
}

static esp_err_t spk_open_with_retry_locked(esp_codec_dev_sample_info_t *fs, int vol)
{
    for (uint32_t i = 0; i < BEEP_SPK_MAX_ATTEMPTS; i++) {
        s_spk_open_calls++;
        const int ret = esp_codec_dev_open(s_spk_handle, fs);
        if (ret == ESP_CODEC_DEV_OK) {
            if (esp_codec_dev_set_out_vol(s_spk_handle, vol) == ESP_CODEC_DEV_OK) {
                return ESP_OK;
            }
            ESP_LOGW(TAG, "set_out_vol failed on attempt %" PRIu32, i + 1u);
        } else {
            ESP_LOGW(TAG, "speaker open failed: %d on attempt %" PRIu32, ret, i + 1u);
        }
        // 清理可能部分成功的 output_opened 与 I2S TX 状态后再重试
        (void)esp_codec_dev_close(s_spk_handle);
        s_spk_open_failures++;
        if (i + 1u < BEEP_SPK_MAX_ATTEMPTS) {
            vTaskDelay(pdMS_TO_TICKS(BEEP_SPK_RETRY_DELAY_MS));
        }
    }
    return ESP_FAIL;
}

// 调用方须保证 tones != NULL 且 tone_count > 0
static esp_err_t play_tones(const beep_tone_t *tones, uint8_t tone_count, int vol)
{
    atomic_fetch_add_explicit(&s_players_active, 1, memory_order_relaxed);
    esp_err_t ret = ESP_FAIL;
    if (!spk_mux_ensure() || xSemaphoreTake(s_spk_mux, portMAX_DELAY) != pdTRUE) {
        goto out_active;
    }

    ret = spk_create_once_locked();
    if (ret != ESP_OK) {
        goto out_unlock;
    }
    if (beep_pcm_buf() == NULL) {
        ret = ESP_ERR_NO_MEM;
        ESP_LOGE(TAG, "pcm buffer alloc failed");
        goto out_unlock;
    }

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = BEEP_SAMPLE_RATE,
        .channel = BEEP_CHANNELS,
        .bits_per_sample = BEEP_BITS,
    };
    ret = spk_open_with_retry_locked(&fs, vol);
    if (ret != ESP_OK) {
        goto out_unlock;
    }

    ret = write_silence(s_spk_handle, BEEP_LEAD_IN_MS);
    if (ret != ESP_OK) {
        goto out_close;
    }
    for (uint8_t i = 0; i < tone_count; i++) {
        size_t n = synth_tone(tones[i].freq_hz, tones[i].dur_ms);
        if (esp_codec_dev_write(s_spk_handle, s_pcm, (int)(n * sizeof(int16_t))) !=
            ESP_CODEC_DEV_OK) {
            ret = ESP_FAIL;
            goto out_close;
        }
        if (i + 1u < tone_count) {
            ret = write_silence(s_spk_handle, BEEP_GAP_MS);
            if (ret != ESP_OK) {
                goto out_close;
            }
        }
    }
    ret = write_silence(s_spk_handle, BEEP_TAIL_MS);
    if (ret != ESP_OK) {
        goto out_close;
    }

out_close:
    if (esp_codec_dev_close(s_spk_handle) != ESP_CODEC_DEV_OK && ret == ESP_OK) {
        ret = ESP_FAIL;
    }
    if (ret != ESP_OK) {
        s_spk_play_errors++;
    } else {
        ESP_LOGI(TAG, "beep done (tones=%u vol=%d)", (unsigned)tone_count, vol);
    }
out_unlock:
    (void)xSemaphoreGive(s_spk_mux);
out_active:
    atomic_fetch_sub_explicit(&s_players_active, 1, memory_order_relaxed);
    return ret;
}

esp_err_t beep_play(beep_event_t evt)
{
    if (!beep_is_enabled()) {
        return ESP_OK; // 全局关闭：静默（M5.4 起经 settings NVS 持久化）
    }
    uint8_t tone_count = 0;
    const beep_tone_t *tones = beep_get_sequence(evt, &tone_count);
    if (tones == NULL || tone_count == 0) {
        ESP_LOGE(TAG, "invalid beep event %d", (int)evt);
        return ESP_ERR_INVALID_ARG;
    }
    return play_tones(tones, tone_count, BEEP_OUT_VOL);
}

esp_err_t beep_play_tone(uint16_t freq_hz, uint16_t dur_ms, int vol)
{
    if (!beep_is_enabled()) {
        return ESP_OK;
    }
    beep_tone_t t = {freq_hz, dur_ms};
    return play_tones(&t, 1, vol);
}

bool beep_is_busy(void)
{
    return atomic_load_explicit(&s_players_active, memory_order_relaxed) > 0;
}

void beep_play_get_diag(beep_play_diag_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_spk_mux != NULL && xSemaphoreTake(s_spk_mux, portMAX_DELAY) == pdTRUE) {
        out->create_calls = s_spk_create_calls;
        out->open_calls = s_spk_open_calls;
        out->open_failures = s_spk_open_failures;
        out->play_errors = s_spk_play_errors;
        out->cached = s_spk_handle != NULL;
        out->players_active = (uint32_t)atomic_load_explicit(&s_players_active, memory_order_relaxed);
        (void)xSemaphoreGive(s_spk_mux);
        return;
    }
    out->create_calls = s_spk_create_calls;
    out->open_calls = s_spk_open_calls;
    out->open_failures = s_spk_open_failures;
    out->play_errors = s_spk_play_errors;
    out->cached = s_spk_handle != NULL;
    out->players_active = (uint32_t)atomic_load_explicit(&s_players_active, memory_order_relaxed);
}
