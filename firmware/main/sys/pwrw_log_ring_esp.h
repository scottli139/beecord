// W2 ESP 日志环适配（仅 2.16 构建，BEECORD_HAS_PWR_WIDGET）：PSRAM 缓冲 + esp_log vprintf 包装钩子。
// 只包装转发原 vprintf，不改变串口输出内容与日志级别；ISR 上下文跳过入环仅计数；分配失败自动降级。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BEECORD_LOG_RING_SIZE
#define BEECORD_LOG_RING_SIZE 65536u
#endif

typedef struct {
    bool enabled;
    uint32_t capacity_bytes;
    uint64_t begin_seq;         // 快照时刻冻结区间起点（逻辑序号）
    uint64_t end_seq;           // 快照时刻冻结区间终点（逻辑序号）
    uint32_t used_bytes;        // 快照时刻环内保留字节数
    uint64_t dropped_bytes;     // 快照时刻累计被覆盖丢弃字节数
    uint32_t isr_skipped_count; // 快照时刻 ISR 跳过次数
} pwrw_log_ring_esp_snap_t;

// 开机早期调用一次（幂等）：分配 PSRAM 环缓冲并安装 vprintf 钩子。失败仅降级不影响启动。
void pwrw_log_ring_esp_init_early(void);

// 在短临界区内冻结当前可用区间并读取快照时刻计数，供 runtime_logs.txt 与 manifest 一致性使用。
void pwrw_log_ring_esp_snapshot_begin(pwrw_log_ring_esp_snap_t *out);

// 从冻结区间 [span_begin, span_end) 的 offset_seq 处短临界区拷最多 want 字节（建议 want <= 4096）。
// 返回实际拷贝字节数；out_first_seq 为 dst[0] 的逻辑序号；out_missing_bytes 为因并发覆盖/越界缺失的字节数。
size_t pwrw_log_ring_esp_copy_chunk(uint64_t span_begin, uint64_t span_end, uint64_t offset_seq,
                                    size_t want, uint64_t *out_first_seq,
                                    size_t *out_missing_bytes, uint8_t *dst);

#ifdef __cplusplus
}
#endif
