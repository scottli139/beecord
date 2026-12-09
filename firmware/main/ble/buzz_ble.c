// Beecord BLE 基础设施（M4.1）实现：NimBLE 端口初始化、广播、GAP 事件。
//
// 广播布局（BUZZLINK.md §2.2，31B 限制）：
//   AD  = flags(general discoverable) + complete UUID128 list（BuzzLink Service）
//   ScanRsp = Complete Local Name（BCD-XXXX）
// 连接建立后请求连接参数更新（interval 15~30ms、latency 0、supervision 2s），
// 优先 PHY 设为 2M（BUZZLINK.md §2.1）；均按建议值，对端可覆盖。
#include "buzz_ble.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "buzz_gatt.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_hs_id.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "buzz_ble";

// 设备名 "BCD-XXXX"：前缀 + MAC 末 2 字节大写 hex + NUL。
#define DEVICE_NAME_FMT "BCD-%02X%02X"
static char s_device_name[sizeof("BCD-FFFF")];
static char s_device_id[13];

// 建议连接参数（BUZZLINK.md §2.1）；对端可拒绝/覆盖，不阻塞验收。
// M4.4 实测：7.5ms 被 macOS 拒绝（维持 15ms），11.25ms 为 Apple 实际下限。
#define CONN_ITVL_MIN_1_25MS 9u  // 11.25 ms
#define CONN_ITVL_MAX_1_25MS 12u // 15 ms
#define CONN_LATENCY 0u
#define CONN_SUPERVISION_TIMEOUT_10MS 200u // 2 s

static uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
static uint16_t s_conn_handle = BUZZ_BLE_CONN_HANDLE_NONE;
static uint16_t s_att_mtu = BLE_ATT_MTU_DFLT; // 23：BLE 默认值
static atomic_uint s_conn_generation;
static bool s_notify_subscribed;
static buzz_ble_evt_cb_t s_evt_cb; // 单一订阅方（buzz_cmds）
static void *s_evt_cb_ctx;
static bool s_identity_ready;
static bool s_stack_ready;
static bool s_host_active;
static bool s_stopping;

static int buzz_ble_gap_event(struct ble_gap_event *event, void *arg);

// 事件通知（状态变量更新后调用；回调在 host 任务上下文执行）
static void buzz_ble_emit(buzz_ble_evt_t evt)
{
    if (!s_stopping && s_host_active && s_evt_cb != NULL) {
        s_evt_cb(evt, s_evt_cb_ctx);
    }
}

static void reset_link_state(void)
{
    s_conn_handle = BUZZ_BLE_CONN_HANDLE_NONE;
    s_att_mtu = BLE_ATT_MTU_DFLT;
    s_notify_subscribed = false;
    atomic_fetch_add_explicit(&s_conn_generation, 1u, memory_order_release);
}

// 启动可连接非定向广播；ble_gap_adv_start 注册的 gap event 回调即下方
// buzz_ble_gap_event（sync 回调与连接事件上下文均可安全调用，同 bleprph 模式）。
static int start_advertising(void)
{
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params adv_params;
    int rc;

    // AD：flags + complete UUID128 list（2+16=18B，加 flags 3B 共 21B ≤ 31B）。
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &buzz_gatt_svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv data set failed rc=%d", rc);
        return rc;
    }

    // Scan response：Complete Local Name（"BCD-XXXX" 8 字符，2+8=10B ≤ 31B）。
    memset(&fields, 0, sizeof(fields));
    fields.name = (const uint8_t *)s_device_name;
    fields.name_len = strlen(s_device_name);
    fields.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "scan rsp data set failed rc=%d", rc);
        return rc;
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &adv_params,
                           buzz_ble_gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv start failed rc=%d", rc);
        return rc;
    }
    ESP_LOGI(TAG, "advertising started, name=%s", s_device_name);
    return 0;
}

static void advertise_and_emit(void)
{
    if (s_stopping || !s_host_active) {
        return;
    }
    const int rc = start_advertising();
    buzz_ble_emit(rc == 0 ? BUZZ_BLE_EVT_ADVERTISING : BUZZ_BLE_EVT_ERROR);
}

