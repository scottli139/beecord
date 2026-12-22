// PR0 音频句柄生命周期宿主故障注入测试：直接编译真实 buzz_audio.c / beep_play.c / beep.c。
// mock 的 esp_codec_dev_open 模拟上游真实行为——部分失败时 input_opened/output_opened 已被置 true
// 且底层 enable 已执行但未回滚，验证 buzz_audio/beep_play 的失败 close 回滚与限次重试确实清掉脏状态。
#include "test.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "buzz_audio.h"
#include "board.h"
#include "esp_heap_caps.h"
#include "beep_play.h"

uint32_t test_rtos_sem_take_count(void);
uint32_t test_rtos_sem_give_count(void);
uint32_t test_rtos_delay_count(void);

static int s_fake_mic_obj;
static int s_fake_spk_obj;

static int s_mic_opened;
static int s_mic_enabled;
static int s_spk_opened;
static int s_spk_enabled;
static int s_spk_pa;

static int s_mic_board_create;
static int s_spk_board_create;
static int s_mic_create_fail_left;
static int s_spk_create_fail_left;
static int s_mic_open_fail_left;
static int s_spk_open_fail_left;
static int s_mic_gain_fail_left;
static int s_spk_vol_fail_left;
static int s_mic_esp_open_calls;
static int s_mic_esp_close_calls;
static int s_spk_esp_open_calls;
static int s_spk_esp_close_calls;
static int s_esp_delete_calls;
static int s_mic_codec_disable_events;
static int s_spk_codec_disable_events;
static float s_mic_hw_gain;
static int s_spk_last_vol;

static int s_spk_write_calls;
static int s_spk_write_fail_at;
static size_t s_spk_total_samples;
static size_t s_spk_zero_samples;
static long s_spk_first_nonzero_idx;
static uint32_t s_heap_caps_malloc_calls;
static int s_tx_enabled_sim = 1; // 模拟 BSP 开机即开 TX、set_fs/播音会重开 TX 的硬件状态
static int s_quiesce_calls_sim;
static int64_t s_fake_now_us;

esp_err_t board_audio_quiesce_idle_tx(void)
{
    s_quiesce_calls_sim++;
    s_tx_enabled_sim = 0;
    return ESP_OK;
}

int64_t esp_timer_get_time(void)
{
    return s_fake_now_us;
}

static void mock_reset_fails(void)
{
    s_mic_create_fail_left = 0;
    s_spk_create_fail_left = 0;
    s_mic_open_fail_left = 0;
    s_spk_open_fail_left = 0;
    s_mic_gain_fail_left = 0;
    s_spk_vol_fail_left = 0;
    s_spk_write_fail_at = 0;
}

esp_codec_dev_handle_t board_audio_codec_microphone_init(void)
{
    s_mic_board_create++;
    if (s_mic_create_fail_left > 0) {
        s_mic_create_fail_left--;
        return NULL;
    }
    return &s_fake_mic_obj;
}

esp_codec_dev_handle_t board_audio_codec_speaker_init(void)
{
    s_spk_board_create++;
    if (s_spk_create_fail_left > 0) {
        s_spk_create_fail_left--;
        return NULL;
    }
    return &s_fake_spk_obj;
}

int esp_codec_dev_open(esp_codec_dev_handle_t handle, esp_codec_dev_sample_info_t *fs)
{
    if (handle == &s_fake_mic_obj) {
        s_mic_esp_open_calls++;
        s_fake_now_us += 110000; // 模拟 ES7210 open 序列耗时 110ms
        CHECK(fs != NULL && fs->sample_rate == 16000 && fs->channel == 2 &&
              fs->bits_per_sample == 16);
        if (s_mic_open_fail_left > 0) {
            s_mic_open_fail_left--;
            // 模拟上游部分失败：input_opened 与底层 enable 已置位但不回滚
            s_mic_opened = 1;
            s_mic_enabled = 1;
            return ESP_CODEC_DEV_WRITE_FAIL;
        }
        s_mic_opened = 1;
        s_mic_enabled = 1;
        s_tx_enabled_sim = 1; // mic set_fs 会顺带把 TX 重新 enable
        return ESP_CODEC_DEV_OK;
    }
    if (handle == &s_fake_spk_obj) {
        s_spk_esp_open_calls++;
        CHECK(fs != NULL && fs->sample_rate == 16000 && fs->channel == 1 &&
              fs->bits_per_sample == 16);
        if (s_spk_open_fail_left > 0) {
            s_spk_open_fail_left--;
            s_spk_opened = 1;
            s_spk_enabled = 1;
            s_spk_pa = 1;
            return ESP_CODEC_DEV_DRV_ERR;
        }
        s_spk_opened = 1;
        s_spk_enabled = 1;
        s_spk_pa = 1;
        s_tx_enabled_sim = 1; // speaker open 也会 enable TX
        return ESP_CODEC_DEV_OK;
    }
    return ESP_CODEC_DEV_DRV_ERR;
}

