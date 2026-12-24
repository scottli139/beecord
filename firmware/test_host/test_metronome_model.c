// 节拍器纯模型、刻度映射、PCM 音色与样本游标音序器宿主单测。
#include <math.h>
#include <string.h>

#include "../main/metronome/metronome_model.h"
#include "../main/metronome/metronome_seq.h"
#include "test.h"

static bool nearly(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

static void test_defaults_and_bpm(void)
{
    metronome_model_t m;
    metronome_model_init(&m);
    CHECK_EQ_INT(m.bpm, 120);
    CHECK_EQ_INT(m.beats_per_bar, 4);
    CHECK_EQ_INT(m.accent_first, 1);
    CHECK_EQ_INT(m.vol, METRONOME_VOL_MID);
    CHECK_EQ_INT(m.state, METRONOME_STATE_STOPPED);

    CHECK(metronome_model_set_bpm(&m, 137));
    CHECK_EQ_INT(m.bpm, 137);
    CHECK(!metronome_model_set_bpm(&m, 137));
    CHECK(metronome_model_adjust_bpm(&m, -10));
    CHECK_EQ_INT(m.bpm, 127);
    (void)metronome_model_adjust_bpm(&m, -500);
    CHECK_EQ_INT(m.bpm, METRONOME_BPM_MIN);
    CHECK_EQ_INT(metronome_model_clamp_bpm(0), 40);
    CHECK_EQ_INT(metronome_model_clamp_bpm(999), 208);
    (void)metronome_model_adjust_bpm(&m, 1000);
    CHECK_EQ_INT(m.bpm, METRONOME_BPM_MAX);

    metronome_model_init(&m);
    for (uint8_t i = 0; i < 3; i++) metronome_model_cycle_vol(&m);
    CHECK_EQ_INT(m.vol, METRONOME_VOL_MID);
    metronome_model_cycle_vol(&m);
    CHECK_EQ_INT(m.vol, METRONOME_VOL_HIGH);
    metronome_model_cycle_vol(&m);
    CHECK_EQ_INT(m.vol, METRONOME_VOL_LOW);
    CHECK_EQ_INT(metronome_model_vol_to_codec_vol(0), 35);
    CHECK_EQ_INT(metronome_model_vol_to_codec_vol(1), 60);
    CHECK_EQ_INT(metronome_model_vol_to_codec_vol(2), 85);
    CHECK(strcmp(metronome_model_vol_label(0), "低") == 0);
    CHECK(strcmp(metronome_model_vol_label(1), "中") == 0);
    CHECK(strcmp(metronome_model_vol_label(2), "高") == 0);
}

static void test_meter_buttons_and_states(void)
{
    metronome_model_t m;
    metronome_model_init(&m);

    CHECK(metronome_model_set_meter_button(&m, 6));
    CHECK_EQ_INT(m.beats_per_bar, 6);
    CHECK_EQ_INT(m.accent_first, 1);
    // 无铃只关铃、保留拍数
    CHECK(metronome_model_set_meter_button(&m, 0));
    CHECK_EQ_INT(m.beats_per_bar, 6);
    CHECK_EQ_INT(m.accent_first, 0);
    // 无铃下点 2 拍恢复铃并改拍数
    CHECK(metronome_model_set_meter_button(&m, 2));
    CHECK_EQ_INT(m.beats_per_bar, 2);
    CHECK_EQ_INT(m.accent_first, 1);
    CHECK(!metronome_model_set_meter_button(&m, 5));
    CHECK(!metronome_model_set_meter(&m, 5, true));
    CHECK_EQ_INT(m.beats_per_bar, 2);

    // 录音阻断：不改变参数、不进入 RUNNING
    CHECK_EQ_INT(metronome_model_start(&m, true), METRONOME_START_BLOCKED_REC);
    CHECK_EQ_INT(m.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(metronome_model_start(&m, false), METRONOME_START_OK);
    CHECK_EQ_INT(m.state, METRONOME_STATE_RUNNING);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_NONE);
    CHECK_EQ_INT(m.audio_error, 0);

    // 幂等停止：首个非录音原因保留，录音打断可覆盖普通提示音抢占
    metronome_model_stop(&m, METRONOME_STOP_BEEP_PREEMPT);
    CHECK_EQ_INT(m.state, METRONOME_STATE_STOPPED);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_BEEP_PREEMPT);
    metronome_model_stop(&m, METRONOME_STOP_USER);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_BEEP_PREEMPT);
    metronome_model_stop(&m, METRONOME_STOP_RECORDING);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_RECORDING);

    // 用药提醒先响铃抢占（BEEP_PREEMPT）后浮层可见可升级为 MED_REMINDER，再被其他原因不覆盖
    CHECK_EQ_INT(metronome_model_start(&m, false), METRONOME_START_OK);
    metronome_model_stop(&m, METRONOME_STOP_BEEP_PREEMPT);
    metronome_model_stop(&m, METRONOME_STOP_MED_REMINDER);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_MED_REMINDER);
    metronome_model_stop(&m, METRONOME_STOP_OVERLAY);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_MED_REMINDER);
    metronome_model_stop(&m, METRONOME_STOP_RECORDING);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_RECORDING);

    // 音频失败与重试
    metronome_model_stop(&m, METRONOME_STOP_AUDIO_ERROR);
    CHECK_EQ_INT(m.audio_error, 1);
    CHECK_EQ_INT(metronome_model_start(&m, false), METRONOME_START_OK);
    CHECK_EQ_INT(m.audio_error, 0);
    CHECK_EQ_INT(m.state, METRONOME_STATE_RUNNING);
    metronome_model_stop(&m, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_SCREEN_OFF);

    // 已停止时熄屏原因覆盖规则：覆盖 NONE/USER，不覆盖录音/提示音抢占等更高优先原因
    CHECK_EQ_INT(METRONOME_START_BLOCKED_SCREEN, 3);
    m.state = METRONOME_STATE_STOPPED;
    m.stop_reason = METRONOME_STOP_USER;
    metronome_model_stop(&m, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_SCREEN_OFF);
    m.stop_reason = METRONOME_STOP_NONE;
    metronome_model_stop(&m, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_SCREEN_OFF);
    m.stop_reason = METRONOME_STOP_RECORDING;
    metronome_model_stop(&m, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_RECORDING);
    m.stop_reason = METRONOME_STOP_BEEP_PREEMPT;
    metronome_model_stop(&m, METRONOME_STOP_SCREEN_OFF);
    CHECK_EQ_INT(m.stop_reason, METRONOME_STOP_BEEP_PREEMPT);
}

