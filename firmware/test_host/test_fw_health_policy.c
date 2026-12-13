#include "fw_health_policy.h"
#include "test.h"

static void test_startup_wait_then_three_consecutive_passes(void)
{
    fw_health_progress_t progress = {0};
    CHECK_EQ_INT(fw_health_policy_next(&progress, false), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONFIRM);
    CHECK_EQ_INT(progress.samples, 4);
}

static void test_intermittent_failure_resets_consecutive_count(void)
{
    fw_health_progress_t progress = {0};
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, false), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONTINUE);
    CHECK_EQ_INT(fw_health_policy_next(&progress, true), FW_HEALTH_CONFIRM);
    CHECK_EQ_INT(progress.samples, 6);
}

static void test_persistent_failure_rolls_back_at_bounded_deadline(void)
{
    fw_health_progress_t progress = {0};
    for (uint8_t sample = 0; sample < FW_HEALTH_MAX_SAMPLES - 1; sample++) {
        CHECK_EQ_INT(fw_health_policy_next(&progress, sample % 3 == 0), FW_HEALTH_CONTINUE);
    }
    CHECK_EQ_INT(fw_health_policy_next(&progress, false), FW_HEALTH_ROLLBACK);
    CHECK_EQ_INT(progress.samples, FW_HEALTH_MAX_SAMPLES);
}

int main(void)
{
    RUN_TEST(test_startup_wait_then_three_consecutive_passes);
    RUN_TEST(test_intermittent_failure_resets_consecutive_count);
    RUN_TEST(test_persistent_failure_rolls_back_at_bounded_deadline);
    return test_report();
}
