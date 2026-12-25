#include "touch_hold.h"

#include <string.h>

void touch_hold_init(touch_hold_t *st)
{
    if (st != NULL) {
        memset(st, 0, sizeof(*st));
    }
}

bool touch_hold_is_pressed(const touch_hold_t *st)
{
    return st != NULL && st->pressed;
}

void touch_hold_step(touch_hold_t *st, bool raw_ok, uint8_t raw_count,
                     int32_t raw_x, int32_t raw_y, uint32_t now_ms,
                     touch_hold_out_t *out)
{
    if (out == NULL) {
        return;
    }
    out->x = 0;
    out->y = 0;
    out->count = 0u;
    out->held = false;
    out->timeout_release = false;
    if (st == NULL) {
        return;
    }

    st->calls++;
    out->x = st->x;
    out->y = st->y;

    if (raw_ok) {
        st->ok_reads++;
        st->fail_active = false;
        st->fail_since_ms = 0u;
        if (raw_count > 0u) {
            if (!st->pressed) {
                st->press_edges++;
            }
            st->pressed = true;
            st->x = raw_x;
            st->y = raw_y;
            out->x = raw_x;
            out->y = raw_y;
            out->count = 1u;
        } else {
            if (st->pressed) {
                st->release_edges++;
            }
            st->pressed = false;
            out->count = 0u;
        }
        return;
    }

    st->fail_reads++;
    if (!st->pressed) {
        st->fail_active = false;
        st->fail_since_ms = 0u;
        return;
    }

    if (!st->fail_active) {
        st->fail_active = true;
        st->fail_since_ms = now_ms;
    }
    const uint32_t elapsed = (uint32_t)(now_ms - st->fail_since_ms);
    if (elapsed <= TOUCH_HOLD_FAIL_BUDGET_MS) {
        st->hold_frames++;
        out->held = true;
        out->count = 1u;
        return;
    }

    st->pressed = false;
    st->fail_active = false;
    st->timeout_releases++;
    out->count = 0u;
    out->timeout_release = true;
}
