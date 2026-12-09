// Beecord BLE 基础设施：设备身份、可重复的 NimBLE/host/controller 生命周期、
// BCD-XXXX 广播、连接/断开/MTU/订阅事件与状态查询。
//
// 线程模型：buzz_ble_init 在 app_main 上下文调用一次，只派生设备身份；start/stop
// 由 buzz 服务任务串行调用。GAP 回调在 NimBLE host 任务执行，只推事件队列；
// stop 会等待 host 停止并 deinit 控制器，调用方不得是 NimBLE host 任务。
// 状态查询接口供 UI/REPL 只读，无锁（单连接 + 事件内更新）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 未连接时 buzz_ble_conn_handle() 的返回值。
#define BUZZ_BLE_CONN_HANDLE_NONE 0xffffu

// 派生设备名和 BT MAC 字符串，不启动射频。仅在 app_main 上下文调用一次。
esp_err_t buzz_ble_init(void);

// 启动 NimBLE、注册 GATT 并启动 host；on_sync 后异步开始广播。
// 每次 start 成功后必须经 stop 才能再次 start；失败会尽力回收已初始化资源。
esp_err_t buzz_ble_start(void);

// 停止广播/连接、host、NimBLE 与控制器。可在部分启动或上次停止失败后重试。
// 同步阻塞，只能在非 NimBLE host 任务上下文调用。
esp_err_t buzz_ble_stop(void);

// 协议栈或 host 仍占用资源时为 true；OFF 的判定应结合策略状态使用。
bool buzz_ble_is_running(void);

// 设备名字符串（如 "BCD-A12B"），指向内部静态缓冲，永不为 NULL。
const char *buzz_ble_device_name(void);

// 完整 BT MAC 的 12 位大写 hex；BLE 初始化成功后可用。
const char *buzz_ble_device_id(void);

// 当前是否有中心设备连接。
bool buzz_ble_is_connected(void);

// 当前连接句柄；未连接返回 BUZZ_BLE_CONN_HANDLE_NONE。
uint16_t buzz_ble_conn_handle(void);

// 当前协商后 ATT MTU；未连接或未协商返回 BLE 默认值 23。
uint16_t buzz_ble_mtu(void);

// 连接代次：连接、断开、复位及射频启停时单调变化；用于识别句柄被重用的跨连接请求。
uint32_t buzz_ble_conn_generation(void);

// Event Notify 特征是否被中心设备订阅。
bool buzz_ble_notify_subscribed(void);

// ---------- 事件订阅（M4.3：buzz_cmds 订阅连接生命周期事件） ----------

typedef enum {
    BUZZ_BLE_EVT_CONNECT = 0, // 已连接（状态变量已更新，可安全查询句柄/MTU 初值）
    BUZZ_BLE_EVT_DISCONNECT,  // 已断开（查询接口已回落默认值）
    BUZZ_BLE_EVT_MTU,         // ATT MTU 协商完成（新值经 buzz_ble_mtu() 查询）
    BUZZ_BLE_EVT_SUBSCRIBE,   // Notify 订阅态变化（新态经 buzz_ble_notify_subscribed() 查询）
    BUZZ_BLE_EVT_ADVERTISING, // 广播已成功启动，可进入可发现窗口
    BUZZ_BLE_EVT_ERROR,       // host reset 或广播启动失败，由策略层转入可重试错误态
} buzz_ble_evt_t;

// 事件回调：在 NimBLE host 任务上下文同步执行（GAP 事件内）。
// 回调内禁止做文件 I/O、禁止调用 buzz_server 任何 API——只许快速置标志/
// 推队列；状态值用上方查询接口读取。仅支持单一订阅方（buzz_cmds）。
typedef void (*buzz_ble_evt_cb_t)(buzz_ble_evt_t evt, void *ctx);

// 注册事件回调（NULL 清除）；重复调用覆盖。可在 host 任务运行前/后调用。
void buzz_ble_set_evt_cb(buzz_ble_evt_cb_t cb, void *ctx);

#ifdef __cplusplus
}
#endif
