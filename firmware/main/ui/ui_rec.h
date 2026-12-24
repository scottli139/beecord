// 录音控制层（ui_rec.h，M5.3）。
// 全局录音热键的执行体：独立控制任务（prio 2）串行执行阻塞式 recorder API
// （start/stop 握手最长 10s，绝不能跑在 LVGL 任务上）；意图状态机 rec_intent 做幂等去重与停止冷却。
// 提示音统一由独立 beep_task（prio 1）异步播放——不在采集任务播（冲爆 mic DMA）、不占 LVGL 任务，
// 也不在控制任务里阻塞播放（避免 1s+ 提示音把停止命令拖慢到秒级引发补按重开）。
//
// 事件流：recorder 回调（采集任务上下文，非阻塞）→ 控制任务队列 → 立即转 ui_msg(REC)（LVGL 做页面/toast），
//         需要的声音提示非阻塞投给 beep_task 异步播放；开录提示音由 beep_task 播完携 token 回调控制任务再起录。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

// 初始化：创建控制任务 + 注册 recorder 事件回调。须在 ui_init 之后调用
// （依赖 UI 消息队列；事件转发在 UI 就绪前安全丢弃）。
esp_err_t ui_rec_init(void);

// 热键/触控请求（非阻塞；队列满返回 ESP_ERR_TIMEOUT 由调用方忽略）。
// 前置检查（无卡/低容量/状态）在控制任务执行时做，结果经事件/toast 反馈。
esp_err_t ui_rec_request_toggle(void);      // BOOT 单击：开始 ⇄ 停止
esp_err_t ui_rec_request_pause_toggle(void); // BOOT 双击
esp_err_t ui_rec_request_mark(void);         // BOOT 长按 1.5s

// M5.4：显式停止（低电自动停止专用）。空闲态调用为空操作（绝不开始录音，
// 因此不能复用 toggle）；录音中（含暂停中）请求停止，三短音反馈（抑制普通"已保存"toast，低电文案由触发方弹）。
esp_err_t ui_rec_request_stop_low_battery(void);

// 开机恢复（main.c 检测置标志，UI 起来后消费一次弹 toast）
void ui_rec_set_recovered(const char *file);
bool ui_rec_take_recovered(char *out_file, size_t cap);

// 起录提示音等待窗口（rec_intent 处于 CUE_WAIT）只读查询，供电源策略避免关麦窗口竞态
bool ui_rec_is_cue_wait(void);

// 录音侧统一占用口径：录音中（含暂停）或起录 guard 置位或起录提示音 CUE_WAIT 窗口。
// 供节拍器 start 门控与流写前复查（纯内存/原子读，不加锁，可在音频临界段内调用）。
bool ui_rec_is_rec_busy_or_starting(void);

#ifdef __cplusplus
}
#endif
