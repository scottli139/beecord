// Beecord 录音页（scr_rec.h，M5.3）。
// 模态全屏页（ux-device §5.2 录音中查看），布局对齐已评审原型 watch.html 录音页：
// REC 状态行（红点脉冲 + REC/PAUSED）+ 大计时（timer 56）+ 24 根电平条
//（RMS 历史带，honesty 说明见 .c）+ 标记点文字行 + 暂停/标记/按住停止三操作
//（按住 800ms 确认）+ 底部提示 + 无卡红条。数据轮询 recorder 实时统计（200ms）。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "audio/buzz_recorder.h"

// 创建录音页 screen（ui_init 调用一次）
void scr_rec_create(void);

// 模态显隐（停止后回进入前页面）
void scr_rec_show(bool show);

// 录音事件（msg_pump 转发）：停止/自动停止时退出页面；暂停/继续即时反映
void scr_rec_on_rec_event(buzz_rec_evt_t evt);

// 无卡红条显隐（msg_pump 或轮询驱动；录音中拔卡靠写错误事件，此条覆盖"开始即无卡"）
void scr_rec_set_no_card(bool no_card);

// 宿主仿真/调试：读操作区按钮中心屏幕坐标（op：0=暂停/继续 1=标记 2=按住停止），
// 页面未显示返回 false
bool scr_rec_debug_op_center(uint8_t op, int32_t *x, int32_t *y);

#ifdef __cplusplus
}
#endif
