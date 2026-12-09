// Beecord 2.16 桌面图标（desk_icons.h）。
// 两类：① LV_SYMBOL_*（DS §1.5 优先，Montserrat 内置 FontAwesome 字形）；
// ② 原型有而 LV_SYMBOL 缺位的图标（麦克风/标记旗/电源），按 DS「缺位用同风格
// 位图」以 2px 圆头线性 canvas 位图实现（4× 超采样抗锯齿，路径取自已确认原型 SVG）。
#pragma once

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DESK_ICON_MIC = 0, // 麦克风（录音主按钮/空态）
    DESK_ICON_FLAG,    // 标记旗（录音页标记按钮）
    DESK_ICON_POWER,   // 电源（关机警告层）
    DESK_ICON_ALERT,   // 告警三角（空态/浮层）
} desk_icon_t;

// 创建线性图标（size 为边长 px；颜色即描边色；返回 canvas 对象）
lv_obj_t *desk_icon_create(lv_obj_t *parent, desk_icon_t icon, uint16_t size, lv_color_t color);

// 创建 LV_SYMBOL 图标标签（font 须含符号字形，如 &lv_font_montserrat_20）
lv_obj_t *desk_symbol_create(lv_obj_t *parent, const char *symbol, const lv_font_t *font,
                             lv_color_t color);

#ifdef __cplusplus
}
#endif
