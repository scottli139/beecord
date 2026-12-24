#include "metronome_seq.h"

#include <math.h>

#define SEQ_PI 3.14159265358979323846f
#define SEQ_SR 16000.0f

static int16_t s_tick_pcm[METRONOME_TICK_SAMPLES];
static int16_t s_bell_pcm[METRONOME_BELL_SAMPLES];
static bool s_pcm_ready;

static float prng_signed(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    // 映射到约 [-1, 1)
    return ((float)(x & 0x00FFFFFFu) / 8388608.0f) - 1.0f;
}

static int16_t clamp_pcm16(float v)
{
    if (v > 30000.0f) v = 30000.0f;
    if (v < -30000.0f) v = -30000.0f;
    return (int16_t)lrintf(v);
}

void metronome_pcm_init(void)
{
    if (s_pcm_ready) {
        return;
    }
    // 普通拍“哒”：1.95kHz/3.15kHz 非谐波金属分量 + 780Hz 短木腔敲击 + 前 2ms 瞬态噪声。
    uint32_t rng = 0x9E3779B9u;
    for (uint32_t i = 0; i < METRONOME_TICK_SAMPLES; i++) {
        const float t = (float)i / SEQ_SR;
        const float noise = i < 32u ? prng_signed(&rng) * expf(-(float)i / 8.0f) * 0.55f : 0.0f;
        const float p1 = sinf(2.0f * SEQ_PI * 1950.0f * t) * expf(-t / 0.0040f) * 0.50f;
        const float p2 = sinf(2.0f * SEQ_PI * 3150.0f * t + 0.7f) * expf(-t / 0.0030f) * 0.32f;
        const float p3 = sinf(2.0f * SEQ_PI * 780.0f * t) * expf(-t / 0.0025f) * 0.25f;
        const float att = i < 12u ? (float)i / 12.0f : 1.0f;
        const float rel = i >= 288u ? (float)(METRONOME_TICK_SAMPLES - 1u - i) / 32.0f : 1.0f;
        s_tick_pcm[i] = clamp_pcm16((noise + p1 + p2 + p3) * att * rel * 24000.0f);
    }

    // 首拍黄铜铃“铛”：2450Hz / 3699Hz(1.51×) / 6443Hz(2.63×) 非整数倍泛音，高频先衰。
    // 16ms 时间常数保证 75ms 处已低于峰值 -40dB，末端 4ms 线性收干到 0。
    rng = 0x85EBCA6Bu;
    for (uint32_t i = 0; i < METRONOME_BELL_SAMPLES; i++) {
        const float t = (float)i / SEQ_SR;
        const float strike = i < 32u ? prng_signed(&rng) * expf(-t / 0.0012f) * 0.14f : 0.0f;
        const float b1 = sinf(2.0f * SEQ_PI * 2450.0f * t) * expf(-t / 0.016f) * 0.52f;
        const float b2 = sinf(2.0f * SEQ_PI * 3699.0f * t + 0.3f) * expf(-t / 0.009f) * 0.30f;
        const float b3 = sinf(2.0f * SEQ_PI * 6443.0f * t + 1.1f) * expf(-t / 0.005f) * 0.16f;
        const float att = i < 16u ? (float)i / 16.0f : 1.0f;
        const float rel = i >= 1216u
                              ? (float)(METRONOME_BELL_SAMPLES - 1u - i) / 64.0f
                              : 1.0f;
        s_bell_pcm[i] = clamp_pcm16((strike + b1 + b2 + b3) * att * rel * 22000.0f);
    }
    s_pcm_ready = true;
}

const int16_t *metronome_pcm_tick(size_t *out_len)
{
    metronome_pcm_init();
    if (out_len != NULL) {
        *out_len = METRONOME_TICK_SAMPLES;
    }
    return s_tick_pcm;
}

const int16_t *metronome_pcm_bell(size_t *out_len)
{
    metronome_pcm_init();
    if (out_len != NULL) {
        *out_len = METRONOME_BELL_SAMPLES;
    }
    return s_bell_pcm;
}

