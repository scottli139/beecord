// W2 PSRAM 日志环纯核心宿主测试（issue #35）：不变式、回绕、超长写、冻结区间拷贝与并发覆盖守恒。
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../main/sys/pwrw_log_ring.h"
#include "test.h"

static uint8_t seq_byte(uint64_t seq)
{
    return (uint8_t)((seq * 2654435761ULL + (seq >> 7)) >> 24);
}

static uint32_t s_rng = 0x12345678u;

static uint32_t rng_next(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

static void make_seq_bytes(uint64_t start_seq, uint8_t *dst, size_t n)
{
    for (size_t i = 0u; i < n; ++i) {
        dst[i] = seq_byte(start_seq + (uint64_t)i);
    }
}

static void test_null_and_zero_cap_safe(void)
{
    pwrw_log_ring_t r;
    pwrw_log_ring_init(&r, NULL, 128u);
    uint8_t buf[32];
    CHECK_EQ_INT(pwrw_log_ring_write(&r, buf, sizeof(buf)), 0u);
    uint64_t b = 99u, e = 99u;
    size_t used = 99u;
    pwrw_log_ring_get_range(&r, &b, &e, &used);
    CHECK_EQ_INT(b, 0u);
    CHECK_EQ_INT(e, 0u);
    CHECK_EQ_INT(used, 0u);
    uint64_t first = 1u;
    size_t miss = 99u;
    CHECK_EQ_INT(pwrw_log_ring_copy_span(&r, 0u, 10u, 0u, 10u, &first, &miss, buf), 0u);
    CHECK_EQ_INT(miss, 0u);

    pwrw_log_ring_init(&r, buf, 0u);
    CHECK_EQ_INT(pwrw_log_ring_write(&r, buf, 4u), 0u);
    pwrw_log_ring_init(NULL, buf, sizeof(buf));
    pwrw_log_ring_get_range(NULL, &b, &e, &used);
    CHECK_EQ_INT(used, 0u);
    CHECK_EQ_INT(pwrw_log_ring_write(NULL, buf, 4u), 0u);
}

static void test_random_wrap_invariants_and_content(void)
{
    enum { CAP = 128 };
    uint8_t storage[CAP];
    pwrw_log_ring_t r;
    pwrw_log_ring_init(&r, storage, CAP);

    uint64_t total_written = 0u;
    for (int step = 0; step < 3000; ++step) {
        const size_t n = (step % 7 == 0) ? (size_t)(CAP + (rng_next() % 50u)) : (size_t)(1u + rng_next() % 45u);
        uint8_t tmp[256];
        CHECK(n <= sizeof(tmp));
        make_seq_bytes(total_written, tmp, n);
        CHECK_EQ_INT(pwrw_log_ring_write(&r, tmp, n), n);
        total_written += n;

        uint64_t begin_seq = 0u, end_seq = 0u;
        size_t used = 0u;
        pwrw_log_ring_get_range(&r, &begin_seq, &end_seq, &used);
        const uint64_t exp_used = total_written < CAP ? total_written : CAP;
        CHECK_EQ_INT(used, exp_used);
        CHECK_EQ_INT(end_seq, total_written);
        CHECK_EQ_INT(begin_seq, total_written - exp_used);
        CHECK_EQ_INT(r.dropped_bytes + used, r.next_seq);
        CHECK_EQ_INT(r.next_seq, total_written);
        CHECK(r.dropped_bytes == total_written - exp_used);

        // 每次随机抽 4 个窗口核对物理字节与 seq_byte(seq) 完全一致
        for (int k = 0; k < 4; ++k) {
            const uint64_t off = begin_seq + (used > 0u ? rng_next() % used : 0u);
            const size_t want = 1u + rng_next() % 37u;
            uint64_t first_seq = 0u;
            size_t missing = 0u;
            uint8_t out[64];
            memset(out, 0xEE, sizeof(out));
            const size_t got = pwrw_log_ring_copy_span(&r, begin_seq, end_seq, off, want,
                                                       &first_seq, &missing, out);
            const uint64_t t1 = (off + want) < end_seq ? (off + want) : end_seq;
            const size_t exp_copied = t1 > off ? (size_t)(t1 - off) : 0u;
            CHECK_EQ_INT(got, exp_copied);
            CHECK_EQ_INT(missing, 0u);
            if (got > 0u) {
                CHECK_EQ_INT(first_seq, off);
            }
            for (size_t i = 0u; i < got; ++i) {
                if (out[i] != seq_byte(off + (uint64_t)i)) {
                    CHECK(out[i] == seq_byte(off + (uint64_t)i));
                    break;
                }
            }
        }
    }
}

static void test_copy_span_clipping_and_concurrent_overwrite_conservation(void)
{
    enum { CAP = 64 };
    uint8_t storage[CAP];
    pwrw_log_ring_t r;
    pwrw_log_ring_init(&r, storage, CAP);

    uint8_t init_data[40];
    make_seq_bytes(0u, init_data, sizeof(init_data));
    pwrw_log_ring_write(&r, init_data, sizeof(init_data));

    // 冻结区间 [10, 30)
    const uint64_t span_b = 10u, span_e = 30u;

    // 目标 [offset_seq, offset_seq+want) 与冻结区间 [span_begin, span_end) 求交：
    // [2,7) 与 [10,30) 交集为空（长度 0）-> copied=0, missing=0（missing 只计交集内因覆盖丢失的字节）
    uint64_t first_seq = 123u;
    size_t missing = 0u;
    uint8_t out[64];
    size_t got = pwrw_log_ring_copy_span(&r, span_b, span_e, 2u, 5u, &first_seq, &missing, out);
    CHECK_EQ_INT(got, 0u);
    CHECK_EQ_INT(first_seq, 0u);
    CHECK_EQ_INT(missing, 0u);
    // [2,17) 与 [10,30) 交集 [10,17)（长度 7），环内均仍在 -> copied=7, missing=0
    got = pwrw_log_ring_copy_span(&r, span_b, span_e, 2u, 15u, &first_seq, &missing, out);
    CHECK_EQ_INT(got, 7u);
    CHECK_EQ_INT(first_seq, 10u);
    CHECK_EQ_INT(missing, 0u);

    // 区间长度守恒：构造大量并发写入迫使未读字节被覆盖
    pwrw_log_ring_init(&r, storage, CAP);
    make_seq_bytes(0u, init_data, 40u);
    pwrw_log_ring_write(&r, init_data, 40u);
    uint64_t frozen_b, frozen_e;
    pwrw_log_ring_get_range(&r, &frozen_b, &frozen_e, NULL);

    uint64_t expected_off = frozen_b;
    size_t total_copied = 0u, total_missing = 0u;
    for (int step = 0; step < 30 && expected_off < frozen_e; ++step) {
        // 每次拷贝前随机写入 0..18 字节制造覆盖
        const size_t w = rng_next() % 19u;
        uint8_t wbuf[24];
        uint64_t live_b, live_e;
        pwrw_log_ring_get_range(&r, &live_b, &live_e, NULL);
        make_seq_bytes(live_e, wbuf, w);
        pwrw_log_ring_write(&r, wbuf, w);
        pwrw_log_ring_get_range(&r, &live_b, &live_e, NULL);

        const size_t want = 5u;
        const uint64_t t0 = expected_off > frozen_b ? expected_off : frozen_b;
        const uint64_t t1 = (expected_off + want) < frozen_e ? (expected_off + want) : frozen_e;
        const uint64_t exp_c0 = t0 > live_b ? t0 : live_b;
        const uint64_t exp_c1 = t1 < live_e ? t1 : live_e;
        const size_t exp_copied = exp_c1 > exp_c0 ? (size_t)(exp_c1 - exp_c0) : 0u;
        const size_t exp_missing = (size_t)(t1 - t0) - exp_copied;

        size_t miss = 0u;
        uint64_t fs = 0u;
        const size_t n = pwrw_log_ring_copy_span(&r, frozen_b, frozen_e, expected_off, want,
                                                 &fs, &miss, out);
        CHECK_EQ_INT(n, exp_copied);
        CHECK_EQ_INT(miss, exp_missing);
        CHECK_EQ_INT(n + miss, t1 - t0);
        if (n > 0u) {
            CHECK_EQ_INT(fs, exp_c0);
            for (size_t i = 0u; i < n; ++i) {
                CHECK_EQ_INT(out[i], seq_byte(fs + i));
            }
        }
        total_copied += n;
        total_missing += miss;
        expected_off = t1;
    }
    CHECK_EQ_INT(total_copied + total_missing, (size_t)(frozen_e - frozen_b));
}

static void test_uptime_parser_and_cross_buffer_line(void)
{
    uint32_t ms = 0u;
    CHECK(pwrw_log_ring_find_first_uptime_ms((const uint8_t *)"I (123) tag: hello\n", 18u, &ms));
    CHECK_EQ_INT(ms, 123u);

    const char *s2 = "garbage\nfoo(bar(789))\nE (0) a: x\nI (456) b: y\n";
    CHECK(pwrw_log_ring_find_first_uptime_ms((const uint8_t *)s2, strlen(s2), &ms));
    CHECK_EQ_INT(ms, 0u);

    const char *s3 = "I (99999999999999999) big: overflow\nW(88) tight\n";
    CHECK(pwrw_log_ring_find_first_uptime_ms((const uint8_t *)s3, strlen(s3), &ms));
    CHECK_EQ_INT(ms, 88u);

    const char *s4 = "plain line without stamp (xyz)\n";
    CHECK(!pwrw_log_ring_find_first_uptime_ms((const uint8_t *)s4, strlen(s4), &ms));
    CHECK(!pwrw_log_ring_find_first_uptime_ms(NULL, 10u, &ms));
}

int main(void)
{
    RUN_TEST(test_null_and_zero_cap_safe);
    RUN_TEST(test_random_wrap_invariants_and_content);
    RUN_TEST(test_copy_span_clipping_and_concurrent_overwrite_conservation);
    RUN_TEST(test_uptime_parser_and_cross_buffer_line);
    return test_report();
}
