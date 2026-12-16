// 会话向量回放（TESTING.md §3）：同一份 JSON 由 tools/vector2c.py 生成 C 表，
// 与 Mac 侧 XCTest 共同消费，锁定两端对协议的理解一致。
//
// tx 条目（Central→Device）：Python 独立封装的完整帧字节喂 C 解析器，
//   断言解码出的 version/type/session/channel/payload 与条目一致；
// rx 条目（Device→Central）：C 编码器按条目字段编码，
//   断言字节与 Python 独立封装的完整帧逐一相等（跨实现交叉验证）。
#include <stdint.h>
#include <string.h>

#include "buzz_proto.h"
#include "buzz_reasm.h"
#include "test.h"
#include "vectors_basic_session.h"

extern const buzz_vector_entry_t kVectorsDeleteSession[];
extern const size_t kVectorsDeleteSessionCount;
extern const buzz_vector_entry_t kVectorsFirmwareUpdateSession[];
extern const size_t kVectorsFirmwareUpdateSessionCount;
extern const buzz_vector_entry_t kVectorsMedSession[];
extern const size_t kVectorsMedSessionCount;

// 捕获最近一帧（payload 复制出来，避免视图失效）
typedef struct {
    int count;
    buzz_frame_t frame;
    uint8_t payload[BUZZ_FRAME_MAX_PAYLOAD];
} cap_t;

static void capture_cb(const buzz_frame_t *frame, void *ctx)
{
    cap_t *cap = ctx;
    cap->count++;
    cap->frame = *frame;
    memcpy(cap->payload, frame->payload, frame->length);
    cap->frame.payload = cap->payload;
}

static void check_tx_entries(const buzz_vector_entry_t entries[], size_t count, int expected)
{
    buzz_parser_t parser;
    cap_t cap = {0};
    buzz_parser_init(&parser, capture_cb, &cap);
    int tx_count = 0;
    for (size_t i = 0; i < count; i++) {
        const buzz_vector_entry_t *e = &entries[i];
        if (e->direction != BUZZ_VECTOR_DIR_TX) {
            continue;
        }
        tx_count++;
        int before = cap.count;
        CHECK_EQ_INT(buzz_parser_feed(&parser, e->frame, e->frame_len), BUZZ_OK);
        CHECK_EQ_INT(cap.count, before + 1); // 恰好交付一帧：无静默丢弃、无错帧
        CHECK_EQ_INT(cap.frame.version, BUZZ_VERSION_1);
        CHECK_EQ_INT(cap.frame.type, e->type);
        CHECK_EQ_INT(cap.frame.session, e->session);
        CHECK_EQ_INT(cap.frame.channel, e->channel);
        CHECK_EQ_INT(cap.frame.flags, e->flags); // 0x00 普通帧 / 0x01 FRAG 分片帧
        CHECK_EQ_INT(cap.frame.length, e->payload_len);
        CHECK(memcmp(cap.payload, e->payload, e->payload_len) == 0);
    }
    CHECK_EQ_INT(tx_count, expected);
}

static void test_tx_entries_decode(void)
{
    check_tx_entries(kVectorsBasicSession, kVectorsBasicSessionCount, 3);
    check_tx_entries(kVectorsDeleteSession, kVectorsDeleteSessionCount, 8);
    check_tx_entries(kVectorsFirmwareUpdateSession, kVectorsFirmwareUpdateSessionCount, 8);
    check_tx_entries(kVectorsMedSession, kVectorsMedSessionCount, 9);
}

static void check_rx_entries(const buzz_vector_entry_t entries[], size_t count, int expected)
{
    int rx_count = 0;
    for (size_t i = 0; i < count; i++) {
        const buzz_vector_entry_t *e = &entries[i];
        if (e->direction != BUZZ_VECTOR_DIR_RX) {
            continue;
        }
        rx_count++;
        uint8_t out[BUZZ_FRAME_HEADER_LEN + BUZZ_FRAME_MAX_PAYLOAD + BUZZ_FRAME_CRC_LEN];
        int n = buzz_frame_encode(out, sizeof(out), e->type, e->session, e->flags, e->channel,
                                  e->payload, (uint16_t)e->payload_len);
        CHECK_EQ_INT(n, (long)e->frame_len);
        if (n > 0) {
            CHECK(memcmp(out, e->frame, e->frame_len) == 0);
        }
    }
    CHECK_EQ_INT(rx_count, expected);
}

static void test_rx_entries_encode_match(void)
{
    check_rx_entries(kVectorsBasicSession, kVectorsBasicSessionCount, 3);
    check_rx_entries(kVectorsDeleteSession, kVectorsDeleteSessionCount, 7);
    check_rx_entries(kVectorsFirmwareUpdateSession, kVectorsFirmwareUpdateSessionCount, 8);
    check_rx_entries(kVectorsMedSession, kVectorsMedSessionCount, 13);
}

static void test_entry_count(void)
{
    CHECK_EQ_INT(kVectorsBasicSessionCount, 6);
    CHECK_EQ_INT(kVectorsDeleteSessionCount, 15);
    CHECK_EQ_INT(kVectorsFirmwareUpdateSessionCount, 16);
    CHECK_EQ_INT(kVectorsMedSessionCount, 22);
}

// 用药会话向量中的长消息（>232 B）以 FRAG 帧逐片列出；C 侧用 buzz_reasm 按
// 4096 缓冲 / 24 位位图重组，验证 22 帧还原出 14 条完整消息（tx 6 + rx 8）。
static void test_med_session_reassembles(void)
{
    static uint8_t buf[4096];
    uint8_t bitmap[3];
    buzz_reasm_t reasm;
    buzz_reasm_init(&reasm, buf, sizeof(buf), bitmap, 24u);
    int tx_msgs = 0;
    int rx_msgs = 0;
    for (size_t i = 0; i < kVectorsMedSessionCount; i++) {
        const buzz_vector_entry_t *e = &kVectorsMedSession[i];
        // 条目已含完整 payload 与 flags（分片位），直接构造帧视图喂重组器
        buzz_frame_t f = {
            .version = BUZZ_VERSION_1,
            .type = e->type,
            .session = e->session,
            .flags = e->flags,
            .channel = e->channel,
            .length = e->payload_len,
            .payload = e->payload,
        };
        const buzz_frame_t *msg = NULL;
        int rc = buzz_reasm_feed(&reasm, &f, &msg);
        CHECK_EQ_INT(rc, BUZZ_OK);
        if (msg != NULL) {
            CHECK_EQ_INT(msg->flags, 0);
            CHECK(msg->length <= 4096u);
            if (e->direction == BUZZ_VECTOR_DIR_TX) {
                tx_msgs++;
            } else {
                rx_msgs++;
            }
        }
    }
    CHECK_EQ_INT(tx_msgs, 6);
    CHECK_EQ_INT(rx_msgs, 8);
    CHECK_EQ_INT(reasm.active, 0u); // 全部消息收齐，无残留半条
}

int main(void)
{
    RUN_TEST(test_entry_count);
    RUN_TEST(test_tx_entries_decode);
    RUN_TEST(test_rx_entries_encode_match);
    RUN_TEST(test_med_session_reassembles);
    return test_report();
}
