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
#ifdef BEECORD_HAS_METRONOME
#include "freertos/queue.h"
#include "driver/i2s_common.h"
#include "esp_timer.h"
#include "metronome_model.h"
#include "metronome_seq.h"
#endif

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
static atomic_uint s_spk_create_calls = ATOMIC_VAR_INIT(0);
static atomic_uint s_spk_open_calls = ATOMIC_VAR_INIT(0);
static atomic_uint s_spk_open_failures = ATOMIC_VAR_INIT(0);
static atomic_uint s_spk_play_errors = ATOMIC_VAR_INIT(0);
#ifdef BEECORD_HAS_METRONOME
#define BEEP_SPK_OWNER_NONE 0u
#define BEEP_SPK_OWNER_TONES 1u
#define BEEP_SPK_OWNER_STREAM 2u
static uint8_t s_spk_owner = BEEP_SPK_OWNER_NONE; // 受 s_spk_mux 保护

typedef struct {
    uint32_t session_id;
    uint32_t ticket;
    int vol_pct;
} beep_stream_job_t;

#define BEEP_STREAM_Q_LEN 8u
#define BEEP_STREAM_TASK_STACK 4096u
#define BEEP_STREAM_TASK_PRIO 4u
#define BEEP_STREAM_WRITE_TIMEOUT_MS 10u
#define BEEP_STREAM_STALL_LIMIT 50u // 连续 50 次 10ms 切片 0 字节进展（≈500ms）判流超时异常

static beep_play_stream_cbs_t s_stream_cbs;
static QueueHandle_t s_stream_q;
static SemaphoreHandle_t s_stream_idle_sem;
static TaskHandle_t s_stream_task_handle;
static portMUX_TYPE s_stream_ctl_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_ticket_next;
static uint32_t s_stop_watermark;
static int s_stop_reason = METRONOME_STOP_USER;
static uint32_t s_active_cnt; // 受 s_stream_ctl_lock 保护：已受理未完成 close 回调的会话数
static int16_t s_stream_buf[BEEP_STREAM_CHUNK_SAMPLES];
static atomic_uint s_stream_postlead_written = ATOMIC_VAR_INIT(0u);

static uint32_t stream_active_count(void)
{
    portENTER_CRITICAL(&s_stream_ctl_lock);
    const uint32_t n = s_active_cnt;
    portEXIT_CRITICAL(&s_stream_ctl_lock);
    return n;
}

static bool stream_ticket_stopped(uint32_t ticket, int *reason_out)
{
    portENTER_CRITICAL(&s_stream_ctl_lock);
    const bool stopped = ticket <= s_stop_watermark;
    const int r = s_stop_reason;
    portEXIT_CRITICAL(&s_stream_ctl_lock);
    if (stopped && reason_out != NULL) {
        *reason_out = r != 0 ? r : METRONOME_STOP_USER;
    }
    return stopped;
}

static void stream_dec_active(void)
{
    bool now_zero = false;
    portENTER_CRITICAL(&s_stream_ctl_lock);
    if (s_active_cnt > 0u) {
        s_active_cnt--;
    }
    now_zero = (s_active_cnt == 0u);
    portEXIT_CRITICAL(&s_stream_ctl_lock);
    if (now_zero && s_stream_idle_sem != NULL) {
        (void)xSemaphoreGive(s_stream_idle_sem);
    }
}

