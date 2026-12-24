#include "orient_policy.h"

static void normalize_axis_sign(int *axis, int *sign)
{
    if (*axis < 0 || *axis > 2) {
        *axis = ORIENT_DEFAULT_UP_AXIS;
    }
    *sign = (*sign < 0) ? -1 : 1;
}

void orient_policy_clear_candidate(orient_policy_t *p)
{
    if (p == 0) {
        return;
    }
    p->candidate_inverted = 0;
    p->candidate_count = 0;
}

void orient_policy_init(orient_policy_t *p, int up_axis, int up_sign)
{
    if (p == 0) {
        return;
    }
    normalize_axis_sign(&up_axis, &up_sign);
    p->mode = ORIENT_MODE_AUTO;
    p->inverted = false;
    p->map.up_axis = up_axis;
    p->map.up_sign = up_sign;
    p->confirm_samples = ORIENT_DEFAULT_CONFIRM_SAMPLES;
    orient_policy_clear_candidate(p);
}

void orient_policy_set_axis_map(orient_policy_t *p, int up_axis, int up_sign)
{
    if (p == 0) {
        return;
    }
    normalize_axis_sign(&up_axis, &up_sign);
    p->map.up_axis = up_axis;
    p->map.up_sign = up_sign;
    orient_policy_clear_candidate(p);
}

bool orient_policy_set_mode(orient_policy_t *p, orient_mode_t mode)
{
    if (p == 0) {
        return false;
    }
    if (mode != ORIENT_MODE_AUTO && mode != ORIENT_MODE_FORCE_0 &&
        mode != ORIENT_MODE_FORCE_180) {
        return false;
    }
    const bool prev = p->inverted;
    p->mode = mode;
    orient_policy_clear_candidate(p);
    if (mode == ORIENT_MODE_FORCE_0) {
        p->inverted = false;
    } else if (mode == ORIENT_MODE_FORCE_180) {
        p->inverted = true;
    }
    return p->inverted != prev;
}

bool orient_policy_set_inverted_now(orient_policy_t *p, bool inverted)
{
    if (p == 0) {
        return false;
    }
    const bool prev = p->inverted;
    p->inverted = inverted;
    orient_policy_clear_candidate(p);
    return p->inverted != prev;
}

int orient_policy_classify(const orient_policy_t *p, int16_t ax, int16_t ay, int16_t az)
{
    if (p == 0) {
        return -1;
    }
    const int16_t raw[3] = {ax, ay, az};
    int axis = p->map.up_axis;
    if (axis < 0 || axis > 2) {
        axis = ORIENT_DEFAULT_UP_AXIS;
    }
    const int64_t up = (int64_t)raw[axis] * (p->map.up_sign < 0 ? -1 : 1);
    const int64_t x = ax;
    const int64_t y = ay;
    const int64_t z = az;
    const int64_t norm2 = x * x + y * y + z * z;
    if (norm2 <= 0 || up == 0) {
        return -1;
    }
    if (2 * up * up >= norm2) {
        return up > 0 ? 0 : 1;
    }
    return -1;
}

bool orient_policy_feed(orient_policy_t *p, int16_t ax, int16_t ay, int16_t az, bool *out_inverted)
{
    if (p == 0) {
        if (out_inverted != 0) {
            *out_inverted = false;
        }
        return false;
    }
    const bool prev = p->inverted;

    if (p->mode == ORIENT_MODE_FORCE_0 || p->mode == ORIENT_MODE_FORCE_180) {
        p->inverted = (p->mode == ORIENT_MODE_FORCE_180);
        orient_policy_clear_candidate(p);
    } else {
        const int cand = orient_policy_classify(p, ax, ay, az);
        if (cand < 0 || (cand != 0) == p->inverted) {
            orient_policy_clear_candidate(p);
        } else {
            const uint8_t cand_u8 = (uint8_t)(cand != 0 ? 1 : 0);
            if (p->candidate_count > 0 && p->candidate_inverted == cand_u8) {
                if (p->candidate_count < 255u) {
                    p->candidate_count++;
                }
            } else {
                p->candidate_inverted = cand_u8;
                p->candidate_count = 1u;
            }
            const uint8_t need = p->confirm_samples > 0u ? p->confirm_samples : 1u;
            if (p->candidate_count >= need) {
                p->inverted = (cand != 0);
                orient_policy_clear_candidate(p);
            }
        }
    }

    if (out_inverted != 0) {
        *out_inverted = p->inverted;
    }
    return p->inverted != prev;
}