static void test_terms_and_scale(void)
{
    CHECK(strcmp(metronome_model_tempo_term(40), "Largo") == 0);
    CHECK(strcmp(metronome_model_tempo_term(59), "Largo") == 0);
    CHECK(strcmp(metronome_model_tempo_term(60), "Larghetto") == 0);
    CHECK(strcmp(metronome_model_tempo_term(66), "Adagio") == 0);
    CHECK(strcmp(metronome_model_tempo_term(76), "Andante") == 0);
    CHECK(strcmp(metronome_model_tempo_term(108), "Moderato") == 0);
    CHECK(strcmp(metronome_model_tempo_term(120), "Allegro") == 0);
    CHECK(strcmp(metronome_model_tempo_term(167), "Allegro") == 0);
    CHECK(strcmp(metronome_model_tempo_term(168), "Presto") == 0);
    CHECK(strcmp(metronome_model_tempo_term(208), "Presto") == 0);

    CHECK_EQ_INT(metronome_scale_bpm(0), 40);
    CHECK_EQ_INT(metronome_scale_bpm(38), 208);
    CHECK_EQ_INT(metronome_scale_bpm(99), 208);
    CHECK(nearly(metronome_scale_window_y(40), 13.0f, 0.001f));
    CHECK(nearly(metronome_scale_window_y(208), 107.0f, 0.001f));

    // 逆映射四舍五入与夹紧；39 档原刻度往返精确；单调不减
    CHECK_EQ_INT(metronome_bpm_from_window_y(0.0f), 40);
    CHECK_EQ_INT(metronome_bpm_from_window_y(200.0f), 208);
    uint16_t prev = 40;
    for (int y10 = 130; y10 <= 1070; y10++) {
        const uint16_t b = metronome_bpm_from_window_y((float)y10 / 10.0f);
        CHECK(b >= prev);
        prev = b;
    }
    for (uint32_t i = 0; i < METRONOME_SCALE_COUNT; i++) {
        const uint16_t sb = metronome_scale_bpm(i);
        CHECK_EQ_INT(metronome_bpm_from_window_y(metronome_scale_window_y(sb)), sb);
    }
    // 137 落点往返误差 ≤1 BPM
    const float wy = metronome_scale_window_y(137);
    CHECK(metronome_bpm_from_window_y(wy) >= 136 && metronome_bpm_from_window_y(wy) <= 138);

    // 摆角极位与换向：φ=0 右极 +22°，φ=0.5 中缝 0°，φ=1 左极 -22°，φ=2 右极 +22°
    CHECK(nearly(metronome_pendulum_angle_deg(0.0f), 22.0f, 0.001f));
    CHECK(nearly(metronome_pendulum_angle_deg(0.5f), 0.0f, 0.001f));
    CHECK(nearly(metronome_pendulum_angle_deg(1.0f), -22.0f, 0.001f));
    CHECK(nearly(metronome_pendulum_angle_deg(2.0f), 22.0f, 0.001f));

    // bar_beat_offset 使下一整数边界恰好落在新小节第 0 拍
    const uint8_t bars[4] = { 2, 3, 4, 6 };
    for (uint32_t bi = 0; bi < 4; bi++) {
        const uint8_t bar = bars[bi];
        for (uint64_t b = 0; b < 13; b++) {
            const uint8_t off = metronome_bar_beat_offset(b, bar);
            CHECK_EQ_INT(metronome_beat_index_at_phase((float)b, off, bar), 0);
        }
    }
}

