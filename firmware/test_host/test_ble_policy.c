#include "../main/ble/buzz_ble_policy.h"
#include "test.h"

static buzz_ble_policy_action_t step(buzz_ble_policy_t *p, buzz_ble_policy_evt_t evt,
                                     buzz_ble_state_t state)
{
    const buzz_ble_policy_action_t action = buzz_ble_policy_handle(p, evt);
    CHECK_EQ_INT(p->state, state);
    return action;
}

static void start_discoverable(buzz_ble_policy_t *p)
{
    CHECK_EQ_INT(buzz_ble_policy_init(p, BUZZ_BLE_MODE_ON_DEMAND),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(p, BUZZ_BLE_POLICY_EVT_REQUEST_ON, BUZZ_BLE_STATE_STARTING),
                 BUZZ_BLE_POLICY_ACTION_START_RADIO);
    CHECK_EQ_INT(step(p, BUZZ_BLE_POLICY_EVT_ADVERTISING, BUZZ_BLE_STATE_DISCOVERABLE),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_on_demand_boot_and_window_expiry(void)
{
    buzz_ble_policy_t p;
    start_discoverable(&p);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_STOP_RADIO);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_STOPPED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_connection_cancels_window_and_idle_stops(void)
{
    buzz_ble_policy_t p;
    start_discoverable(&p);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_CONNECTED, BUZZ_BLE_STATE_CONNECTED),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_CONNECTED),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_IDLE_EXPIRED, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_STOP_RADIO);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_STOPPED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_disconnect_opens_bounded_reconnect_window(void)
{
    buzz_ble_policy_t p;
    start_discoverable(&p);
    step(&p, BUZZ_BLE_POLICY_EVT_CONNECTED, BUZZ_BLE_STATE_CONNECTED);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_DISCONNECTED, BUZZ_BLE_STATE_DISCOVERABLE),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_CONNECTED, BUZZ_BLE_STATE_CONNECTED),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    step(&p, BUZZ_BLE_POLICY_EVT_DISCONNECTED, BUZZ_BLE_STATE_DISCOVERABLE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_STOP_RADIO);
}

static void test_manual_off_is_idempotent(void)
{
    buzz_ble_policy_t p;
    start_discoverable(&p);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_OFF, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_STOP_RADIO);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_OFF, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    step(&p, BUZZ_BLE_POLICY_EVT_STOPPED, BUZZ_BLE_STATE_OFF);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_OFF, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_start_failure_and_retry(void)
{
    buzz_ble_policy_t p;
    CHECK_EQ_INT(buzz_ble_policy_init(&p, BUZZ_BLE_MODE_ON_DEMAND),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_ON, BUZZ_BLE_STATE_STARTING);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_START_FAILED, BUZZ_BLE_STATE_ERROR),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_ON, BUZZ_BLE_STATE_STARTING),
                 BUZZ_BLE_POLICY_ACTION_START_RADIO);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_ADVERTISING, BUZZ_BLE_STATE_DISCOVERABLE),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_stop_failure_can_be_retried(void)
{
    buzz_ble_policy_t p;
    start_discoverable(&p);
    step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_OFF, BUZZ_BLE_STATE_STOPPING);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_STOP_FAILED, BUZZ_BLE_STATE_ERROR),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_REQUEST_OFF, BUZZ_BLE_STATE_STOPPING),
                 BUZZ_BLE_POLICY_ACTION_STOP_RADIO);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_STOPPED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_always_on_boot_timeout_and_idle_disconnect(void)
{
    buzz_ble_policy_t p;
    CHECK_EQ_INT(buzz_ble_policy_init(&p, BUZZ_BLE_MODE_ALWAYS_ON),
                 BUZZ_BLE_POLICY_ACTION_START_RADIO);
    CHECK_EQ_INT(p.state, BUZZ_BLE_STATE_STARTING);
    step(&p, BUZZ_BLE_POLICY_EVT_ADVERTISING, BUZZ_BLE_STATE_DISCOVERABLE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_DISCOVERABLE),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    step(&p, BUZZ_BLE_POLICY_EVT_CONNECTED, BUZZ_BLE_STATE_CONNECTED);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_IDLE_EXPIRED, BUZZ_BLE_STATE_CONNECTED),
                 BUZZ_BLE_POLICY_ACTION_DISCONNECT);
    step(&p, BUZZ_BLE_POLICY_EVT_DISCONNECTED, BUZZ_BLE_STATE_DISCOVERABLE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED, BUZZ_BLE_STATE_DISCOVERABLE),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