static esp_err_t stream_wait_idle_ms(uint32_t timeout_ms)
{
    const uint64_t deadline_ms = (uint64_t)(esp_timer_get_time() / 1000LL) + timeout_ms;
    for (;;) {
        if (stream_active_count() == 0u) {
            return ESP_OK;
        }
        const uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        if (now_ms >= deadline_ms) {
            return ESP_ERR_TIMEOUT;
        }
        uint32_t rem = (uint32_t)(deadline_ms - now_ms);
        if (rem > 20u) {
            rem = 20u;
        }
        if (s_stream_idle_sem != NULL) {
            (void)xSemaphoreTake(s_stream_idle_sem, pdMS_TO_TICKS(rem));
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
}

static void preempt_stream_for_beep(void)
{
    if (stream_active_count() == 0u) {
        return;
    }
    beep_play_stream_request_stop(METRONOME_STOP_BEEP_PREEMPT);
    (void)stream_wait_idle_ms(350u);
}
#endif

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
#ifdef BEECORD_HAS_METRONOME
    // 所有系统提示音（含 med_task 持 svc_lock 路径与开录提示音）统一先抢占并等待节拍器流会话 close，
    // 再拿 s_spk_mux 走原 open/write/close；节拍器独立发声不受 beep_is_enabled 影响，但系统音仍抢占它。
    preempt_stream_for_beep();
#endif
    if (!spk_mux_ensure() || xSemaphoreTake(s_spk_mux, portMAX_DELAY) != pdTRUE) {
        goto out_active;
    }
#ifdef BEECORD_HAS_METRONOME
    if (s_spk_owner == BEEP_SPK_OWNER_STREAM) {
        // 仅当抢占等待异常超时才可能走到：当前已持 s_spk_mux（流写不在并发执行），安全强制关闭。
        (void)esp_codec_dev_close(s_spk_handle);
        s_spk_owner = BEEP_SPK_OWNER_NONE;
    }
    s_spk_owner = BEEP_SPK_OWNER_TONES;
#endif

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
#ifdef BEECORD_HAS_METRONOME
    s_spk_owner = BEEP_SPK_OWNER_NONE;
#endif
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
    if (atomic_load_explicit(&s_players_active, memory_order_relaxed) > 0) {
        return true;
    }
#ifdef BEECORD_HAS_METRONOME
    // 节拍器流会话活跃期间同样视为音频输出占用，阻止低功耗路径空闲关麦/静默 TX 关断 I2S TX。
    if (stream_active_count() > 0u) {
        return true;
    }
#endif
    return false;
}

void beep_play_get_diag(beep_play_diag_t *out)
{
    if (out == NULL) {
        return;
    }
    // 诊断只读原子快照，绝不获取 s_spk_mux：防止状态打印/lpm 轮询与音频流写临界段相互拖住或放大优先级反转。
    out->create_calls = atomic_load_explicit(&s_spk_create_calls, memory_order_relaxed);
    out->open_calls = atomic_load_explicit(&s_spk_open_calls, memory_order_relaxed);
    out->open_failures = atomic_load_explicit(&s_spk_open_failures, memory_order_relaxed);
    out->play_errors = atomic_load_explicit(&s_spk_play_errors, memory_order_relaxed);
    out->cached = s_spk_handle != NULL;
    out->players_active = (uint32_t)atomic_load_explicit(&s_players_active, memory_order_relaxed);
}

#ifdef BEECORD_HAS_METRONOME
typedef enum {
    STREAM_SLICE_OK = 0,
    STREAM_SLICE_STOP = 1,
    STREAM_SLICE_ERROR = 2,
} stream_slice_res_t;

static int stream_check_stop_reason_now(void)
{
    if (s_stream_cbs.stop_check != NULL) {
        const int r = s_stream_cbs.stop_check(s_stream_cbs.ctx);
        if (r != 0) {
            return r;
        }
    }
    return 0;
}

// 在 s_spk_mux 内执行一次 ≤10ms 超时的 I2S 写切片；写前复查归属、水位、抢占与录音占用。
static stream_slice_res_t stream_write_slice(uint32_t ticket, void *tx, const int16_t *data,
                                             size_t samples, size_t *w_out, int *reason_io)
{
    *w_out = 0;
    if (s_spk_mux == NULL || xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(80)) != pdTRUE) {
        // 80ms 拿不到音频锁仅可能外部异常长占：按当前水位/检查器原因退出，绝不死等。
        int r = stream_check_stop_reason_now();
        if (r == 0) {
            (void)stream_ticket_stopped(ticket, &r);
        }
        *reason_io = r != 0 ? r : METRONOME_STOP_BEEP_PREEMPT;
        return STREAM_SLICE_STOP;
    }

    if (s_spk_owner != BEEP_SPK_OWNER_STREAM) {
        xSemaphoreGive(s_spk_mux);
        *reason_io = METRONOME_STOP_BEEP_PREEMPT;
        return STREAM_SLICE_STOP;
    }
    if (stream_ticket_stopped(ticket, reason_io)) {
        xSemaphoreGive(s_spk_mux);
        return STREAM_SLICE_STOP;
    }
    const int chk = stream_check_stop_reason_now();
    if (chk != 0) {
        *reason_io = chk;
        xSemaphoreGive(s_spk_mux);
        return STREAM_SLICE_STOP;
    }
    if (atomic_load_explicit(&s_players_active, memory_order_relaxed) > 0) {
        *reason_io = METRONOME_STOP_BEEP_PREEMPT;
        xSemaphoreGive(s_spk_mux);
        return STREAM_SLICE_STOP;
    }

    size_t bw = 0;
    const int64_t t_w0_us = esp_timer_get_time();
    const esp_err_t ret = i2s_channel_write((i2s_chan_handle_t)tx, data,
                                           samples * sizeof(int16_t), &bw,
                                           BEEP_STREAM_WRITE_TIMEOUT_MS);
    const int64_t w_cost_us = esp_timer_get_time() - t_w0_us;
    if (w_cost_us >= 200000LL) {
        ESP_LOGW(TAG, "stream i2s write slow: cost=%lld ms ret=%d bw=%u own=%u",
                 (long long)(w_cost_us / 1000LL), (int)ret,
                 (unsigned)(bw / sizeof(int16_t)), (unsigned)s_spk_owner);
    }
    if (ret != ESP_OK && ret != ESP_ERR_TIMEOUT) {
        s_spk_play_errors++;
        xSemaphoreGive(s_spk_mux);
        return STREAM_SLICE_ERROR;
    }
    // ESP_ERR_TIMEOUT 是 DMA 背压正常流控：按实际已拷贝字节数 bw 精确推进游标，不丢不重。
    *w_out = bw / sizeof(int16_t);
    xSemaphoreGive(s_spk_mux);
    return STREAM_SLICE_OK;
}