static void test_config_pack_unpack(void)
{
    metronome_model_t m, n;
    metronome_model_init(&m);
    (void)metronome_model_set_bpm(&m, 137);
    (void)metronome_model_set_meter_button(&m, 6);
    m.vol = 2;
    const uint32_t w = metronome_model_pack_config(&m);
    metronome_model_init(&n);
    CHECK(metronome_model_apply_config_u32(&n, w));
    CHECK_EQ_INT(n.bpm, 137);
    CHECK_EQ_INT(n.beats_per_bar, 6);
    CHECK_EQ_INT(n.accent_first, 1);
    CHECK_EQ_INT(n.vol, 2);

    // 无铃配置往返（拍数保留 5 非法拍数拒绝）
    CHECK(metronome_model_set_meter_button(&m, 0));
    const uint32_t w2 = metronome_model_pack_config(&m);
    CHECK(metronome_model_apply_config_u32(&n, w2));
    CHECK_EQ_INT(n.accent_first, 0);
    CHECK_EQ_INT(n.beats_per_bar, 6);

    const uint32_t bad_magic = (w & 0x00FFFFFFu) | 0x12340000u;
    const uint32_t bad_bpm = (w & ~0xFFu) | 209u;
    const uint32_t bad_bar = (w & ~(0x0Fu << 8)) | (5u << 8);
    const uint32_t bad_vol = (w & ~(3u << 13)) | (3u << 13);
    metronome_model_t keep = n;
    CHECK(!metronome_model_apply_config_u32(&n, 0));
    CHECK(!metronome_model_apply_config_u32(&n, bad_magic));
    CHECK(!metronome_model_apply_config_u32(&n, bad_bpm));
    CHECK(!metronome_model_apply_config_u32(&n, bad_bar));
    CHECK(!metronome_model_apply_config_u32(&n, bad_vol));
    CHECK(memcmp(&n, &keep, sizeof(n)) == 0);
}