static void test_mode_switch_starts_only_from_off_or_error(void)
{
    buzz_ble_policy_t p;
    CHECK_EQ_INT(buzz_ble_policy_init(&p, BUZZ_BLE_MODE_ON_DEMAND),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(buzz_ble_policy_set_mode(&p, BUZZ_BLE_MODE_ALWAYS_ON),
                 BUZZ_BLE_POLICY_ACTION_START_RADIO);
    CHECK_EQ_INT(p.state, BUZZ_BLE_STATE_STARTING);
    step(&p, BUZZ_BLE_POLICY_EVT_ADVERTISING, BUZZ_BLE_STATE_DISCOVERABLE);
    CHECK_EQ_INT(buzz_ble_policy_set_mode(&p, BUZZ_BLE_MODE_ON_DEMAND),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(p.state, BUZZ_BLE_STATE_DISCOVERABLE);
    step(&p, BUZZ_BLE_POLICY_EVT_CONNECTED, BUZZ_BLE_STATE_CONNECTED);
    CHECK_EQ_INT(buzz_ble_policy_set_mode(&p, BUZZ_BLE_MODE_ALWAYS_ON),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(p.state, BUZZ_BLE_STATE_CONNECTED);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_IDLE_EXPIRED, BUZZ_BLE_STATE_CONNECTED),
                 BUZZ_BLE_POLICY_ACTION_DISCONNECT);
}

static void test_invalid_mode_falls_back_and_is_rejected(void)
{
    buzz_ble_policy_t p;
    CHECK(!buzz_ble_policy_mode_valid(2u));
    CHECK(buzz_ble_policy_mode_valid(0u));
    CHECK(buzz_ble_policy_mode_valid(1u));
    CHECK_EQ_INT(buzz_ble_policy_init(&p, (buzz_ble_mode_t)9),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(p.mode, BUZZ_BLE_MODE_ON_DEMAND);
    CHECK_EQ_INT(buzz_ble_policy_set_mode(&p, (buzz_ble_mode_t)9),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(p.mode, BUZZ_BLE_MODE_ON_DEMAND);
}

static void test_stale_completion_events_do_not_wake_off_state(void)
{
    buzz_ble_policy_t p;
    buzz_ble_policy_init(&p, BUZZ_BLE_MODE_ON_DEMAND);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_ADVERTISING, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_DISCONNECTED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(step(&p, BUZZ_BLE_POLICY_EVT_STOPPED, BUZZ_BLE_STATE_OFF),
                 BUZZ_BLE_POLICY_ACTION_NONE);
    CHECK_EQ_INT(buzz_ble_policy_handle(NULL, BUZZ_BLE_POLICY_EVT_REQUEST_ON),
                 BUZZ_BLE_POLICY_ACTION_NONE);
}

int main(void)
{
    RUN_TEST(test_on_demand_boot_and_window_expiry);
    RUN_TEST(test_connection_cancels_window_and_idle_stops);
    RUN_TEST(test_disconnect_opens_bounded_reconnect_window);
    RUN_TEST(test_manual_off_is_idempotent);
    RUN_TEST(test_start_failure_and_retry);
    RUN_TEST(test_stop_failure_can_be_retried);
    RUN_TEST(test_always_on_boot_timeout_and_idle_disconnect);
    RUN_TEST(test_mode_switch_starts_only_from_off_or_error);
    RUN_TEST(test_invalid_mode_falls_back_and_is_rejected);
    RUN_TEST(test_stale_completion_events_do_not_wake_off_state);
    return test_report();
}