static void run_stream_session(const beep_stream_job_t *job)
{
    const uint32_t session_id = job->session_id;
    const uint32_t ticket = job->ticket;
    bool opened = false;
    esp_err_t stream_err = ESP_OK;
    int stop_reason = METRONOME_STOP_USER;
    void *tx = NULL;
    uint64_t t_postlead0_us = 0;
    uint32_t stall = 0;

    // 开前再查一次停止水位（覆盖排队期间收到停止）。
    if (stream_ticket_stopped(ticket, &stop_reason)) {
        goto finish;
    }

    if (!spk_mux_ensure() || xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(1200)) != pdTRUE) {
        stream_err = ESP_ERR_TIMEOUT;
        goto finish;
    }
    if (stream_ticket_stopped(ticket, &stop_reason)) {
        xSemaphoreGive(s_spk_mux);
        goto finish;
    }
    if (s_spk_owner == BEEP_SPK_OWNER_STREAM) {
        (void)esp_codec_dev_close(s_spk_handle);
        s_spk_owner = BEEP_SPK_OWNER_NONE;
    }
    s_spk_owner = BEEP_SPK_OWNER_TONES; // open 临界段暂归本任务独占，防外部触碰
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = BEEP_SAMPLE_RATE,
        .channel = BEEP_CHANNELS,
        .bits_per_sample = BEEP_BITS,
    };
    esp_err_t ret = spk_create_once_locked();
    if (ret == ESP_OK) {
        ret = spk_open_with_retry_locked(&fs, job->vol_pct);
    }
    if (ret != ESP_OK) {
        (void)esp_codec_dev_close(s_spk_handle);
        s_spk_owner = BEEP_SPK_OWNER_NONE;
        xSemaphoreGive(s_spk_mux);
        stream_err = ret;
        stop_reason = METRONOME_STOP_AUDIO_ERROR;
        goto finish;
    }
    tx = board_audio_tx_channel_handle();
    const int64_t tx_en_us = board_audio_tx_last_enable_us();
    if (tx == NULL) {
        (void)esp_codec_dev_close(s_spk_handle);
        s_spk_owner = BEEP_SPK_OWNER_NONE;
        xSemaphoreGive(s_spk_mux);
        stream_err = ESP_ERR_INVALID_STATE;
        stop_reason = METRONOME_STOP_AUDIO_ERROR;
        goto finish;
    }
    s_spk_owner = BEEP_SPK_OWNER_STREAM;
    // DMA 环共 1440 样本（90ms）首轮在 TX enable 时立即循环播放，W=0 写入 desc[0] 偏移 0 后
    // 于 tx_en + 90ms 播出；100ms 前导静音后首个会后样本 p=0 在 tx_en + (90+100)ms 播出。
    const int64_t en_anchor = tx_en_us > 0 ? tx_en_us : esp_timer_get_time();
    t_postlead0_us = (uint64_t)en_anchor +
                     (uint64_t)(METRONOME_DMA_RING_MS + METRONOME_LEAD_IN_MS) * 1000ULL;
    xSemaphoreGive(s_spk_mux);

    opened = true;
    if (s_stream_cbs.on_opened != NULL) {
        s_stream_cbs.on_opened(session_id, t_postlead0_us, s_stream_cbs.ctx);
    }

    // 会话级一次 100ms 前导静音（分 10ms 小块写，块间释放 s_spk_mux 并复查停止/录音）。
    memset(s_stream_buf, 0, sizeof(s_stream_buf));
    size_t lead_left = METRONOME_LEAD_IN_SAMPLES;
    while (lead_left > 0u) {
        const size_t n = lead_left > BEEP_STREAM_CHUNK_SAMPLES
                             ? BEEP_STREAM_CHUNK_SAMPLES
                             : lead_left;
        size_t w = 0;
        const stream_slice_res_t sr = stream_write_slice(ticket, tx, s_stream_buf, n,
                                                         &w, &stop_reason);
        if (sr == STREAM_SLICE_STOP) {
            goto finish;
        }
        if (sr == STREAM_SLICE_ERROR) {
            stream_err = ESP_FAIL;
            goto finish;
        }
        lead_left -= w;
        stall = (w == 0u) ? (stall + 1u) : 0u;
        if (stall > BEEP_STREAM_STALL_LIMIT) {
            stream_err = ESP_ERR_TIMEOUT;
            stop_reason = METRONOME_STOP_AUDIO_ERROR;
            goto finish;
        }
    }

    // 主循环：DMA 背压定速，纯 PCM 查表填充，循环内零 sin / 零 malloc / 不拿 LVGL 锁。
    atomic_store_explicit(&s_stream_postlead_written, 0u, memory_order_relaxed);
    uint64_t stream_pos = 0;
    size_t chunk_n = 0;
    size_t chunk_done = 0;
    stall = 0;
    for (;;) {
        int r0 = stream_check_stop_reason_now();
        if (r0 == 0) {
            (void)stream_ticket_stopped(ticket, &r0);
        }
        if (r0 != 0) {
            stop_reason = r0;
            break;
        }

        if (chunk_done >= chunk_n) {
            const size_t got = s_stream_cbs.fill != NULL
                                   ? s_stream_cbs.fill(session_id, stream_pos,
                                                      BEEP_STREAM_CHUNK_SAMPLES,
                                                      s_stream_buf, s_stream_cbs.ctx)
                                   : 0u;
            if (got == 0u || got > BEEP_STREAM_CHUNK_SAMPLES) {
                stop_reason = METRONOME_STOP_USER;
                break;
            }
            chunk_n = got;
            chunk_done = 0;
        }

        size_t w = 0;
        int r = stop_reason;
        const stream_slice_res_t sr = stream_write_slice(
            ticket, tx, s_stream_buf + chunk_done, chunk_n - chunk_done, &w, &r);
        if (sr == STREAM_SLICE_STOP) {
            stop_reason = r;
            break;
        }
        if (sr == STREAM_SLICE_ERROR) {
            stream_err = ESP_FAIL;
            stop_reason = METRONOME_STOP_AUDIO_ERROR;
            break;
        }
        chunk_done += w;
        stream_pos += w;
        atomic_fetch_add_explicit(&s_stream_postlead_written, (unsigned int)w,
                                  memory_order_relaxed);
        stall = (w == 0u) ? (stall + 1u) : 0u;
        if (stall > BEEP_STREAM_STALL_LIMIT) {
            stream_err = ESP_ERR_TIMEOUT;
            stop_reason = METRONOME_STOP_AUDIO_ERROR;
            break;
        }
    }