int esp_codec_dev_close(esp_codec_dev_handle_t handle)
{
    if (handle == &s_fake_mic_obj) {
        s_mic_esp_close_calls++;
        if (s_mic_opened) {
            s_mic_codec_disable_events++;
        }
        s_mic_opened = 0;
        s_mic_enabled = 0;
        return ESP_CODEC_DEV_OK;
    }
    if (handle == &s_fake_spk_obj) {
        s_spk_esp_close_calls++;
        if (s_spk_opened) {
            s_spk_codec_disable_events++;
        }
        s_spk_opened = 0;
        s_spk_enabled = 0;
        s_spk_pa = 0;
        return ESP_CODEC_DEV_OK;
    }
    return ESP_CODEC_DEV_DRV_ERR;
}

int esp_codec_dev_set_in_gain(esp_codec_dev_handle_t codec, float db_value)
{
    CHECK(codec == &s_fake_mic_obj);
    if (s_mic_gain_fail_left > 0) {
        s_mic_gain_fail_left--;
        return -9;
    }
    s_mic_hw_gain = db_value;
    s_fake_now_us += 3000; // 模拟设增益耗时 3ms
    return ESP_CODEC_DEV_OK;
}

int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t codec, int volume)
{
    CHECK(codec == &s_fake_spk_obj);
    if (s_spk_vol_fail_left > 0) {
        s_spk_vol_fail_left--;
        return -8;
    }
    s_spk_last_vol = volume;
    return ESP_CODEC_DEV_OK;
}

int esp_codec_dev_write(esp_codec_dev_handle_t codec, void *data, int len)
{
    CHECK(codec == &s_fake_spk_obj);
    s_spk_write_calls++;
    if (s_spk_write_fail_at == s_spk_write_calls) {
        return -7;
    }
    if (!s_spk_opened || data == NULL || len <= 0 || (len % 2) != 0) {
        return -6;
    }
    const int16_t *pcm = (const int16_t *)data;
    const size_t n = (size_t)(len / 2);
    s_spk_total_samples += n;
    for (size_t i = 0; i < n; i++) {
        if (pcm[i] == 0) {
            s_spk_zero_samples++;
        } else if (s_spk_first_nonzero_idx < 0) {
            s_spk_first_nonzero_idx = (long)(s_spk_total_samples - n + i);
        }
    }
    return ESP_CODEC_DEV_OK;
}

void esp_codec_dev_delete(esp_codec_dev_handle_t codec)
{
    (void)codec;
    s_esp_delete_calls++;
}

void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    s_heap_caps_malloc_calls++;
    return malloc(size);
}

static void test_mic_create_retry_and_singleton_init(void)
{
    esp_codec_dev_handle_t h = NULL;
    CHECK_EQ_INT(buzz_audio_set_in_gain(27.0f), ESP_ERR_INVALID_STATE);

    s_mic_create_fail_left = 3;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_FAIL);
    CHECK(h == NULL);
    CHECK_EQ_INT(s_mic_board_create, 3);
    CHECK_EQ_INT(s_mic_esp_open_calls, 0);
    buzz_audio_diag_t md;
    buzz_audio_get_diag(&md);
    CHECK(!md.hw_open);
    CHECK_EQ_INT(md.create_calls, 3);
    CHECK_EQ_INT(md.create_failures, 3);

    // 第 4、5 次创建仍失败，第 6 次成功：限次重试不跨 open 无限累积，下一次调用可重新恢复
    s_mic_create_fail_left = 2;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    CHECK(h == &s_fake_mic_obj);
    CHECK_EQ_INT(s_mic_board_create, 6);
    buzz_audio_get_diag(&md);
    CHECK(md.hw_open);
    CHECK(md.gain_db > 32.9f && md.gain_db < 33.1f);
    CHECK(s_mic_hw_gain > 32.9f && s_mic_hw_gain < 33.1f);
    CHECK(s_mic_opened && s_mic_enabled);
}

