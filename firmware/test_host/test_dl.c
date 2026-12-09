// buzz_dl 下载连接生命周期：冷 CRC 中断连/换连接不得响应或继承推流状态。
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "buzz_ble.h"
#include "buzz_dl.h"
#include "buzz_recorder.h"
#include "file_index.h"
#include "sync_marks.h"
#include "test.h"

#define TEST_FILE_ID "REC_TEST.OGG"
#define TEST_FILE_SIZE 600u
#define TEST_CRC16 0x6F3Au
#define SEND_CAP 8u

typedef enum {
    CRC_ACTION_NONE = 0,
    CRC_ACTION_DISCONNECT,
    CRC_ACTION_RECONNECT,
    CRC_ACTION_LOWER_MTU,
} crc_action_t;

static buzz_server_t g_server;
static buzz_file_io_t g_io;
static uint8_t g_data[TEST_FILE_SIZE];
static bool g_connected;
static uint16_t g_mtu;
static uint32_t g_generation;
static crc_action_t g_crc_action;
static int g_open_calls;
static int g_close_calls;
static int g_crc_calls;
static int g_send_calls;
static int g_sync_mark_calls;
static size_t g_send_lens[SEND_CAP];
static uint8_t g_send_sessions[SEND_CAP];
static int g_file_token;
static int64_t g_now_us;

static void *mock_open(void *ctx, const char *path)
{
    (void)ctx;
    g_open_calls++;
    return strcmp(path, TEST_FILE_ID) == 0 ? &g_file_token : NULL;
}

static long mock_size(void *ctx, void *fh)
{
    (void)ctx;
    return fh == &g_file_token ? (long)sizeof(g_data) : -1;
}

static long mock_read_at(void *ctx, void *fh, uint32_t off, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (fh != &g_file_token || off > sizeof(g_data) || len > sizeof(g_data) - off) {
        return -1;
    }
    memcpy(buf, g_data + off, len);
    return (long)len;
}

static void mock_close(void *ctx, void *fh)
{
    (void)ctx;
    if (fh == &g_file_token) {
        g_close_calls++;
    }
}

const buzz_file_io_t *buzz_file_index_io(void)
{
    return &g_io;
}

int buzz_file_index_crc16(const char *id, uint32_t size, uint16_t *out)
{
    if (strcmp(id, TEST_FILE_ID) != 0 || size != sizeof(g_data) || out == NULL) {
        return BUZZ_INDEX_ERR_NOT_FOUND;
    }
    g_crc_calls++;
    *out = TEST_CRC16;
    switch (g_crc_action) {
    case CRC_ACTION_DISCONNECT:
        g_connected = false;
        g_mtu = 23u;
        g_generation++;
        break;
    case CRC_ACTION_RECONNECT:
        g_generation++;
        g_connected = true;
        g_mtu = 247u;
        break;
    case CRC_ACTION_LOWER_MTU:
        g_mtu = 23u;
        break;
    case CRC_ACTION_NONE:
    default:
        break;
    }
    return BUZZ_OK;
}

bool buzz_ble_is_connected(void)
{
    return g_connected;
}

uint16_t buzz_ble_mtu(void)
{
    return g_mtu;
}

uint32_t buzz_ble_conn_generation(void)
{
    return g_generation;
}

buzz_rec_state_t buzz_recorder_state(void)
{
    return BUZZ_REC_STATE_IDLE;
}

int sync_marks_add(const char *name)
{
    if (strcmp(name, TEST_FILE_ID) == 0) {
        g_sync_mark_calls++;
    }
    return 0;
}

int64_t esp_timer_get_time(void)
{
    g_now_us += 1000;
    return g_now_us;
}

int buzz_server_send(buzz_server_t *server, uint8_t type, uint8_t session, uint16_t channel,
                     const uint8_t *payload, size_t len)
{
    (void)payload;
    if (server != &g_server || type != BUZZ_TYPE_DL_CHUNK || channel != BUZZ_CHANNEL_FILE) {
        return BUZZ_ERR_ARG;
    }
    const int index = g_send_calls;
    g_send_calls++;
    if (index < (int)SEND_CAP) {
        g_send_lens[index] = len;
        g_send_sessions[index] = session;
    }
    return g_connected ? BUZZ_OK : BUZZ_SERVER_ERR_SEND;
}

static void fixture(void)
{
    buzz_dl_cancel();
    memset(&g_server, 0, sizeof(g_server));
    memset(&g_io, 0, sizeof(g_io));
    g_io.open = mock_open;
    g_io.read_at = mock_read_at;
    g_io.size = mock_size;
    g_io.close = mock_close;
    for (size_t i = 0; i < sizeof(g_data); i++) {
        g_data[i] = (uint8_t)(i * 37u);
    }
    g_connected = true;
    g_mtu = 247u;
    g_generation = 7u;
    g_crc_action = CRC_ACTION_NONE;
    g_open_calls = 0;
    g_close_calls = 0;
    g_crc_calls = 0;
    g_send_calls = 0;
    g_sync_mark_calls = 0;
    memset(g_send_lens, 0, sizeof(g_send_lens));
    memset(g_send_sessions, 0, sizeof(g_send_sessions));
    g_now_us = 1000000;
    CHECK_EQ_INT(buzz_dl_init(&g_server), 0);
}