void metronome_seq_init(metronome_seq_t *s, uint16_t bpm, uint8_t beats_per_bar,
                        uint8_t accent_first)
{
    if (s == NULL) {
        return;
    }
    metronome_pcm_init();
    const uint8_t bar = (beats_per_bar == 2u || beats_per_bar == 3u ||
                         beats_per_bar == 4u || beats_per_bar == 6u)
                            ? beats_per_bar
                            : METRONOME_BEATS_DEFAULT;
    for (size_t i = 0; i < sizeof(*s); i++) {
        ((unsigned char *)s)[i] = 0;
    }
    s->bpm = metronome_model_clamp_bpm(bpm);
    s->beats_per_bar = bar;
    s->accent_first = accent_first ? 1u : 0u;
    s->bar_beat_offset = 0u;
    s->cursor = 0;
    s->next_beat_pos = 0;
    s->next_beat_no = 0;
}

void metronome_seq_set_bpm(metronome_seq_t *s, uint16_t bpm)
{
    if (s == NULL) {
        return;
    }
    const uint16_t nb = metronome_model_clamp_bpm(bpm);
    if (s->cursor == 0u && s->next_beat_no == 0u) {
        s->bpm = nb;
        s->pending_bpm = 0u;
        return;
    }
    s->pending_bpm = nb;
}

void metronome_seq_set_meter(metronome_seq_t *s, uint8_t beats_per_bar, uint8_t accent_first)
{
    if (s == NULL) {
        return;
    }
    if (beats_per_bar != 2u && beats_per_bar != 3u && beats_per_bar != 4u &&
        beats_per_bar != 6u) {
        return;
    }
    if (s->cursor == 0u && s->next_beat_no == 0u) {
        s->beats_per_bar = beats_per_bar;
        s->accent_first = accent_first ? 1u : 0u;
        s->bar_beat_offset = 0u;
        s->has_pending_meter = 0u;
        return;
    }
    s->pending_bar = beats_per_bar;
    s->pending_accent = accent_first ? 1u : 0u;
    s->has_pending_meter = 1u;
}

static uint32_t ring_oldest_index(const metronome_seq_t *s)
{
    return (s->ring_head + METRONOME_SEQ_RING_CAP - s->ring_count) %
           METRONOME_SEQ_RING_CAP;
}

static void ring_push(metronome_seq_t *s, const metronome_seq_beat_t *entry)
{
    s->ring[s->ring_head] = *entry;
    s->ring_head = (s->ring_head + 1u) % METRONOME_SEQ_RING_CAP;
    if (s->ring_count < METRONOME_SEQ_RING_CAP) {
        s->ring_count++;
    }
}

static void place_beat_if_due(metronome_seq_t *s, uint64_t p)
{
    if (p != s->next_beat_pos) {
        return;
    }
    if (s->pending_bpm != 0u) {
        s->bpm = s->pending_bpm;
        s->pending_bpm = 0u;
    }
    if (s->has_pending_meter) {
        s->beats_per_bar = s->pending_bar;
        s->accent_first = s->pending_accent;
        s->bar_beat_offset = metronome_bar_beat_offset((uint64_t)s->next_beat_no,
                                                       s->beats_per_bar);
        s->has_pending_meter = 0u;
    }

    const uint32_t bar = s->beats_per_bar;
    const uint8_t beat_index = (uint8_t)(((uint32_t)(s->next_beat_no % bar) +
                                          (uint32_t)s->bar_beat_offset) %
                                         bar);
    size_t pcm_len = 0;
    const bool bell = (s->accent_first != 0u && beat_index == 0u);
    s->active_pcm = bell ? metronome_pcm_bell(&pcm_len) : metronome_pcm_tick(&pcm_len);
    s->active_len = (uint32_t)pcm_len;
    s->active_start = p;
    if (bell) {
        s->bells_total++;
    } else {
        s->clicks_total++;
    }

    const uint32_t bpm = s->bpm;
    uint32_t interval = METRONOME_NUM_SAMPLES / bpm;
    s->period_rem += METRONOME_NUM_SAMPLES % bpm;
    if (s->period_rem >= bpm) {
        interval++;
        s->period_rem -= bpm;
    }

    metronome_seq_beat_t e = {
        .start_pos = p,
        .beat_no = s->next_beat_no,
        .period_len = interval,
        .bar = s->beats_per_bar,
        .offset = s->bar_beat_offset,
    };
    ring_push(s, &e);
    s->next_beat_pos = p + interval;
    s->next_beat_no++;
}

