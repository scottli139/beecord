#include "orient_policy.h"
#include "test.h"

#include <limits.h>

#define G_LSB 8192 // ±4g 量程下约 1g 的 LSB 数

static void feed_n(orient_policy_t *p, int16_t ax, int16_t ay, int16_t az, int n, int expect_changes)
{
    int changes = 0;
    for (int i = 0; i < n; i++) {
        bool out = !p->inverted;
        if (orient_policy_feed(p, ax, ay, az, &out)) {
            changes++;
        }
        CHECK(out == p->inverted);
    }
    CHECK_EQ_INT(changes, expect_changes);
}

static void test_init_and_axis_map_validation(void)
{
    orient_policy_t p;
    orient_policy_init(&p, 1, 1);
    CHECK_EQ_INT(p.mode, ORIENT_MODE_AUTO);
    CHECK_EQ_INT(p.inverted, false);
    CHECK_EQ_INT(p.map.up_axis, 1);
    CHECK_EQ_INT(p.map.up_sign, 1);
    CHECK_EQ_INT(p.confirm_samples, ORIENT_DEFAULT_CONFIRM_SAMPLES);

    orient_policy_set_axis_map(&p, 99, -7);
    CHECK_EQ_INT(p.map.up_axis, ORIENT_DEFAULT_UP_AXIS);
    CHECK_EQ_INT(p.map.up_sign, -1);

    orient_policy_set_axis_map(&p, 0, 0);
    CHECK_EQ_INT(p.map.up_axis, 0);
    CHECK_EQ_INT(p.map.up_sign, 1);

    orient_policy_set_mode(&p, (orient_mode_t)77);
    CHECK_EQ_INT(p.mode, ORIENT_MODE_AUTO);

    orient_policy_init(NULL, 0, 1);
    orient_policy_clear_candidate(NULL);
    orient_policy_set_axis_map(NULL, 0, 1);
    orient_policy_set_mode(NULL, ORIENT_MODE_FORCE_0);
    orient_policy_set_inverted_now(NULL, true);
    CHECK_EQ_INT(orient_policy_classify(NULL, 0, G_LSB, 0), -1);
    CHECK_EQ_INT(orient_policy_feed(NULL, 0, G_LSB, 0, NULL), false);
}

static void test_classify_geometry_boundaries(void)
{
    orient_policy_t p;
    orient_policy_init(&p, 1, 1);

    CHECK_EQ_INT(orient_policy_classify(&p, 0, G_LSB, 0), 0);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, -G_LSB, 0), 1);

    // 平放桌面（重力主要沿屏幕法线 Z 轴）：正反两面平放均返回保持
    CHECK_EQ_INT(orient_policy_classify(&p, 0, 0, G_LSB), -1);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, 0, -G_LSB), -1);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, 0, 0), -1);

    // 45° 边界：2*u² >= norm²（即 u² >= other²）恰好成立判方向，略小则保持
    CHECK_EQ_INT(orient_policy_classify(&p, 6000, 6000, 0), 0);
    CHECK_EQ_INT(orient_policy_classify(&p, 6000, -6000, 0), 1);
    CHECK_EQ_INT(orient_policy_classify(&p, 6000, 5900, 0), -1);
    CHECK_EQ_INT(orient_policy_classify(&p, 6000, -5900, 0), -1);

    // 极端 int16 值不溢出且方向正确
    CHECK_EQ_INT(orient_policy_classify(&p, INT16_MIN, 0, 0), -1);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, INT16_MIN, 0), 1);
    CHECK_EQ_INT(orient_policy_classify(&p, INT16_MAX, INT16_MAX, INT16_MAX), -1);
}