static void test_mic_idempotent_open_and_gain_memory(void)
{
    esp_codec_dev_handle_t h = NULL;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_diag_t before, after;
    buzz_audio_get_diag(&before);
    for (int i = 0; i < 5; i++) {
        esp_codec_dev_handle_t hi = NULL;
        CHECK_EQ_INT(buzz_audio_open_mic(&hi), ESP_OK);
        CHECK(hi == h);
    }
    buzz_audio_get_diag(&after);
    CHECK_EQ_INT(after.open_calls, before.open_calls);
    CHECK_EQ_INT(after.create_calls, before.create_calls);

    CHECK_EQ_INT(buzz_audio_set_in_gain(-0.5f), ESP_ERR_INVALID_ARG);
    CHECK_EQ_INT(buzz_audio_set_in_gain(38.0f), ESP_ERR_INVALID_ARG);
    CHECK_EQ_INT(buzz_audio_set_in_gain(27.0f), ESP_OK);
    buzz_audio_get_diag(&after);
    CHECK(after.gain_db > 26.9f && after.gain_db < 27.1f);
    CHECK(s_mic_hw_gain > 26.9f && s_mic_hw_gain < 27.1f);

    CHECK_EQ_INT(buzz_audio_close_mic(NULL), ESP_ERR_INVALID_ARG);
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    buzz_audio_get_diag(&after);
    CHECK(!after.hw_open);
    CHECK(!s_mic_opened && !s_mic_enabled);

    esp_codec_dev_handle_t h2 = NULL;
    CHECK_EQ_INT(buzz_audio_open_mic(&h2), ESP_OK);
    CHECK(h2 == h);
    buzz_audio_get_diag(&after);
    CHECK_EQ_INT(after.create_calls, before.create_calls); // 从未重建实例
    CHECK(s_mic_hw_gain > 26.9f && s_mic_hw_gain < 27.1f);  // 重开恢复 27dB 而非默认 33dB

    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    CHECK_EQ_INT(buzz_audio_set_in_gain(30.0f), ESP_OK); // close 期间更新记忆值
    CHECK_EQ_INT(buzz_audio_open_mic(&h2), ESP_OK);
    CHECK(s_mic_hw_gain > 29.9f && s_mic_hw_gain < 30.1f);
    CHECK_EQ_INT(buzz_audio_set_in_gain(27.0f), ESP_OK);
}

static void test_mic_open_partial_failure_rollback_and_retry(void)
{
    esp_codec_dev_handle_t h = NULL;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    buzz_audio_diag_t before, after;
    buzz_audio_get_diag(&before);

    s_mic_open_fail_left = 2; // 前 2 次部分失败留下 input_opened=1，第 3 次成功
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_get_diag(&after);
    CHECK_EQ_INT(after.open_calls - before.open_calls, 3);
    CHECK_EQ_INT(after.close_calls - before.close_calls, 2); // 两次失败回滚 close
    CHECK_EQ_INT(after.open_failures - before.open_failures, 2);
    CHECK(after.hw_open && s_mic_opened && s_mic_enabled);
    CHECK(s_mic_hw_gain > 26.9f && s_mic_hw_gain < 27.1f);

    // 持续失败：严格只做 3 次尝试，不留半开状态，下一次外部调用仍可恢复
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    buzz_audio_get_diag(&before);
    const uint32_t delay_before = test_rtos_delay_count();
    s_mic_open_fail_left = 10;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_FAIL);
    buzz_audio_get_diag(&after);
    CHECK_EQ_INT(after.open_calls - before.open_calls, 3);
    CHECK_EQ_INT(after.close_calls - before.close_calls, 3); // 3 次失败各回滚一次 close
    CHECK_EQ_INT(test_rtos_delay_count() - delay_before, 2);
    CHECK(!after.hw_open && !s_mic_opened && !s_mic_enabled);
    s_mic_open_fail_left = 0;

    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    CHECK(h == &s_fake_mic_obj);

    // set_in_gain 失败同样触发 close 回滚后重试
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    buzz_audio_get_diag(&before);
    s_mic_gain_fail_left = 1;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_get_diag(&after);
    CHECK_EQ_INT(after.open_calls - before.open_calls, 2);
    CHECK_EQ_INT(after.close_calls - before.close_calls, 1); // 1 次增益失败回滚 close
    CHECK(after.hw_open && s_mic_hw_gain > 26.9f && s_mic_hw_gain < 27.1f);

    // 兼容旧 deinit 入口：只关闭会话不 delete 常驻实例
    CHECK_EQ_INT(buzz_audio_deinit_mic(h), ESP_OK);
    CHECK_EQ_INT(s_esp_delete_calls, 0);
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
}

