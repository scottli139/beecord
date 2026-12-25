// W2 PSRAM 运行时日志环纯核心：固定容量环形字节缓冲与冻结区间一致性拷贝（零 esp_* 依赖、无锁）。
// 锁由调用方在外层提供（临界区内只允许调用本文件函数，绝不调用日志/格式化/RTOS API）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 不变式：next_seq == used + dropped_bytes（next_seq 为累计写入总字节序号，dropped_bytes 为累计被覆盖字节数）。
// head_idx 为下一次写入的物理槽位下标（0..cap-1）。
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t head_idx;
    uint64_t next_seq;
    size_t used;
    uint64_t dropped_bytes;
} pwrw_log_ring_t;

// buf 为 NULL 或 cap 为 0 时降级为空环（后续 write 返回 0，不崩溃）。
void pwrw_log_ring_init(pwrw_log_ring_t *r, uint8_t *buf, size_t cap);

// 写入 len 字节（len >= cap 时仅最后 cap 字节保留，dropped_bytes 仍精确累计被覆盖字节数），返回写入字节数。
size_t pwrw_log_ring_write(pwrw_log_ring_t *r, const void *data, size_t len);

// 当前可用逻辑区间 [begin_seq, end_seq)：begin = next_seq - used，end = next_seq。
void pwrw_log_ring_get_range(const pwrw_log_ring_t *r, uint64_t *begin_seq,
                             uint64_t *end_seq, size_t *used_bytes);

// 在冻结区间 [span_begin, span_end) 内从 offset_seq 起最多拷 want 字节到 dst（调用方须在临界区内调用）。
// 返回实际拷贝字节数；out_first_seq 返回 dst[0] 对应的逻辑序号（copied=0 时为 0）；
// out_missing_bytes 返回目标区间中因并发覆盖或超出范围未拷到的字节数（copied + missing == 目标区间长度）。
size_t pwrw_log_ring_copy_span(const pwrw_log_ring_t *r, uint64_t span_begin, uint64_t span_end,
                               uint64_t offset_seq, size_t want, uint64_t *out_first_seq,
                               size_t *out_missing_bytes, void *dst);

// 从文本块中查找首个 IDF 风格日志时间戳（形如 "I (12345) tag: ..." 括号内毫秒十进制整数）。
// 找到返回 true 并写 out_ms，否则 false；纯只读，不修改文本、不依赖 NUL 结尾。
bool pwrw_log_ring_find_first_uptime_ms(const uint8_t *data, size_t len, uint32_t *out_ms);

#ifdef __cplusplus
}
#endif