static void test_pcm_timbre_envelope(void)
{
    size_t tick_len = 0, bell_len = 0;
    const int16_t *tick = metronome_pcm_tick(&tick_len);
    const int16_t *bell = metronome_pcm_bell(&bell_len);
    CHECK_EQ_INT(tick_len, METRONOME_TICK_SAMPLES);
    CHECK_EQ_INT(bell_len, METRONOME_BELL_SAMPLES);

    int32_t tick_peak = 0, bell_peak = 0;
    for (size_t i = 0; i < tick_len; i++) {
        const int32_t a = tick[i] < 0 ? -tick[i] : tick[i];
        if (a > tick_peak) tick_peak = a;
    }
    for (size_t i = 0; i < bell_len; i++) {
        const int32_t a = bell[i] < 0 ? -bell[i] : bell[i];
        if (a > bell_peak) bell_peak = a;
    }
    CHECK(tick_peak > 8000 && tick_peak <= 30000);
    CHECK(bell_peak > 8000 && bell_peak <= 30000);
    // 末端样本精确收干为 0，防爆音
    CHECK_EQ_INT(tick[tick_len - 1], 0);
    CHECK_EQ_INT(bell[bell_len - 1], 0);
    CHECK_EQ_INT(tick[0], 0);
    CHECK_EQ_INT(bell[0], 0);

    // 铛声最后 5ms 峰值低于全局峰值 -40dB（<1%）
    int32_t tail_peak = 0;
    for (size_t i = bell_len - 80; i < bell_len; i++) {
        const int32_t a = bell[i] < 0 ? -bell[i] : bell[i];
        if (a > tail_peak) tail_peak = a;
    }
    CHECK((int64_t)tail_peak * 100 < bell_peak);
}

static void test_seq_bpm_average_and_no_overlap(void)
{
    metronome_seq_t s;
    metronome_seq_init(&s, 137, 4, 1);
    static int16_t buf[1600];

    // 余数累加排拍：拉取直到排入第 100000 拍（拍号 j=100000，起始样本 S_100000）。
    // 每次 pull 后立即把新排拍位置登记到已见序号表，验证拍号严格递增且 S_100000 - S_0 与理想值差 <1 样本。
    uint64_t next_expect_no = 0;
    uint64_t first_s = 0, last_s = 0;
    bool first_seen = false;
    while (next_expect_no <= 100000u) {
        metronome_seq_pull(&s, buf, 128);
        const uint64_t placed = s.next_beat_no; // 已排拍数 = 下一拍号
        // 本批最多新排 1 拍（128 样本远小于最小拍间隔 4615），直接检查刚排的拍号。
        if (placed > next_expect_no) {
            const uint64_t j = next_expect_no; // 第 j 拍已刚排入（placed == j + 1）
            const uint32_t slot = (s.ring_head + METRONOME_SEQ_RING_CAP - 1u) %
                                  METRONOME_SEQ_RING_CAP;
            CHECK_EQ_INT(s.ring[slot].beat_no, j);
            CHECK_EQ_INT(placed, j + 1u);
            if (!first_seen) {
                first_s = s.ring[slot].start_pos;
                first_seen = true;
            }
            last_s = s.ring[slot].start_pos;
            next_expect_no++;
        }
    }
    CHECK(first_seen);
    CHECK_EQ_INT(first_s, 0);
    const double ideal = 100000.0 * ((double)METRONOME_NUM_SAMPLES / 137.0);
    const double actual = (double)(last_s - first_s);
    CHECK(fabs(actual - ideal) < 1.0);

    // 最高 208 BPM 下最小拍间隔远大于最长音色（80ms 铃 = 1280 样本），发声段永不重叠。
    const uint32_t min_period = METRONOME_NUM_SAMPLES / METRONOME_BPM_MAX;
    CHECK(min_period > METRONOME_BELL_SAMPLES);

    // 无铃纯拍：所有触发都是普通 click、无 bell
    metronome_seq_init(&s, 120, 4, 0);
    for (int k = 0; k < 300; k++) metronome_seq_pull(&s, buf, 160);
    CHECK_EQ_INT(s.clicks_total, 6); // 48000 样本 = 3s，120 BPM 下恰好 6 拍
    CHECK_EQ_INT(s.bells_total, 0);
}