static void test_spk_singleton_and_pcm_envelope(void)
{
    beep_set_enabled(true);
    const int mic_esp_open_before = s_mic_esp_open_calls;
    const int spk_create_before = s_spk_board_create;
    CHECK(spk_create_before == 0);

    // 30 次混合提示音：只创建一次扬声器句柄，从不 delete；结束后 PA 与 output_opened 均关闭
    for (int i = 0; i < 30; i++) {
        beep_play_diag_t sd;
        if (i % 3 == 0) {
            CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_OK);
            CHECK(s_spk_last_vol == 60);
        } else if (i % 3 == 1) {
            CHECK_EQ_INT(beep_play(BEEP_EVT_ERROR), ESP_OK);
        } else {
            CHECK_EQ_INT(beep_play_tone(1200, 80, 55), ESP_OK);
            CHECK(s_spk_last_vol == 55);
        }
        beep_play_get_diag(&sd);
        CHECK_EQ_INT(sd.create_calls, 1);
        CHECK(sd.cached);
        CHECK_EQ_INT(sd.players_active, 0);
        CHECK(!beep_is_busy());
        CHECK(!s_spk_opened && !s_spk_enabled && !s_spk_pa);
    }
    CHECK_EQ_INT(s_spk_board_create, 1);
    CHECK_EQ_INT(s_esp_delete_calls, 0);
    // 扬声器 open/close 全程不影响麦克风句柄开启状态
    buzz_audio_diag_t md;
    buzz_audio_get_diag(&md);
    CHECK(md.hw_open);
    CHECK_EQ_INT(s_mic_esp_open_calls, mic_esp_open_before);
    CHECK(s_mic_opened);

    // 单音字节结构：前导 100ms 静音 + 80ms 正弦 + 250ms 收尾静音（共 6880 样本）
    s_spk_total_samples = 0;
    s_spk_zero_samples = 0;
    s_spk_first_nonzero_idx = -1;
    CHECK_EQ_INT(beep_play_tone(1000, 80, 50), ESP_OK);
    const size_t lead_n = 1600, tone_n = 1280, tail_n = 4000;
    CHECK_EQ_INT(s_spk_total_samples, lead_n + tone_n + tail_n);
    CHECK(s_spk_zero_samples >= lead_n + tail_n);
    CHECK(s_spk_first_nonzero_idx >= (long)lead_n);
    CHECK(s_spk_last_vol == 50);

    // 双音事件间隔 60ms 静音同样按原序列写出
    s_spk_total_samples = 0;
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_STOP), ESP_OK);
    uint8_t tc = 0;
    const beep_tone_t *tones = beep_get_sequence(BEEP_EVT_REC_STOP, &tc);
    CHECK_EQ_INT(tc, 2);
    const size_t exp_samples = lead_n + tail_n +
        (size_t)(tones[0].dur_ms + tones[1].dur_ms + BEEP_GAP_MS) * 16u;
    CHECK_EQ_INT(s_spk_total_samples, exp_samples);
}

