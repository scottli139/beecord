// Beecord 2.16 桌面录音会话页（desk_rec.h）：状态/计时/格式摘要/真实电平历史带/
// 标记刻度 + 暂停/标记/停止三操作。返回桌面不停止录音（ux-desktop §4.2）。
#pragma once

#include <stdbool.h>

#include "audio/buzz_recorder.h"
#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_rec_create(void); // 建独立会话屏（ui_init 流程调用）
void desk_rec_apply_theme(void); // 保留会话状态并应用当前主题
void desk_rec_show(bool show);
bool desk_rec_is_active(void); // 会话屏当前是否在前台
void desk_rec_on_rec_event(buzz_rec_evt_t evt);
void desk_rec_render(const device_snapshot_t *snapshot); // 页头状态/格式摘要
void desk_rec_dismiss_error(void); // 异常浮层"查看存储状态"：退会话页并去录音列表

#ifdef __cplusplus
}
#endif
