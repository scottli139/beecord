#include "metronome_model.h"

#include <math.h>
#include <stddef.h>

#define METRO_PI 3.14159265358979323846f

static const uint16_t s_scale_bpm[METRONOME_SCALE_COUNT] = {
    40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 63, 66, 69, 72, 76, 80, 84, 88, 92,
    96, 100, 104, 108, 112, 116, 120, 126, 132, 138, 144, 152, 160, 168, 176, 184, 192,
    200, 208,
};

static bool bar_valid(uint8_t beats_per_bar)
{
    return beats_per_bar == 2u || beats_per_bar == 3u || beats_per_bar == 4u ||
           beats_per_bar == 6u;
}

void metronome_model_init(metronome_model_t *m)
{
    if (m == NULL) {
        return;
    }
    m->bpm = METRONOME_BPM_DEFAULT;
    m->beats_per_bar = METRONOME_BEATS_DEFAULT;
    m->accent_first = 1u;
    m->vol = METRONOME_VOL_DEFAULT;
    m->state = METRONOME_STATE_STOPPED;
    m->stop_reason = METRONOME_STOP_NONE;
    m->audio_error = 0u;
}

uint16_t metronome_model_clamp_bpm(int32_t bpm)
{
    if (bpm < (int32_t)METRONOME_BPM_MIN) {
        return METRONOME_BPM_MIN;
    }
    if (bpm > (int32_t)METRONOME_BPM_MAX) {
        return METRONOME_BPM_MAX;
    }
    return (uint16_t)bpm;
}

bool metronome_model_set_bpm(metronome_model_t *m, int32_t bpm)
{
    if (m == NULL) {
        return false;
    }
    const uint16_t nb = metronome_model_clamp_bpm(bpm);
    if (nb == m->bpm) {
        return false;
    }
    m->bpm = nb;
    return true;
}

bool metronome_model_adjust_bpm(metronome_model_t *m, int32_t delta)
{
    if (m == NULL) {
        return false;
    }
    return metronome_model_set_bpm(m, (int32_t)m->bpm + delta);
}

bool metronome_model_set_meter(metronome_model_t *m, uint8_t beats_per_bar, bool accent_first)
{
    if (m == NULL || !bar_valid(beats_per_bar)) {
        return false;
    }
    const bool changed = m->beats_per_bar != beats_per_bar ||
                         (m->accent_first != 0u) != accent_first;
    m->beats_per_bar = beats_per_bar;
    m->accent_first = accent_first ? 1u : 0u;
    return changed;
}

bool metronome_model_set_meter_button(metronome_model_t *m, uint8_t lever)
{
    if (m == NULL) {
        return false;
    }
    if (lever == 0u) {
        return metronome_model_set_meter(m, m->beats_per_bar, false);
    }
    if (!bar_valid(lever)) {
        return false;
    }
    return metronome_model_set_meter(m, lever, true);
}

void metronome_model_cycle_vol(metronome_model_t *m)
{
    if (m == NULL) {
        return;
    }
    m->vol = (uint8_t)((m->vol + 1u) % METRONOME_VOL_COUNT);
}

uint8_t metronome_model_vol_to_codec_vol(uint8_t vol_level)
{
    switch (vol_level) {
    case METRONOME_VOL_LOW:
        return 35u;
    case METRONOME_VOL_HIGH:
        return 85u;
    case METRONOME_VOL_MID:
    default:
        return 60u;
    }
}

const char *metronome_model_vol_label(uint8_t vol_level)
{
    switch (vol_level) {
    case METRONOME_VOL_LOW:
        return "低";
    case METRONOME_VOL_HIGH:
        return "高";
    case METRONOME_VOL_MID:
    default:
        return "中";
    }
}

metronome_start_result_t metronome_model_start(metronome_model_t *m, bool rec_busy)
{
    if (m == NULL) {
        return METRONOME_START_AUDIO_ERROR;
    }
    if (rec_busy) {
        return METRONOME_START_BLOCKED_REC;
    }
    m->state = METRONOME_STATE_RUNNING;
    m->stop_reason = METRONOME_STOP_NONE;
    m->audio_error = 0u;
    return METRONOME_START_OK;
}

void metronome_model_stop(metronome_model_t *m, metronome_stop_reason_t reason)
{
    if (m == NULL) {
        return;
    }
    if (m->state == METRONOME_STATE_RUNNING) {
        m->state = METRONOME_STATE_STOPPED;
        m->stop_reason = (uint8_t)reason;
        m->audio_error = reason == METRONOME_STOP_AUDIO_ERROR ? 1u : 0u;
        return;
    }
    // 幂等：已停止时保留首个打断原因；录音打断优先级最高可覆盖普通提示音抢占。
    if (reason == METRONOME_STOP_RECORDING && m->stop_reason != METRONOME_STOP_RECORDING) {
        m->stop_reason = (uint8_t)reason;
        m->audio_error = 0u;
    } else if (reason == METRONOME_STOP_MED_REMINDER &&
               m->stop_reason == METRONOME_STOP_BEEP_PREEMPT) {
        // 用药提醒先经提示音抢占（BEEP_PREEMPT），随后提醒浮层可见时确认真实来源为提醒。
        m->stop_reason = (uint8_t)reason;
    } else if (reason == METRONOME_STOP_SCREEN_OFF &&
               (m->stop_reason == METRONOME_STOP_NONE || m->stop_reason == METRONOME_STOP_USER)) {
        m->stop_reason = (uint8_t)reason;
        m->audio_error = 0u;
    } else if (reason == METRONOME_STOP_AUDIO_ERROR) {
        m->stop_reason = (uint8_t)METRONOME_STOP_AUDIO_ERROR;
        m->audio_error = 1u;
    }
}