size_t metronome_seq_pull(metronome_seq_t *s, int16_t *out, size_t count)
{
    if (s == NULL || out == NULL) {
        return 0;
    }
    for (size_t i = 0; i < count; i++) {
        const uint64_t p = s->cursor;
        place_beat_if_due(s, p);
        int16_t v = 0;
        if (s->active_pcm != NULL) {
            const uint64_t idx = p - s->active_start;
            if (idx < s->active_len) {
                v = s->active_pcm[idx];
            } else {
                s->active_pcm = NULL;
            }
        }
        out[i] = v;
        s->cursor = p + 1u;
    }
    return count;
}

float metronome_seq_phase_at(const metronome_seq_t *s, uint64_t audible_sample,
                             uint8_t *out_beat_index)
{
    if (s == NULL) {
        if (out_beat_index != NULL) {
            *out_beat_index = 0u;
        }
        return 0.0f;
    }
    if (s->ring_count == 0u) {
        if (out_beat_index != NULL) {
            const uint32_t bar = s->beats_per_bar > 0u ? s->beats_per_bar : 1u;
            *out_beat_index = (uint8_t)((s->bar_beat_offset) % bar);
        }
        return 0.0f;
    }

    const uint32_t oldest = ring_oldest_index(s);
    // 从最新往最老找 start_pos <= audible_sample 的最后一拍。
    for (uint32_t k = s->ring_count; k-- > 0u;) {
        const uint32_t idx = (oldest + k) % METRONOME_SEQ_RING_CAP;
        const metronome_seq_beat_t *e = &s->ring[idx];
        if (audible_sample < e->start_pos) {
            continue;
        }
        uint32_t l = e->period_len > 0u ? e->period_len : 1u;
        if (k + 1u < s->ring_count) {
            const uint32_t nidx = (oldest + k + 1u) % METRONOME_SEQ_RING_CAP;
            const uint64_t d = s->ring[nidx].start_pos - e->start_pos;
            if (d > 0u && d <= UINT32_MAX) {
                l = (uint32_t)d;
            }
        }
        float frac = (float)(audible_sample - e->start_pos) / (float)l;
        if (frac < 0.0f) {
            frac = 0.0f;
        }
        if (k + 1u == s->ring_count && frac > 0.999f) {
            frac = 0.999f; // 最新已排拍尾部不外推进入尚未排入 PCM 的下一拍
        }
        if (out_beat_index != NULL) {
            const uint32_t bar = e->bar > 0u ? e->bar : 1u;
            *out_beat_index = (uint8_t)(((uint32_t)(e->beat_no % bar) +
                                        (uint32_t)(e->offset % bar)) %
                                       bar);
        }
        return (float)e->beat_no + frac;
    }

    // audible_sample 早于环内最老拍（理论上仅发生于极长暂停后，正常不会触发）：钳到最老拍起点。
    const metronome_seq_beat_t *first = &s->ring[oldest];
    if (out_beat_index != NULL) {
        const uint32_t bar = first->bar > 0u ? first->bar : 1u;
        *out_beat_index = (uint8_t)(((uint32_t)(first->beat_no % bar) +
                                    (uint32_t)(first->offset % bar)) %
                                   bar);
    }
    return (float)first->beat_no;
}
