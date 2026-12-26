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
    const uint32_t B = TOUCH_HOLD_FAIL_BUDGET_MS;
    CHECK(B >= 1u && B <= 50u);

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

    o = step_err(&st, 1040u + 1u);
    CHECK(o.count == 1u && o.held && o.x == 104 && o.y == 292);
    o = step_err(&st, 1040u + B);
    CHECK(o.count == 1u && o.held && o.x == 104 && o.y == 292);
    CHECK(st.release_edges == 0u && st.press_edges == 1u);

    o = step_ok(&st, 1u, 120, 250, 1040u + B + 1u);
    CHECK(o.count == 1u && !o.held && o.x == 120 && o.y == 250);
    CHECK(st.release_edges == 0u && st.press_edges == 1u);

    o = step_err(&st, 1200u);
    CHECK(o.held && o.count == 1u);
    o = step_err(&st, 1200u + B);
    CHECK(o.held && o.count == 1u);
    o = step_err(&st, 1200u + B + 1u);
    CHECK(!o.held && o.timeout_release && o.count == 0u);
    CHECK(!touch_hold_is_pressed(&st) && st.timeout_releases == 1u && st.release_edges == 0u);
    o = step_err(&st, 1400u);
    CHECK(o.count == 0u && !o.held && !o.timeout_release);

    o = step_ok(&st, 1u, 240, 160, 1500u);
    CHECK(o.count == 1u && o.x == 240 && o.y == 160 && st.press_edges == 2u);
    o = step_ok(&st, 0u, 999, 999, 1505u);
    CHECK(o.count == 0u && st.release_edges == 1u);
    o = step_ok(&st, 0u, 999, 999, 1510u);
    CHECK(o.count == 0u && st.release_edges == 1u);

    // CST9220 松手边界 ACK 未就绪短窗口：短桥接后一旦拿到有效 n=0 立即释放，不拖尾
    touch_hold_t rel_st;
    touch_hold_init(&rel_st);
    step_ok(&rel_st, 1u, 60, 430, 3000u);
    o = step_err(&rel_st, 3008u);
    CHECK(o.count == 1u && o.held && o.x == 60 && o.y == 430);
    o = step_ok(&rel_st, 0u, 0, 0, 3016u);
    CHECK(o.count == 0u && !o.held && !o.timeout_release);
    CHECK(!touch_hold_is_pressed(&rel_st) && rel_st.release_edges == 1u);
    // 紧接着快速点下一颗按钮：干净新按下沿，不与上一颗合并
    o = step_ok(&rel_st, 1u, 190, 430, 3056u);
    CHECK(o.count == 1u && !o.held && o.x == 190 && o.y == 430);
    CHECK(rel_st.press_edges == 2u && rel_st.release_edges == 1u);

    // 预算耗尽后手指未离开但持续读失败：单次干净超时释放、不假重按，恢复有效坐标后才新按下
    touch_hold_t to_st;
    touch_hold_init(&to_st);
    step_ok(&to_st, 1u, 300, 430, 4000u);
    step_err(&to_st, 4004u);
    o = step_err(&to_st, 4004u + B + 1u);
    CHECK(o.timeout_release && o.count == 0u && to_st.timeout_releases == 1u);
    o = step_err(&to_st, 4004u + B + 20u);
    CHECK(o.count == 0u && !o.timeout_release);
    o = step_ok(&to_st, 1u, 300, 430, 4004u + B + 40u);
    CHECK(o.count == 1u && to_st.press_edges == 2u);

    touch_hold_t wrap_st;
    touch_hold_init(&wrap_st);
    const uint32_t t_fail0 = UINT32_MAX - 4u;
    const uint32_t t_fail1 = (uint32_t)(t_fail0 + B); // 跨 uint32 回绕后距首次失败恰好 B ms
    CHECK(t_fail1 < t_fail0 && (uint32_t)(t_fail1 - t_fail0) == B);
    step_ok(&wrap_st, 1u, 50, 60, t_fail0 - 1u);
    o = step_err(&wrap_st, t_fail0);
    CHECK(o.held && o.count == 1u);
    o = step_err(&wrap_st, t_fail1);
    CHECK(o.held && o.count == 1u);
    o = step_err(&wrap_st, (uint32_t)(t_fail1 + 1u));
    CHECK(o.timeout_release && o.count == 0u);

    touch_hold_step(NULL, true, 1u, 1, 1, 0u, &o);
    touch_hold_step(&st, true, 1u, 1, 1, 0u, NULL);
    touch_hold_init(NULL);
    CHECK(!touch_hold_is_pressed(NULL));

    return test_report();
}