finish:
    if (opened && s_spk_mux != NULL &&
        xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (s_spk_owner == BEEP_SPK_OWNER_STREAM) {
            // 由流任务自己 close（当前不在 write 内），立即截断 PA 与 DMA 余音，不做长拖尾。
            (void)esp_codec_dev_close(s_spk_handle);
            s_spk_owner = BEEP_SPK_OWNER_NONE;
        }
        if (stream_err != ESP_OK) {
            s_spk_play_errors++;
        }
        xSemaphoreGive(s_spk_mux);
    }
    if (s_stream_cbs.on_closed != NULL) {
        s_stream_cbs.on_closed(session_id, opened, stop_reason, stream_err, s_stream_cbs.ctx);
    }
    stream_dec_active();
    ESP_LOGI(TAG, "stream session end sid=%u opened=%d reason=%d err=%d",
             (unsigned)session_id, (int)opened, stop_reason, (int)stream_err);
}

static void beep_stream_task_main(void *arg)
{
    (void)arg;
    beep_stream_job_t job;
    for (;;) {
        if (xQueueReceive(s_stream_q, &job, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        int r = 0;
        if (stream_ticket_stopped(job.ticket, &r)) {
            // 开前即被取消：不开扬声器、不碰 I2C，直接清理计数并回调（服务层按正常取消处理）。
            if (s_stream_cbs.on_closed != NULL) {
                s_stream_cbs.on_closed(job.session_id, false,
                                       r != 0 ? r : METRONOME_STOP_USER, ESP_OK,
                                       s_stream_cbs.ctx);
            }
            stream_dec_active();
            continue;
        }
        run_stream_session(&job);
    }
}

esp_err_t beep_play_stream_init(const beep_play_stream_cbs_t *cbs)
{
    if (cbs == NULL || cbs->fill == NULL || cbs->on_closed == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_stream_task_handle != NULL) {
        return ESP_OK;
    }
    s_stream_cbs = *cbs;
    s_stream_q = xQueueCreate(BEEP_STREAM_Q_LEN, sizeof(beep_stream_job_t));
    s_stream_idle_sem = xSemaphoreCreateBinary();
    if (s_stream_q == NULL || s_stream_idle_sem == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(beep_stream_task_main, "metronome", BEEP_STREAM_TASK_STACK, NULL,
                    BEEP_STREAM_TASK_PRIO, &s_stream_task_handle) != pdPASS) {
        s_stream_task_handle = NULL;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "metronome pcm stream task up (prio=%u chunk=%u samples)",
             (unsigned)BEEP_STREAM_TASK_PRIO, (unsigned)BEEP_STREAM_CHUNK_SAMPLES);
    return ESP_OK;
}

esp_err_t beep_play_stream_start(int vol_pct, uint32_t session_id)
{
    if (s_stream_task_handle == NULL || s_stream_q == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    beep_stream_job_t job = {
        .session_id = session_id,
        .vol_pct = vol_pct,
    };
    portENTER_CRITICAL(&s_stream_ctl_lock);
    s_ticket_next++;
    if (s_ticket_next == 0u) {
        s_ticket_next = 1u;
    }
    job.ticket = s_ticket_next;
    s_active_cnt++; // 先占位再入队（失败回滚），保证出队任务永远看不到负计数
    portEXIT_CRITICAL(&s_stream_ctl_lock);

    if (xQueueSend(s_stream_q, &job, 0) != pdTRUE) {
        stream_dec_active();
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

void beep_play_stream_request_stop(int stop_reason)
{
    portENTER_CRITICAL(&s_stream_ctl_lock);
    s_stop_watermark = s_ticket_next;
    s_stop_reason = stop_reason != 0 ? stop_reason : METRONOME_STOP_USER;
    portEXIT_CRITICAL(&s_stream_ctl_lock);
}

esp_err_t beep_play_stream_stop_sync(int stop_reason, uint32_t timeout_ms)
{
    beep_play_stream_request_stop(stop_reason);
    const esp_err_t ret = stream_wait_idle_ms(timeout_ms);
    if (ret == ESP_OK) {
        return ESP_OK;
    }
    // 超时兜底：在 s_spk_mux 内（不与任何写并发）强制关闭仍归流会话所有的扬声器。
    if (s_spk_mux != NULL && xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_spk_owner == BEEP_SPK_OWNER_STREAM) {
            (void)esp_codec_dev_close(s_spk_handle);
            s_spk_owner = BEEP_SPK_OWNER_NONE;
        }
        xSemaphoreGive(s_spk_mux);
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t beep_play_stream_set_vol_pct(int vol_pct)
{
    if (vol_pct < 0) vol_pct = 0;
    if (vol_pct > 100) vol_pct = 100;
    if (s_spk_mux == NULL || stream_active_count() == 0u) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    if (s_spk_owner != BEEP_SPK_OWNER_STREAM || s_spk_handle == NULL) {
        xSemaphoreGive(s_spk_mux);
        return ESP_ERR_INVALID_STATE;
    }
    const int ret = esp_codec_dev_set_out_vol(s_spk_handle, vol_pct);
    xSemaphoreGive(s_spk_mux);
    return ret == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

bool beep_play_stream_is_busy(void)
{
    return stream_active_count() > 0u;
}

uint32_t beep_play_stream_get_active_count(void)
{
    return stream_active_count();
}

uint32_t beep_play_stream_get_samples_written(void)
{
    return (uint32_t)atomic_load_explicit(&s_stream_postlead_written, memory_order_relaxed);
}

uint32_t beep_play_stream_stack_hwm_bytes(void)
{
    if (s_stream_task_handle == NULL) {
        return 0;
    }
    return (uint32_t)uxTaskGetStackHighWaterMark(s_stream_task_handle) *
           (uint32_t)sizeof(StackType_t);
}
#endif
