// BLE 按需开关策略：只处理状态迁移与动作输出，不依赖 NimBLE/ESP-IDF。
// 计时、下载忙判断和动作执行由调用方负责；窗口与空闲超时均以事件注入。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BUZZ_BLE_POLICY_WINDOW_S 60u
#define BUZZ_BLE_POLICY_IDLE_S 60u

typedef enum {
    BUZZ_BLE_MODE_ON_DEMAND = 0,
    BUZZ_BLE_MODE_ALWAYS_ON,
} buzz_ble_mode_t;

typedef enum {
    BUZZ_BLE_STATE_OFF = 0,
    BUZZ_BLE_STATE_STARTING,
    BUZZ_BLE_STATE_DISCOVERABLE,
    BUZZ_BLE_STATE_CONNECTED,
    BUZZ_BLE_STATE_STOPPING,
    BUZZ_BLE_STATE_ERROR,
} buzz_ble_state_t;

typedef enum {
    BUZZ_BLE_POLICY_EVT_REQUEST_ON = 0,
    BUZZ_BLE_POLICY_EVT_REQUEST_OFF,
    BUZZ_BLE_POLICY_EVT_ADVERTISING,
    BUZZ_BLE_POLICY_EVT_CONNECTED,
    BUZZ_BLE_POLICY_EVT_DISCONNECTED,
    BUZZ_BLE_POLICY_EVT_WINDOW_EXPIRED,
    BUZZ_BLE_POLICY_EVT_IDLE_EXPIRED,
    BUZZ_BLE_POLICY_EVT_START_FAILED,
    BUZZ_BLE_POLICY_EVT_STOPPED,
    BUZZ_BLE_POLICY_EVT_STOP_FAILED,
} buzz_ble_policy_evt_t;

typedef enum {
    BUZZ_BLE_POLICY_ACTION_NONE = 0,
    BUZZ_BLE_POLICY_ACTION_START_RADIO,
    BUZZ_BLE_POLICY_ACTION_STOP_RADIO,
    BUZZ_BLE_POLICY_ACTION_DISCONNECT,
} buzz_ble_policy_action_t;

typedef struct {
    buzz_ble_mode_t mode;
    buzz_ble_state_t state;
} buzz_ble_policy_t;

// 开机策略：按需回 OFF；常开回 STARTING 并请求启动射频。
buzz_ble_policy_action_t buzz_ble_policy_init(buzz_ble_policy_t *policy, buzz_ble_mode_t mode);

// 处理一次事件并返回调用方必须执行的动作；动作完成后再注入完成/失败事件。
buzz_ble_policy_action_t buzz_ble_policy_handle(buzz_ble_policy_t *policy,
                                                buzz_ble_policy_evt_t event);

// 切换持久模式。切到常开时，若当前关闭/失败则立即启动；切回按需不清断现有连接。
buzz_ble_policy_action_t buzz_ble_policy_set_mode(buzz_ble_policy_t *policy,
                                                  buzz_ble_mode_t mode);

bool buzz_ble_policy_mode_valid(uint8_t mode);

#ifdef __cplusplus
}
#endif
