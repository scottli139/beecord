#include <stdint.h>

#include "touch_hold.h"
#include "test.h"

static touch_hold_out_t step_ok(touch_hold_t *st, uint8_t n, int32_t x, int32_t y, uint32_t now)
{
    touch_hold_out_t out;
    touch_hold_step(st, true, n, x, y, now, &out);
    return out;
}

static touch_hold_out_t step_err(touch_hold_t *st, uint32_t now)
{
    touch_hold_out_t out;
    touch_hold_step(st, false, 99u, 9999, 9999, now, &out);
    return out;
}

int main(void)
{
    touch_hold_t st;
    touch_hold_init(&st);
    touch_hold_out_t o = step_err(&st, 1000u);
    CHECK(st.calls == 1u && st.fail_reads == 1u);
    CHECK(o.count == 0u && !o.held && !o.timeout_release);
    CHECK(!touch_hold_is_pressed(&st));

    o = step_ok(&st, 1u, 100, 300, 1020u);
    CHECK(o.count == 1u && o.x == 100 && o.y == 300);
    CHECK(st.press_edges == 1u && touch_hold_is_pressed(&st));
    o = step_ok(&st, 1u, 104, 292, 1040u);
    CHECK(o.count == 1u && o.x == 104 && o.y == 292);

    o = step_err(&st, 1060u);
    CHECK(o.count == 1u && o.held && o.x == 104 && o.y == 292);
    o = step_err(&st, 1100u);
    CHECK(o.count == 1u && o.held && o.x == 104 && o.y == 292);
    CHECK(st.release_edges == 0u && st.press_edges == 1u);

    o = step_ok(&st, 1u, 120, 250, 1110u);
    CHECK(o.count == 1u && !o.held && o.x == 120 && o.y == 250);
    CHECK(st.release_edges == 0u && st.press_edges == 1u);

    o = step_err(&st, 1200u);
    CHECK(o.held && o.count == 1u);
    o = step_err(&st, 1200u + TOUCH_HOLD_FAIL_BUDGET_MS);
    CHECK(o.held && o.count == 1u);
    o = step_err(&st, 1200u + TOUCH_HOLD_FAIL_BUDGET_MS + 1u);
    CHECK(!o.held && o.timeout_release && o.count == 0u);
    CHECK(!touch_hold_is_pressed(&st) && st.timeout_releases == 1u && st.release_edges == 0u);
    o = step_err(&st, 1400u);
    CHECK(o.count == 0u && !o.held && !o.timeout_release);

    o = step_ok(&st, 1u, 240, 160, 1500u);
    CHECK(o.count == 1u && o.x == 240 && o.y == 160 && st.press_edges == 2u);
    o = step_ok(&st, 0u, 999, 999, 1520u);
    CHECK(o.count == 0u && st.release_edges == 1u);
    o = step_ok(&st, 0u, 999, 999, 1540u);
    CHECK(o.count == 0u && st.release_edges == 1u);

    touch_hold_t wrap_st;
    touch_hold_init(&wrap_st);
    step_ok(&wrap_st, 1u, 50, 60, UINT32_MAX - 100u);
    o = step_err(&wrap_st, UINT32_MAX - 90u);
    CHECK(o.held);
    o = step_err(&wrap_st, 10u);
    CHECK(o.held && (uint32_t)(10u - (UINT32_MAX - 100u)) == 111u);
    o = step_err(&wrap_st, 30u);
    CHECK(o.timeout_release && (uint32_t)(30u - (UINT32_MAX - 100u)) == 131u);

    touch_hold_step(NULL, true, 1u, 1, 1, 0u, &o);
    touch_hold_step(&st, true, 1u, 1, 1, 0u, NULL);
    touch_hold_init(NULL);
    CHECK(!touch_hold_is_pressed(NULL));

    return test_report();
}
