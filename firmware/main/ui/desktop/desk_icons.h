// Beecord 2.16 桌面图标（desk_icons.h）。
// 两类：① LV_SYMBOL_*（DS §1.5 优先，Montserrat 内置 FontAwesome 字形）；
// ② 原型有而 LV_SYMBOL 缺位或字形不符合要求的图标（麦克风/标记旗/电源/告警/充电），
// 按 DS「缺位用同风格位图」以 canvas 位图实现（4× 超采样抗锯齿，路径取自已确认原型 SVG）。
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
    DESK_ICON_CHARGE,  // 尖头闪电（状态栏充电中）
    DESK_ICON_PILL,       // 胶囊药丸（吃药打卡）
    DESK_ICON_WIDGETS,    // 四宫格（小组件导航）
    DESK_ICON_NAV_HOME,   // 底部导航：桌面（统一线框风格）
    DESK_ICON_NAV_LIST,   // 底部导航：录音
    DESK_ICON_NAV_SYNC,   // 底部导航：同步
    DESK_ICON_NAV_SETTINGS, // 底部导航：设置
    DESK_ICON_SD,      // 存储卡（H1 存储卡徽章）
    DESK_ICON_BT,      // 蓝牙符文（H1 顶栏线性状态）
    DESK_ICON_WAVE,    // 声波竖条（H1 最近录音徽章）
    DESK_ICON_CHECK,   // 对勾（已同步／完成线性图标）
    DESK_ICON_PAUSE,   // 暂停双竖线（H1 暂停状态圆底）
    DESK_ICON_BELL,    // 2px 线性小铃（W5 节拍器拍点行，原型 i-bell）
} desk_icon_t;

// 创建图标（size 为边长 px；颜色即描边／填充色；返回 canvas 对象）
lv_obj_t *desk_icon_create(lv_obj_t *parent, desk_icon_t icon, uint16_t size, lv_color_t color);

// 保留 canvas 对象换肤：原位改色或替换 draw buffer，避免析构与反复分配。
void desk_icon_recolor(lv_obj_t *canvas, lv_color_t color);
void desk_icon_update(lv_obj_t *canvas, desk_icon_t icon, uint16_t size, lv_color_t color);

// 创建 LV_SYMBOL 图标标签（font 须含符号字形，如 &lv_font_montserrat_20）
uint32_t desk_icons_pool_overflow_count(void);
uint32_t desk_icons_pool_used_count(void);

lv_obj_t *desk_symbol_create(lv_obj_t *parent, const char *symbol, const lv_font_t *font,
                             lv_color_t color);

#ifdef __cplusplus
}
#endif