static void test_spk_failure_cleanup_and_busy_clear(void)
{
    beep_play_diag_t before, after;
    beep_play_get_diag(&before);

    s_spk_open_fail_left = 2;
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_OK);
    beep_play_get_diag(&after);
    CHECK_EQ_INT(after.open_calls - before.open_calls, 3);
    CHECK_EQ_INT(after.open_failures - before.open_failures, 2);
    CHECK(!s_spk_opened && !s_spk_pa && !beep_is_busy());
    CHECK_EQ_INT(s_spk_board_create, 1); // 重试复用同一扬声器实例

    s_spk_open_fail_left = 10;
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_FAIL);
    beep_play_get_diag(&after);
    CHECK_EQ_INT(after.open_failures - before.open_failures, 5);
    CHECK(!s_spk_opened && !s_spk_enabled && !s_spk_pa);
    CHECK(!beep_is_busy());
    s_spk_open_fail_left = 0;

    // open 后写失败也必须 close 并归还 busy 计数与互斥锁
    s_spk_write_calls = 0;
    s_spk_write_fail_at = 1; // 前导静音写失败
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_FAIL);
    CHECK(!s_spk_opened && !s_spk_pa && !beep_is_busy());

    s_spk_write_calls = 0;
    s_spk_write_fail_at = 2; // 正音写失败
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_FAIL);
    CHECK(!s_spk_opened && !s_spk_pa && !beep_is_busy());
    mock_reset_fails();

    // set_out_vol 失败也回滚 close 并重试成功
    beep_play_get_diag(&before);
    s_spk_vol_fail_left = 1;
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_OK);
    beep_play_get_diag(&after);
    CHECK_EQ_INT(after.open_failures - before.open_failures, 1);
    CHECK(!s_spk_opened && !s_spk_pa && !beep_is_busy());

    // 非法事件与静音开关路径不占用扬声器、不留 busy
    CHECK_EQ_INT(beep_play((beep_event_t)999), ESP_ERR_INVALID_ARG);
    CHECK(!beep_is_busy());
    beep_set_enabled(false);
    const int spk_open_before = s_spk_esp_open_calls;
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_OK);
    CHECK_EQ_INT(beep_play_tone(1000, 80, 60), ESP_OK);
    CHECK_EQ_INT(s_spk_esp_open_calls, spk_open_before);
    CHECK(!beep_is_busy());
    beep_set_enabled(true);
    CHECK(s_heap_caps_malloc_calls == 1); // PCM 缓冲也只分配一次
}