static void test_auto_debounce_and_hysteresis(void)
{
    orient_policy_t p;
    orient_policy_init(&p, 1, 1);

    // 倒立候选前 3 次不翻，第 4 次翻转
    for (int i = 0; i < 3; i++) {
        bool out = true;
        CHECK(!orient_policy_feed(&p, 0, -G_LSB, 0, &out));
        CHECK(!out && !p.inverted);
    }
    bool out = false;
    CHECK(orient_policy_feed(&p, 0, -G_LSB, 0, &out));
    CHECK(out && p.inverted);

    // 平放桌面 20 次保持 180° 不回翻
    feed_n(&p, 0, 0, G_LSB, 20, 0);
    CHECK(p.inverted);

    // 候选中途插入平放/正立样本清零计数，需重新连续 4 次才翻回 0°
    feed_n(&p, 0, G_LSB, 0, 2, 0);
    feed_n(&p, 0, 0, -G_LSB, 3, 0); // 平放打断后仍为 0 候选
    feed_n(&p, 0, G_LSB, 0, 2, 0);  // 平放打断了正立候选
    feed_n(&p, 0, G_LSB, 0, 4, 1);  // 重新连续 4 次才翻回 0°
    CHECK(!p.inverted);

    // 45°~135° 过渡斜放反复抖动不改变方向
    feed_n(&p, 0, 2000, 7800, 30, 0);
    feed_n(&p, 0, -2000, -7800, 30, 0);
    CHECK(!p.inverted);
}

static void test_manual_modes_and_return_to_auto(void)
{
    orient_policy_t p;
    orient_policy_init(&p, 1, 1);

    CHECK(orient_policy_set_mode(&p, ORIENT_MODE_FORCE_180));
    bool out = true;
    CHECK(!orient_policy_feed(&p, 0, G_LSB, 0, &out));
    CHECK(out && p.inverted);
    feed_n(&p, 0, G_LSB, 0, 20, 0);
    CHECK(p.inverted);

    CHECK(orient_policy_set_mode(&p, ORIENT_MODE_FORCE_0));
    CHECK(!p.inverted);
    CHECK(!orient_policy_feed(&p, 0, -G_LSB, 0, &out));
    CHECK(!out && !p.inverted);
    feed_n(&p, 0, -G_LSB, 0, 20, 0);
    CHECK(!p.inverted);

    // 手动锁 180° 后切回 AUTO：保持当前方向不立即跳变，再按样本去抖切换
    CHECK(orient_policy_set_mode(&p, ORIENT_MODE_FORCE_180));
    CHECK(!orient_policy_set_mode(&p, ORIENT_MODE_AUTO));
    CHECK(p.inverted);
    feed_n(&p, 0, G_LSB, 0, 3, 0);
    feed_n(&p, 0, G_LSB, 0, 1, 1);
    CHECK(!p.inverted);

    orient_policy_set_inverted_now(&p, true);
    CHECK(p.inverted && p.candidate_count == 0u);
}

static void test_alternate_axis_mapping(void)
{
    orient_policy_t p;
    orient_policy_init(&p, 0, -1); // 屏幕上方对应 -X 轴

    CHECK_EQ_INT(orient_policy_classify(&p, -G_LSB, 0, 0), 0);
    CHECK_EQ_INT(orient_policy_classify(&p, G_LSB, 0, 0), 1);
    feed_n(&p, -G_LSB, 0, 0, 4, 0); // 初始已 0°，无需翻转
    feed_n(&p, G_LSB, 0, 0, 4, 1);
    CHECK(p.inverted);

    orient_policy_set_axis_map(&p, 2, 1); // 改为 Z 轴向上
    CHECK(p.candidate_count == 0u);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, 0, G_LSB), 0);
    CHECK_EQ_INT(orient_policy_classify(&p, 0, 0, -G_LSB), 1);
}

int main(void)
{
    RUN_TEST(test_init_and_axis_map_validation);
    RUN_TEST(test_classify_geometry_boundaries);
    RUN_TEST(test_auto_debounce_and_hysteresis);
    RUN_TEST(test_manual_modes_and_return_to_auto);
    RUN_TEST(test_alternate_axis_mapping);
    return test_report();
}
