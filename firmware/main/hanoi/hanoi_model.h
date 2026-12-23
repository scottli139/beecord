// 汉诺塔纯模型（仅 2.16 桌面小组件候选功能使用；硬件无关、无 LVGL／ESP 依赖、零动态分配）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HANOI_PEGS 3u
#define HANOI_MAX_DISKS 6u
#define HANOI_MODEL_MIN_DISKS 1u
#define HANOI_MODEL_MAX_DISKS 6u
#define HANOI_UI_MIN_DISKS 3u
#define HANOI_UI_MAX_DISKS 6u
#define HANOI_HISTORY_CAP 128u

typedef struct {
    uint8_t n;                              // 当前层数（模型支持 1..6，UI 提供 3..6）
    uint8_t peg_h[HANOI_PEGS];              // 各柱当前盘数
    uint8_t pegs[HANOI_PEGS][HANOI_MAX_DISKS]; // 每柱按“底→顶”存盘编号（1 最小，n 最大）
    uint8_t history[HANOI_HISTORY_CAP];     // 合法移动编码 from*3+to 的环形缓冲
    uint8_t hist_head;                      // 下一次写入下标（0..127）
    uint8_t hist_count;                     // 当前可撤销记录数（0..128）
    uint32_t moves;                         // 净移动步数（合法落子 +1、撤销 -1 下限 0）
} hanoi_model_t;

typedef enum {
    HANOI_MOVE_OK = 0,
    HANOI_MOVE_SAME,   // from == to（零改写）
    HANOI_MOVE_OOB,    // 柱下标越界或空指针（零改写）
    HANOI_MOVE_EMPTY,  // 源柱为空（零改写）
    HANOI_MOVE_ORDER,  // 大盘压小盘拦截（零改写）
} hanoi_move_result_t;

bool hanoi_init(hanoi_model_t *h, uint8_t n);
void hanoi_reset(hanoi_model_t *h);
uint32_t hanoi_min_moves(uint8_t n);
bool hanoi_is_won(const hanoi_model_t *h);
bool hanoi_can_change_level(const hanoi_model_t *h);
hanoi_move_result_t hanoi_try_move(hanoi_model_t *h, uint8_t from, uint8_t to);
bool hanoi_undo(hanoi_model_t *h);

static inline uint8_t hanoi_disk_at(const hanoi_model_t *h, uint8_t peg, uint8_t idx)
{
    if (h == NULL || peg >= HANOI_PEGS || idx >= h->peg_h[peg]) {
        return 0u;
    }
    return h->pegs[peg][idx];
}

#ifdef __cplusplus
}
#endif