// GAP 事件入口（ble_gap_adv_start 注册）。
static int buzz_ble_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;
    int rc;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status != 0) {
            ESP_LOGI(TAG, "connection failed status=%d, re-advertise", event->connect.status);
            reset_link_state();
            advertise_and_emit();
            break;
        }
        s_conn_handle = event->connect.conn_handle;
        s_att_mtu = BLE_ATT_MTU_DFLT;
        s_notify_subscribed = false;
        atomic_fetch_add_explicit(&s_conn_generation, 1u, memory_order_release);
        if (ble_gap_conn_find(s_conn_handle, &desc) == 0) {
            ESP_LOGI(TAG,
                     "connected handle=%" PRIu16 " peer=%02X:%02X:%02X:%02X:%02X:%02X "
                     "itvl=%.1fms latency=%u",
                     s_conn_handle, (unsigned)desc.peer_id_addr.val[5],
                     (unsigned)desc.peer_id_addr.val[4], (unsigned)desc.peer_id_addr.val[3],
                     (unsigned)desc.peer_id_addr.val[2], (unsigned)desc.peer_id_addr.val[1],
                     (unsigned)desc.peer_id_addr.val[0], desc.conn_itvl * 1.25,
                     (unsigned)desc.conn_latency);
        } else {
            ESP_LOGI(TAG, "connected handle=%" PRIu16, s_conn_handle);
        }
        uint8_t phy_tx = 0;
        uint8_t phy_rx = 0;
        if (ble_gap_read_le_phy(s_conn_handle, &phy_tx, &phy_rx) == 0) {
            ESP_LOGI(TAG, "conn phy tx=%u rx=%u (2=2M)", (unsigned)phy_tx,
                     (unsigned)phy_rx);
        }

        // 建议连接参数（BUZZLINK.md §2.1）；对端可拒绝/覆盖，不阻塞验收。
        const struct ble_gap_upd_params upd = {
            .itvl_min = CONN_ITVL_MIN_1_25MS,
            .itvl_max = CONN_ITVL_MAX_1_25MS,
            .latency = CONN_LATENCY,
            .supervision_timeout = CONN_SUPERVISION_TIMEOUT_10MS,
        };
        rc = ble_gap_update_params(s_conn_handle, &upd);
        if (rc != 0) {
            ESP_LOGI(TAG, "conn param update request rc=%d (peer may override)", rc);
        }

        // DLE（吞吐关键）：协商 LL PDU 至规范上限 251B/2120µs，否则大 notify
        // 按默认 27B 碎片切分，空口效率掉一个数量级。
        rc = ble_gap_set_data_len(s_conn_handle, 251, 2120);
        if (rc != 0) {
            ESP_LOGI(TAG, "set data len rc=%d (controller may reject)", rc);
        }
        buzz_ble_emit(BUZZ_BLE_EVT_CONNECT);
        break;
    }

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected handle=%" PRIu16 " reason=%u", s_conn_handle,
                 (unsigned)event->disconnect.reason);
        reset_link_state();
        advertise_and_emit();
        buzz_ble_emit(BUZZ_BLE_EVT_DISCONNECT);
        break;

    case BLE_GAP_EVENT_MTU:
        s_att_mtu = event->mtu.value;
        ESP_LOGI(TAG, "MTU updated handle=%" PRIu16 " mtu=%" PRIu16, event->mtu.conn_handle,
                 event->mtu.value);
        buzz_ble_emit(BUZZ_BLE_EVT_MTU);
        break;

    case BLE_GAP_EVENT_DATA_LEN_CHG:
        ESP_LOGI(TAG, "data len changed tx=%u/%uus rx=%u/%uus",
                 event->data_len_chg.max_tx_octets, event->data_len_chg.max_tx_time,
                 event->data_len_chg.max_rx_octets, event->data_len_chg.max_rx_time);
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == buzz_gatt_event_notify_handle()) {
            s_notify_subscribed = event->subscribe.cur_notify != 0;
            ESP_LOGI(TAG,
                     "SUBSCRIBE handle=%" PRIu16 " notify cur=%" PRIu16 " prev=%" PRIu16,
                     event->subscribe.attr_handle, event->subscribe.cur_notify,
                     event->subscribe.prev_notify);
            buzz_ble_emit(BUZZ_BLE_EVT_SUBSCRIBE);
        }
        break;

    default:
        break;
    }
    return 0;
}

static void on_reset(int reason)
{
    ESP_LOGI(TAG, "host reset reason=%d", reason);
    reset_link_state();
    buzz_ble_emit(BUZZ_BLE_EVT_ERROR);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ensure addr failed rc=%d", rc);
        buzz_ble_emit(BUZZ_BLE_EVT_ERROR);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "infer addr type failed rc=%d", rc);
        buzz_ble_emit(BUZZ_BLE_EVT_ERROR);
        return;
    }

    // 优先 2M PHY（BUZZLINK.md §2.1）；官方 API 拼写即 prefered。
    rc = ble_gap_set_prefered_default_le_phy(BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK);
    if (rc != 0) {
        ESP_LOGE(TAG, "set preferred default PHY rc=%d", rc);
    }

    advertise_and_emit();
}