static void test_mic_hold_policy_sync_and_fuse_counters(void)
{
    esp_codec_dev_handle_t h = NULL;
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_diag_t d;
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.hold_cnt, 0);

    // 允许空闲关麦且无占用：关闭并标记 wasIdleClosed，同时调用 TX 静默关闭残留 TX 通道释放 PM 锁
    CHECK(s_tx_enabled_sim == 1);
    const uint32_t qz0 = d.idle_tx_quiesce_ok;
    CHECK(buzz_audio_policy_mic_sync(true, false));
    buzz_audio_get_diag(&d);
    CHECK(!d.hw_open && d.was_idle_closed);
    CHECK_EQ_INT(d.idle_close_errs, 0);
    CHECK(s_tx_enabled_sim == 0); // TX 已被空闲静默关闭
    CHECK_EQ_INT(d.idle_tx_quiesce_ok, qz0 + 1u);

    // 麦已空闲关闭时播提示音会重新使能 TX；随后 policy_mic_sync(true, ...) 幂等自清理 TX（返回 false 因为麦本就关着，但 TX 被重新静默）
    CHECK_EQ_INT(beep_play(BEEP_EVT_REC_START), ESP_OK);
    CHECK(s_tx_enabled_sim == 1);
    CHECK(!buzz_audio_policy_mic_sync(true, false));
    CHECK(s_tx_enabled_sim == 0);

    // 起录 acquire：同步重开麦、清 wasIdleClosed、计 hold 与 idleReopen，保持记忆增益并重新使能 TX
    CHECK_EQ_INT(buzz_audio_mic_acquire_for_start(), ESP_OK);
    buzz_audio_get_diag(&d);
    CHECK(d.hw_open && !d.was_idle_closed);
    CHECK(s_tx_enabled_sim == 1); // 重开麦重新使能 TX
    CHECK_EQ_INT(d.hold_cnt, 1);
    CHECK(s_mic_hw_gain > 26.9f && s_mic_hw_gain < 27.1f);

    // hold 期间 policy_mic_sync(true, ...) 绝不关麦
    CHECK(!buzz_audio_policy_mic_sync(true, false));
    CHECK_EQ_INT(buzz_audio_mic_acquire_for_start(), ESP_OK);
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.hold_cnt, 2);
    CHECK(!buzz_audio_policy_mic_sync(true, false));
    buzz_audio_get_diag(&d);
    CHECK(d.hw_open);
    CHECK_EQ_INT(d.hold_cnt, 2);

    // release 配对递减且下限保护不为负
    buzz_audio_mic_release_after_start();
    buzz_audio_mic_release_after_start();
    buzz_audio_mic_release_after_start();
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.hold_cnt, 0);

    // 再关麦：allow=false 且 reopen=false（切档冷却/熄屏占用窗口）保持关闭不重开；reopen=true（亮屏/mode 0）恢复打开
    CHECK(buzz_audio_policy_mic_sync(true, false));
    buzz_audio_get_diag(&d);
    CHECK(!d.hw_open && d.was_idle_closed);
    CHECK(!buzz_audio_policy_mic_sync(false, false));
    buzz_audio_get_diag(&d);
    CHECK(!d.hw_open && d.was_idle_closed);
    CHECK(buzz_audio_policy_mic_sync(false, true));
    buzz_audio_get_diag(&d);
    CHECK(d.hw_open && !d.was_idle_closed);
    // 已开且非 idle-closed 时 allow=false 不重复 open
    const uint32_t open_calls_before = d.open_calls;
    CHECK(!buzz_audio_policy_mic_sync(false, true));
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.open_calls, open_calls_before);

    // acquire 开麦彻底失败：自动回滚本次 hold（hold_cnt 不泄漏）
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    buzz_audio_get_diag(&d);
    const uint32_t round_fails0 = d.open_round_fails_total;
    s_mic_open_fail_left = 10;
    CHECK_EQ_INT(buzz_audio_mic_acquire_for_start(), ESP_FAIL);
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.hold_cnt, 0);
    CHECK(!d.hw_open && !s_mic_opened && !s_mic_enabled);
    CHECK_EQ_INT(d.open_round_fails_total, round_fails0 + 1u);
    CHECK_EQ_INT(d.consec_round_fails, 1u);
    s_mic_open_fail_left = 0;
    CHECK_EQ_INT(buzz_audio_mic_acquire_for_start(), ESP_OK);
    buzz_audio_mic_release_after_start();
    buzz_audio_get_diag(&d);
    CHECK(d.hw_open && d.consec_round_fails == 0u);

    // 连续 3 轮（每轮内部 3 次尝试，中间无成功开麦）彻底失败 → consec_round_fails 依次 1/2/3，hold 始终回滚为 0
    for (int round = 1; round <= 3; round++) {
        CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
        s_mic_open_fail_left = 10;
        CHECK_EQ_INT(buzz_audio_mic_acquire_for_start(), ESP_FAIL);
        s_mic_open_fail_left = 0;
        buzz_audio_get_diag(&d);
        CHECK_EQ_INT(d.consec_round_fails, (uint8_t)round);
        CHECK_EQ_INT(d.hold_cnt, 0);
    }
    // allow=false 不会自动打开“非策略关闭”的失败态麦
    CHECK(!buzz_audio_policy_mic_sync(false, true));
    buzz_audio_clear_mic_consec_fails();
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.consec_round_fails, 0u);
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_get_diag(&d);
    CHECK(d.hw_open && d.consec_round_fails == 0u && d.hold_cnt == 0);

    // 实际硬件 open 耗时统计：模拟 110ms open + 3ms set_in_gain → 精确 113ms；幂等命中已开时不更新该值
    CHECK_EQ_INT(buzz_audio_close_mic(h), ESP_OK);
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK);
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.last_open_hw_ms, 113u);
    CHECK(d.max_open_hw_ms >= 113u);
    CHECK_EQ_INT(buzz_audio_open_mic(&h), ESP_OK); // 已开幂等直接返回
    buzz_audio_get_diag(&d);
    CHECK_EQ_INT(d.last_open_hw_ms, 113u);
}

static void test_mutex_take_give_balanced(void)
{
    CHECK_EQ_INT(test_rtos_sem_take_count(), test_rtos_sem_give_count());
}

int main(void)
{
    RUN_TEST(test_mic_create_retry_and_singleton_init);
    RUN_TEST(test_mic_idempotent_open_and_gain_memory);
    RUN_TEST(test_mic_open_partial_failure_rollback_and_retry);
    RUN_TEST(test_spk_singleton_and_pcm_envelope);
    RUN_TEST(test_spk_failure_cleanup_and_busy_clear);
    RUN_TEST(test_mic_hold_policy_sync_and_fuse_counters);
    RUN_TEST(test_mutex_take_give_balanced);
    return test_report();
}
