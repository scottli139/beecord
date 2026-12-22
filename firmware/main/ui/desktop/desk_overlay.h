// Beecord 2.16 桌面系统浮层（desk_overlay.h）。
// 停止确认 / 录音异常 / 手动格式化确认 / 未识别卡格式化 / 格式化执行 / 失败重试 /
// 关机警告。浮层优先于底部导航（ux-desktop §3/§5，原型 overlay 系列场景）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_overlay_create(void); // 挂 layer_top（ui_init 流程调用）
void desk_overlay_apply_theme(void); // 保留当前浮层状态并更新语义色

void desk_overlay_show_stop(uint32_t elapsed_ms); // 触屏停止需确认（§4.2）
void desk_overlay_show_rec_error(void);           // 写卡失败异常停止（§4.2）
void desk_overlay_show_manual_format(void);       // 设置页手动格式化确认（§4.5）
void desk_overlay_show_power(void);               // PWR 长按关机警告（§5）
void desk_overlay_hide_power(void);               // PWR 警告后松手立即收起关机警告

// 模型驱动：未识别卡/执行中/失败/完成 的状态迁移（100ms 模型泵调用）
void desk_overlay_render(const device_snapshot_t *snapshot);

// 系统浮层是否可见（用药提醒层阻塞判定：停止确认/错误/格式化/关机警告等）
bool desk_overlay_is_blocking(void);

void desk_overlay_debug_format(bool confirm); // REPL/仿真调试：触发格式化确认/取消

#ifdef __cplusplus
}
#endif