static void host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "BLE host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t buzz_ble_init(void)
{
    uint8_t mac[6];
    s_identity_ready = false;
    ESP_RETURN_ON_ERROR(esp_read_mac(mac, ESP_MAC_BT), TAG, "read BT MAC failed");
    snprintf(s_device_name, sizeof(s_device_name), DEVICE_NAME_FMT, (unsigned)mac[4],
             (unsigned)mac[5]);
    snprintf(s_device_id, sizeof(s_device_id), "%02X%02X%02X%02X%02X%02X",
             (unsigned)mac[0], (unsigned)mac[1], (unsigned)mac[2],
             (unsigned)mac[3], (unsigned)mac[4], (unsigned)mac[5]);
    s_identity_ready = true;
    ESP_LOGI(TAG, "BLE identity ready, device=%s", s_device_name);
    return ESP_OK;
}

esp_err_t buzz_ble_start(void)
{
    ESP_RETURN_ON_FALSE(s_identity_ready, ESP_ERR_INVALID_STATE, TAG, "BLE identity unavailable");
    ESP_RETURN_ON_FALSE(!buzz_ble_is_running(), ESP_ERR_INVALID_STATE, TAG,
                        "BLE stack still running");
    reset_link_state();
    s_stopping = false;
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "nimble_port_init failed");
    s_stack_ready = true;

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;

    esp_err_t ret = buzz_gatt_register();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "gatt register failed");
        (void)buzz_ble_stop();
        return ret;
    }

    const int rc = ble_svc_gap_device_name_set(s_device_name);
    if (rc != 0) {
        ESP_LOGE(TAG, "set gap device name rc=%d", rc);
        (void)buzz_ble_stop();
        return ESP_FAIL;
    }

    // 无配对绑定与持久化 store；CCCD 订阅态只在本轮连接 RAM 中维护。
    // host 任务优先级高于 buzz 服务，先标运行再创建，避免极快 on_sync 被误判为停止态。
    s_host_active = true;
    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "BLE host started, device=%s", s_device_name);
    return ESP_OK;
}

esp_err_t buzz_ble_stop(void)
{
    if (!buzz_ble_is_running()) {
        reset_link_state();
        return ESP_OK;
    }

    s_stopping = true;
    esp_err_t result = ESP_OK;
    if (s_host_active) {
        if (ble_gap_adv_active()) {
            const int rc = ble_gap_adv_stop();
            if (rc != 0) {
                ESP_LOGW(TAG, "adv stop before host stop rc=%d", rc);
            }
        }
        const int rc = nimble_port_stop();
        if (rc != 0) {
            ESP_LOGE(TAG, "nimble_port_stop failed rc=%d", rc);
            result = ESP_FAIL;
        } else {
            s_host_active = false;
        }
    }

    // stop 失败时 host 仍可能运行，不能绕过它直接 deinit；下次可重试 stop。
    if (!s_host_active && s_stack_ready) {
        const esp_err_t ret = nimble_port_deinit();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "nimble_port_deinit failed: %s", esp_err_to_name(ret));
            result = ret;
        } else {
            s_stack_ready = false;
        }
    }

    s_stopping = false;
    reset_link_state();
    if (result == ESP_OK) {
        ESP_LOGI(TAG, "BLE stack and controller stopped");
    }
    return result;
}

bool buzz_ble_is_running(void)
{
    return s_stack_ready || s_host_active;
}

const char *buzz_ble_device_name(void)
{
    return s_device_name;
}

const char *buzz_ble_device_id(void)
{
    return s_device_id;
}

bool buzz_ble_is_connected(void)
{
    return s_conn_handle != BUZZ_BLE_CONN_HANDLE_NONE;
}

uint16_t buzz_ble_conn_handle(void)
{
    return s_conn_handle;
}

uint16_t buzz_ble_mtu(void)
{
    return s_att_mtu;
}

uint32_t buzz_ble_conn_generation(void)
{
    return atomic_load_explicit(&s_conn_generation, memory_order_acquire);
}

bool buzz_ble_notify_subscribed(void)
{
    return s_notify_subscribed;
}

void buzz_ble_set_evt_cb(buzz_ble_evt_cb_t cb, void *ctx)
{
    s_evt_cb = cb;
    s_evt_cb_ctx = ctx;
}