static void test_seq_phase_and_meter_boundary_sync(void)
{
    metronome_seq_t s;
    metronome_seq_init(&s, 120, 4, 1); // 每拍 8000 样本
    static int16_t buf[1600];

    // 拉出前 2 拍多一点（19000 样本）
    size_t remaining = 19000;
    while (remaining > 0) {
        const size_t n = remaining > 1600 ? 1600 : remaining;
        metronome_seq_pull(&s, buf, n);
        remaining -= n;
    }
    uint8_t bidx = 0xFF;
    // q=0 → φ=0（+22°）、beat 0；q=4000 → φ=0.5、beat 0；q=8000 → φ=1.0、beat 1
    CHECK(nearly(metronome_seq_phase_at(&s, 0, &bidx), 0.0f, 1e-5f));
    CHECK_EQ_INT(bidx, 0);
    CHECK(nearly(metronome_seq_phase_at(&s, 4000, &bidx), 0.5f, 1e-4f));
    CHECK_EQ_INT(bidx, 0);
    CHECK(nearly(metronome_seq_phase_at(&s, 8000, &bidx), 1.0f, 1e-4f));
    CHECK_EQ_INT(bidx, 1);

    // 在已拉出到 cursor=19000 时改 6 拍：下一个未排拍边界生效。
    // 下一拍位置 next_beat_pos：已排 beat 0(S=0),1(8000),2(16000)（16000<19000，24000 也已排？因 19000 内会排到 S=24000 才停，
    // 实际 pull 到 cursor=19000 时只排到 S=16000，next_beat_pos=24000）。设 pending 后拉到 24000 之后验证：
    metronome_seq_set_meter(&s, 6, 1);
    remaining = 6000; // cursor 19000 -> 25000，覆盖边界 S=24000
    while (remaining > 0) {
        const size_t n = remaining > 1600 ? 1600 : remaining;
        metronome_seq_pull(&s, buf, n);
        remaining -= n;
    }
    // S=24000 对应 beat_no=3：offset = (6 - 3%6)%6 = 3 → beatIndex = (3+3)%6 = 0！
    CHECK(nearly(metronome_seq_phase_at(&s, 24000, &bidx), 3.0f, 1e-4f));
    CHECK_EQ_INT(bidx, 0);
    // 边界前 1 样本仍用旧小节参数（bar=4, offset=0）：beat_no=2 → beat_index=2
    (void)metronome_seq_phase_at(&s, 23999, &bidx);
    CHECK_EQ_INT(bidx, 2);

    // 改 BPM 在下一拍边界生效：在 S=25000 处把 BPM 设为 60（周期 16000 样本），下一边界 S=24000 已排定 L=8000 到 S=32000，
    // 若新排 interval 从 S=24000 后已部分写入，则在下一未排拍生效：检查相邻拍间隔切换后平均周期正确且相位连续无跳变。
    metronome_seq_set_bpm(&s, 60);
    float prev_phase = metronome_seq_phase_at(&s, 25000, NULL);
    float max_step = 0.0f;
    for (uint64_t q = 25001; q < 90000; q += 50) {
        const float ph = metronome_seq_phase_at(&s, q, NULL);
        const float step = ph - prev_phase;
        if (step > max_step) max_step = step;
        CHECK(step >= -1e-5f); // 相位绝不倒退
        prev_phase = ph;
        // 步进平滑（50 样本在 60 BPM 下最多推进 50/16000 ≈ 0.0031 拍，绝不突跳）
        CHECK(step < 0.02f);
    }
    CHECK(max_step > 0.0f);
}

int main(void)
{
    RUN_TEST(test_defaults_and_bpm);
    RUN_TEST(test_meter_buttons_and_states);
    RUN_TEST(test_terms_and_scale);
    RUN_TEST(test_config_pack_unpack);
    RUN_TEST(test_pcm_timbre_envelope);
    RUN_TEST(test_seq_bpm_average_and_no_overlap);
    RUN_TEST(test_seq_phase_and_meter_boundary_sync);
    return test_report();
}