const char *metronome_model_tempo_term(uint16_t bpm)
{
    if (bpm < 60u) return "Largo";
    if (bpm < 66u) return "Larghetto";
    if (bpm < 76u) return "Adagio";
    if (bpm < 108u) return "Andante";
    if (bpm < 120u) return "Moderato";
    if (bpm < 168u) return "Allegro";
    return "Presto";
}

uint16_t metronome_scale_bpm(uint32_t index)
{
    if (index >= METRONOME_SCALE_COUNT) {
        index = METRONOME_SCALE_COUNT - 1u;
    }
    return s_scale_bpm[index];
}

float metronome_scale_pos_index(uint16_t bpm)
{
    const uint16_t b = metronome_model_clamp_bpm(bpm);
    for (uint32_t i = 0; i + 1u < METRONOME_SCALE_COUNT; i++) {
        const uint16_t a = s_scale_bpm[i];
        const uint16_t c = s_scale_bpm[i + 1u];
        if (b >= a && b <= c) {
            return (float)i + (float)(b - a) / (float)(c - a);
        }
    }
    return (float)(METRONOME_SCALE_COUNT - 1u);
}

float metronome_scale_window_y(uint16_t bpm)
{
    const float u = metronome_scale_pos_index(bpm);
    return METRONOME_PLATE_TOP + METRONOME_SCALE_Y0 +
           u * ((METRONOME_SCALE_Y1 - METRONOME_SCALE_Y0) /
                (float)(METRONOME_SCALE_COUNT - 1u));
}

uint16_t metronome_scale_bpm_from_index(float index)
{
    if (index < 0.0f) {
        index = 0.0f;
    }
    if (index > (float)(METRONOME_SCALE_COUNT - 1u)) {
        index = (float)(METRONOME_SCALE_COUNT - 1u);
    }
    const uint32_t lo = (uint32_t)floorf(index);
    const uint32_t hi = lo + 1u < METRONOME_SCALE_COUNT ? lo + 1u : lo;
    const float frac = index - (float)lo;
    const float v = (float)s_scale_bpm[lo] +
                    (float)(s_scale_bpm[hi] - s_scale_bpm[lo]) * frac;
    return metronome_model_clamp_bpm((int32_t)lroundf(v));
}

uint16_t metronome_bpm_from_window_y(float win_y)
{
    const float y0 = METRONOME_SCALE_Y0;
    const float span = METRONOME_SCALE_Y1 - METRONOME_SCALE_Y0;
    float y_plate = win_y - METRONOME_PLATE_TOP;
    if (y_plate < y0) {
        y_plate = y0;
    } else if (y_plate > y0 + span) {
        y_plate = y0 + span;
    }
    const float u = (y_plate - y0) / (span / (float)(METRONOME_SCALE_COUNT - 1u));
    return metronome_scale_bpm_from_index(u);
}

float metronome_pendulum_angle_deg(float phase_beats)
{
    if (phase_beats < 0.0f) {
        phase_beats = 0.0f;
    }
    return METRONOME_AMPL_DEG * cosf(METRO_PI * phase_beats);
}

uint8_t metronome_bar_beat_offset(uint64_t next_beat_floor, uint8_t beats_per_bar)
{
    if (!bar_valid(beats_per_bar)) {
        return 0u;
    }
    return (uint8_t)(((uint64_t)beats_per_bar - (next_beat_floor % beats_per_bar)) %
                     beats_per_bar);
}

uint8_t metronome_beat_index_at_phase(float phase_beats, uint8_t bar_beat_offset,
                                      uint8_t beats_per_bar)
{
    if (phase_beats < 0.0f) {
        phase_beats = 0.0f;
    }
    if (!bar_valid(beats_per_bar)) {
        return 0u;
    }
    const uint64_t fl = (uint64_t)floorf(phase_beats);
    return (uint8_t)(((fl % beats_per_bar) + (bar_beat_offset % beats_per_bar)) %
                     beats_per_bar);
}

uint32_t metronome_model_pack_config(const metronome_model_t *m)
{
    if (m == NULL) {
        return (uint32_t)METRONOME_CFG_MAGIC << 16;
    }
    return ((uint32_t)METRONOME_CFG_MAGIC << 16) |
           ((uint32_t)m->bpm & 0xFFu) |
           (((uint32_t)m->beats_per_bar & 0x0Fu) << 8) |
           ((m->accent_first ? 1u : 0u) << 12) |
           (((uint32_t)m->vol & 0x03u) << 13);
}

bool metronome_model_apply_config_u32(metronome_model_t *m, uint32_t word)
{
    if (m == NULL || (word >> 16) != METRONOME_CFG_MAGIC) {
        return false;
    }
    const uint16_t bpm = (uint16_t)(word & 0xFFu);
    const uint8_t bar = (uint8_t)((word >> 8) & 0x0Fu);
    const uint8_t accent = (uint8_t)((word >> 12) & 0x01u);
    const uint8_t vol = (uint8_t)((word >> 13) & 0x03u);
    if (bpm < METRONOME_BPM_MIN || bpm > METRONOME_BPM_MAX || !bar_valid(bar) ||
        vol >= METRONOME_VOL_COUNT) {
        return false;
    }
    m->bpm = bpm;
    m->beats_per_bar = bar;
    m->accent_first = accent;
    m->vol = vol;
    return true;
}
