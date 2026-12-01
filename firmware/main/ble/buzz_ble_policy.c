#include "buzz_ble_policy.h"

#include <stddef.h>

bool buzz_ble_policy_mode_valid(uint8_t mode)
{
    return mode == (uint8_t)BUZZ_BLE_MODE_ON_DEMAND ||
           mode == (uint8_t)BUZZ_BLE_MODE_ALWAYS_ON;
}

buzz_ble_policy_action_t buzz_ble_policy_init(buzz_ble_policy_t *policy, buzz_ble_mode_t mode)
{
    if (policy == NULL) {
        return BUZZ_BLE_POLICY_ACTION_NONE;
    }
    policy->mode = buzz_ble_policy_mode_valid((uint8_t)mode) ? mode : BUZZ_BLE_MODE_ON_DEMAND;
    if (policy->mode == BUZZ_BLE_MODE_ALWAYS_ON) {
        policy->state = BUZZ_BLE_STATE_STARTING;
        return BUZZ_BLE_POLICY_ACTION_START_RADIO;
    }
    policy->state = BUZZ_BLE_STATE_OFF;
    return BUZZ_BLE_POLICY_ACTION_NONE;
}

buzz_ble_policy_action_t buzz_ble_policy_handle(buzz_ble_policy_t *policy,
                                                buzz_ble_policy_evt_t event)
{
    if (policy == NULL) {
        return BUZZ_BLE_POLICY_ACTION_NONE;
    }

    switch (event) {
    case BUZZ_BLE_POLICY_EVT_REQUEST_ON:
        if (policy->state == BUZZ_BLE_STATE_OFF || policy->state == BUZZ_BLE_STATE_ERROR) {
            policy->state = BUZZ_BLE_STATE_STARTING;
            return BUZZ_BLE_POLICY_ACTION_START_RADIO;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_REQUEST_OFF:
        if (policy->state != BUZZ_BLE_STATE_OFF && policy->state != BUZZ_BLE_STATE_STOPPING) {
            policy->state = BUZZ_BLE_STATE_STOPPING;
            return BUZZ_BLE_POLICY_ACTION_STOP_RADIO;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_ADVERTISING:
        if (policy->state == BUZZ_BLE_STATE_STARTING) {
            policy->state = BUZZ_BLE_STATE_DISCOVERABLE;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_CONNECTED:
        if (policy->state == BUZZ_BLE_STATE_STARTING ||
            policy->state == BUZZ_BLE_STATE_DISCOVERABLE ||
            policy->state == BUZZ_BLE_STATE_CONNECTED) {
            policy->state = BUZZ_BLE_STATE_CONNECTED;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_DISCONNECTED:
        if (policy->state == BUZZ_BLE_STATE_CONNECTED) {
            policy->state = BUZZ_BLE_STATE_DISCOVERABLE;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED:
        if (policy->mode == BUZZ_BLE_MODE_ON_DEMAND &&
            policy->state == BUZZ_BLE_STATE_DISCOVERABLE) {
            policy->state = BUZZ_BLE_STATE_STOPPING;
            return BUZZ_BLE_POLICY_ACTION_STOP_RADIO;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_IDLE_EXPIRED:
        if (policy->state == BUZZ_BLE_STATE_CONNECTED) {
            if (policy->mode == BUZZ_BLE_MODE_ON_DEMAND) {
                policy->state = BUZZ_BLE_STATE_STOPPING;
                return BUZZ_BLE_POLICY_ACTION_STOP_RADIO;
            }
            return BUZZ_BLE_POLICY_ACTION_DISCONNECT;
        }
        break;

    case BUZZ_BLE_POLICY_EVT_START_FAILED:
    case BUZZ_BLE_POLICY_EVT_STOP_FAILED:
        policy->state = BUZZ_BLE_STATE_ERROR;
        break;

    case BUZZ_BLE_POLICY_EVT_STOPPED:
        if (policy->state == BUZZ_BLE_STATE_STOPPING ||
            policy->state == BUZZ_BLE_STATE_ERROR) {
            policy->state = BUZZ_BLE_STATE_OFF;
        }
        break;

    default:
        break;
    }
    return BUZZ_BLE_POLICY_ACTION_NONE;
}

buzz_ble_policy_action_t buzz_ble_policy_set_mode(buzz_ble_policy_t *policy,
                                                  buzz_ble_mode_t mode)
{
    if (policy == NULL || !buzz_ble_policy_mode_valid((uint8_t)mode)) {
        return BUZZ_BLE_POLICY_ACTION_NONE;
    }
    policy->mode = mode;
    if (mode == BUZZ_BLE_MODE_ALWAYS_ON &&
        (policy->state == BUZZ_BLE_STATE_OFF || policy->state == BUZZ_BLE_STATE_ERROR)) {
        policy->state = BUZZ_BLE_STATE_STARTING;
        return BUZZ_BLE_POLICY_ACTION_START_RADIO;
    }
    return BUZZ_BLE_POLICY_ACTION_NONE;
}