static int handle_request(uint8_t type, uint8_t session, uint8_t *resp, size_t resp_cap)
{
    uint8_t payload[1 + sizeof(TEST_FILE_ID) - 1];
    payload[0] = sizeof(TEST_FILE_ID) - 1u;
    memcpy(payload + 1u, TEST_FILE_ID, sizeof(TEST_FILE_ID) - 1u);
    const buzz_frame_t req = {
        .version = BUZZ_VERSION_1,
        .type = type,
        .session = session,
        .channel = BUZZ_CHANNEL_FILE,
        .length = sizeof(payload),
        .payload = payload,
    };
    int err_code = 0;
    const char *err_msg = NULL;
    return buzz_dl_handle_request(NULL, &req, resp, resp_cap, &err_code, &err_msg);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void check_successful_begin(const uint8_t *resp, int len, uint8_t session)
{
    CHECK_EQ_INT(len, 13);
    CHECK_EQ_INT(resp[0], BUZZ_STATUS_OK);
    CHECK_EQ_INT(rd16(resp + 1u), 224);
    CHECK_EQ_INT(rd32(resp + 3u), 3);
    CHECK_EQ_INT(rd32(resp + 7u), TEST_FILE_SIZE);
    CHECK_EQ_INT(rd16(resp + 11u), TEST_CRC16);
    CHECK(buzz_dl_busy());
    CHECK_EQ_INT(buzz_dl_pump(), 3);
    CHECK_EQ_INT(g_send_calls, 3);
    CHECK_EQ_INT(g_send_lens[0], 226);
    CHECK_EQ_INT(g_send_lens[1], 226);
    CHECK_EQ_INT(g_send_lens[2], 154);
    CHECK_EQ_INT(g_send_sessions[0], session);
    CHECK_EQ_INT(g_send_sessions[1], session);
    CHECK_EQ_INT(g_send_sessions[2], session);
    buzz_dl_snapshot_t snapshot;
    buzz_dl_snapshot(&snapshot);
    CHECK(snapshot.active);
    CHECK(snapshot.wait_end);
    CHECK_EQ_INT(snapshot.sent_chunks, 3);
}

static void test_normal_begin_uses_negotiated_mtu(void)
{
    fixture();
    uint8_t resp[32] = {0};
    const int len = handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp));
    check_successful_begin(resp, len, 0x31u);
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_END_REQ, 0x32u, resp, sizeof(resp)), 3);
    CHECK_EQ_INT(resp[0], BUZZ_STATUS_OK);
    CHECK_EQ_INT(rd16(resp + 1u), TEST_CRC16);
    CHECK_EQ_INT(g_sync_mark_calls, 1);
    CHECK(!buzz_dl_busy());
}

static void test_disconnect_during_crc_suppresses_response_and_resets(void)
{
    fixture();
    g_crc_action = CRC_ACTION_DISCONNECT;
    uint8_t resp[32] = {0};
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp)), 0);
    CHECK_EQ_INT(g_close_calls, 1);
    CHECK(!buzz_dl_busy());
    CHECK_EQ_INT(buzz_dl_pump(), 0);
    CHECK_EQ_INT(g_send_calls, 0);

    g_crc_action = CRC_ACTION_NONE;
    g_connected = true;
    g_mtu = 247u;
    g_generation++;
    const int len = handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x41u, resp, sizeof(resp));
    check_successful_begin(resp, len, 0x41u);
    buzz_dl_cancel();
}

static void test_reconnect_during_crc_detected_even_with_same_mtu(void)
{
    fixture();
    g_crc_action = CRC_ACTION_RECONNECT;
    uint8_t resp[32] = {0};
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp)), 0);
    CHECK_EQ_INT(g_close_calls, 1);
    CHECK(!buzz_dl_busy());
    CHECK_EQ_INT(buzz_dl_pump(), 0);
    CHECK_EQ_INT(g_send_calls, 0);
}

static void test_mtu_drop_during_crc_is_not_clamped(void)
{
    fixture();
    g_crc_action = CRC_ACTION_LOWER_MTU;
    uint8_t resp[32] = {0};
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp)), 0);
    CHECK(!buzz_dl_busy());
    CHECK_EQ_INT(buzz_dl_pump(), 0);
    CHECK_EQ_INT(g_send_calls, 0);
}

static void test_new_connection_cannot_receive_old_chunks(void)
{
    fixture();
    uint8_t resp[32] = {0};
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp)), 13);
    g_generation++;
    CHECK_EQ_INT(buzz_dl_pump(), -1);
    CHECK_EQ_INT(g_send_calls, 0);
    CHECK(!buzz_dl_busy());

    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x41u, resp, sizeof(resp)), 13);
    CHECK_EQ_INT(rd16(resp + 1u), 224);
    buzz_dl_cancel();
}

static void test_new_connection_cannot_finish_old_transfer(void)
{
    fixture();
    uint8_t resp[32] = {0};
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_BEGIN_REQ, 0x31u, resp, sizeof(resp)), 13);
    CHECK_EQ_INT(buzz_dl_pump(), 3);
    g_generation++;
    CHECK_EQ_INT(handle_request(BUZZ_TYPE_DL_END_REQ, 0x41u, resp, sizeof(resp)), 0);
    CHECK_EQ_INT(g_sync_mark_calls, 0);
    CHECK(!buzz_dl_busy());
}

int main(void)
{
    RUN_TEST(test_normal_begin_uses_negotiated_mtu);
    RUN_TEST(test_disconnect_during_crc_suppresses_response_and_resets);
    RUN_TEST(test_reconnect_during_crc_detected_even_with_same_mtu);
    RUN_TEST(test_mtu_drop_during_crc_is_not_clamped);
    RUN_TEST(test_new_connection_cannot_receive_old_chunks);
    RUN_TEST(test_new_connection_cannot_finish_old_transfer);
    return test_report();
}
