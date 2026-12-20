// Beecord 2.16 桌面外观页（desk_appearance.h，P3）。
// 设置二级页：暖瓷／石墨主题色板卡片 + 选中标记；轻点立即应用并写入 NVS。
// classic 仅开发对照，不提供入口；保存失败必须反馈，不得显示虚假成功。
#pragma once

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void desk_appearance_create(lv_obj_t *page);
void desk_appearance_apply_theme(void);
void desk_appearance_debug_click(uint16_t index); // REPL/仿真调试：0=暖瓷 1=石墨

#ifdef __cplusplus
}
#endif
