// Beecord 设备 UI 设计令牌（theme.h）。
// 唯一取色处：所有 scr_*/ui_* 的颜色、间距、圆角、动效一律引用本文件常量，
// 禁止散落 lv_color_hex(0x...) 字面量（DESIGN_SYSTEM §6 防跑偏规则 1/2/3/7）。
// 令牌来源：beecord/docs/DESIGN_SYSTEM.md §1（手表列）。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "board_config.h"
#include "lvgl.h"

// 屏幕尺寸由构建时板型确定；2.16 桌面布局仍须按已确认原型逐页实现和实拍。
#define UI_SCREEN_W BOARD_LCD_H_RES
#define UI_SCREEN_H BOARD_LCD_V_RES

// ---------- 色彩（DESIGN_SYSTEM §1.1 手表列） ----------
#define UI_COLOR_BRAND lv_color_hex(0xF5A623)        // brand.primary：品牌/主操作
#define UI_COLOR_RECORDING lv_color_hex(0xE5484D)    // state.recording：录音态/REC
#define UI_COLOR_SYNC lv_color_hex(0x0A84FF)         // state.sync：连接/同步
#define UI_COLOR_SUCCESS lv_color_hex(0x30D158)      // state.success：校验通过/完成
#define UI_COLOR_WARNING lv_color_hex(0xFF9F0A)      // state.warning：低电/告警
#define UI_COLOR_DANGER lv_color_hex(0xE5484D)       // state.danger：删除/错误（手表同 recording）
#define UI_COLOR_BG lv_color_hex(0x000000)           // surface.bg：纯黑省电
#define UI_COLOR_CARD lv_color_hex(0x1C1C1E)         // surface.card：卡片
#define UI_COLOR_CARD2 lv_color_hex(0x2C2C2E)        // surface.card2：次级填充/轨道
#define UI_COLOR_TEXT_PRIMARY lv_color_hex(0xECECF1) // text.primary：正文
#define UI_COLOR_TEXT_SECONDARY lv_color_hex(0x9A9AA2) // text.secondary：辅助
#define UI_COLOR_TEXT_TERTIARY lv_color_hex(0x6E6E73)  // text.tertiary：弱提示
// scrim.overlay rgba(0,0,0,.66)：遮罩用"黑底 + 透明度"两段式表达
#define UI_COLOR_SCRIM lv_color_hex(0x000000)
#define UI_OPA_SCRIM ((lv_opa_t)168)

// 录音中横幅：红边 1px + state.recording 深红底（低不透明度的红，AMOLED 上近似深红）
#define UI_COLOR_REC_BANNER_BG UI_COLOR_RECORDING
#define UI_OPA_REC_BANNER_BG LV_OPA_20 // §3 只定"深红底"，取 20% 红叠黑底
#define UI_OPA_REC_BANNER_BORDER LV_OPA_100
// 深红底上的浅红文字（原型 #FFB3B6：录音页"按住停止"、录音中横幅文案）
#define UI_COLOR_RECORDING_TEXT lv_color_hex(0xFFB3B6)

// ---------- 间距刻度（§1.3，只允许 4 的倍数） ----------
#define UI_SPACE_1 4
#define UI_SPACE_2 8
#define UI_SPACE_3 12
#define UI_SPACE_4 16
#define UI_SPACE_5 20
#define UI_SPACE_6 24
#define UI_SPACE_8 32

// ---------- 安全区与页面 padding ----------
// M5.1 实机多轮实测修订：r≈44 圆角弧 + 表壳边框对四角裁切远超理论值——
// 上 14→24（状态栏/页面标题避顶弧）、左右 16→20（DESIGN_SYSTEM §1.3 已注记）
#define UI_SAFE_TOP 24   // 上安全区
#define UI_SAFE_HOR 20   // 左右安全区 = 页面 padding
#define UI_SAFE_BOTTOM 26 // 下安全区（留给页面指示点）
#define UI_PAGE_PAD_BOTTOM 30 // 页面 padding 16/16/30（DESIGN_SYSTEM §1.3 手表行）

// ---------- 圆角（§1.3） ----------
#define UI_RADIUS_SM 6   // Mac 控件（手表少用）
#define UI_RADIUS_MD 10  // Mac 卡片 / 手表行
#define UI_RADIUS_LG 14  // 手表卡片
#define UI_RADIUS_XL 20  // 浮层卡片
#define UI_RADIUS_FULL LV_RADIUS_CIRCLE

// ---------- 动效（§1.4） ----------
#define UI_MOTION_MICRO 100
#define UI_MOTION_FAST 150
#define UI_MOTION_NORMAL 250
#define UI_MOTION_SLOW 400
#define UI_MOTION_PAGE_SWIPE 200 // 手表页面横滑专用
#define UI_REC_PULSE_MS 1200     // REC 点 pulse 循环（透明度 1→0.25）

// ---------- 字体（§1.2 手表列；生成物见 main/ui/fonts/ 与 tools/font_gen/） ----------
extern const lv_font_t ui_font_cjk10;  // 思源黑体 CN 10/400（tiny：小件标签与弱装饰文本）
extern const lv_font_t ui_font_cjk11;  // 思源黑体 CN 11/400（caption：列表副标题/弱提示）
extern const lv_font_t ui_font_cjk12;  // 思源黑体 CN 12/400（callout：状态栏/键值行/Toast）
extern const lv_font_t ui_font_cjk13;  // 思源黑体 CN 13/400（body）
extern const lv_font_t ui_font_cjk13b; // 思源黑体 CN 13/700（bodyStrong；代设计 600 档）
extern const lv_font_t ui_font_cjk14;  // 思源黑体 CN 14/400（subtitle：日期/次按钮）
extern const lv_font_t ui_font_cjk15b; // 思源黑体 CN 15/700（title；代设计 600 档）
extern const lv_font_t ui_font_cjk16;  // 思源黑体 CN 16/400（桌面正文，§3B）
extern const lv_font_t ui_font_cjk16b; // 思源黑体 CN 16/700（桌面强调，§3B）
extern const lv_font_t ui_font_cjk18b; // 思源黑体 CN 18/700（桌面页面标题/浮层标题，§3A）
extern const lv_font_t ui_font_brand25; // 思源黑体 CN Bold 25（关于页品牌字，仅 "Becord" 子集）
extern const lv_font_t ui_font_num56;  // Montserrat Light 56（timer）
extern const lv_font_t ui_font_num64;  // Montserrat Light 64（display）
// 2.16 用药提醒动态文案（时段名/药品名/剂量为用户输入）：GB2312 一级字 + UI 词表，仅 2.16 构建编入
extern const lv_font_t ui_font_med13;
extern const lv_font_t ui_font_med16; // 2.16 用药动态文案 16/400（§3B）

#define FONT_TINY (&ui_font_cjk10)
#define FONT_CAPTION (&ui_font_cjk11)
#define FONT_CALLOUT (&ui_font_cjk12)
#define FONT_BODY (&ui_font_cjk13)
#define FONT_BODY_STRONG (&ui_font_cjk13b)
#define FONT_SUBTITLE (&ui_font_cjk14)
#define FONT_TITLE (&ui_font_cjk15b)
#define FONT_DESK_BODY (&ui_font_cjk16)   // 桌面正文 16/400（§3B）
#define FONT_DESK_BODY_STRONG (&ui_font_cjk16b) // 桌面强调 16/700（§3B）
#define FONT_PAGE_TITLE (&ui_font_cjk18b) // 桌面主按钮/浮层标题；普通页头用 FONT_TITLE
#define FONT_BRAND (&ui_font_brand25)     // 关于页品牌字
#define FONT_TIMER (&ui_font_num56)
#define FONT_DISPLAY (&ui_font_num64)
#define FONT_MED_PLAN (&ui_font_med13) // 2.16 动态计划/药品文案（≤32 字节 UTF-8）
#define FONT_MED_PLAN_LARGE (&ui_font_med16) // 2.16 放大动态计划/药品文案（§3B）

// ---------- 组件度量（DESIGN_SYSTEM §3 手表组件规范） ----------
#define UI_STATUS_BAR_H 28        // 状态栏
#define UI_STATUS_DOT 8           // BLE 点 / REC 点
#define UI_BATTERY_W 20           // 电池壳
#define UI_BATTERY_H 10
#define UI_REC_BANNER_H 36        // 录音中横幅
#define UI_PAGE_DOT 6             // 页面指示点
#define UI_PAGE_DOT_GAP 6
#define UI_PAGE_TITLE_BOTTOM 10   // 页面标题下留白（组件规格）
#define UI_WIDGET_H 60            // 状态小件卡（3 等分）
#define UI_TOUCH_MIN 48           // 触控目标最小边

// 列表行：标题 + 副标题成组居中；10/12/14 等组件值以 §3 为准，不套用 4 倍数刻度
#define UI_LIST_ROW_H 56
#define UI_LIST_ROW_GAP UI_SPACE_2
#define UI_LIST_ROW_STRIDE (UI_LIST_ROW_H + UI_LIST_ROW_GAP)
#define UI_LIST_ROW_PAD_X 12
#define UI_LIST_ROW_PAD_Y 10
#define UI_LIST_TEXT_GAP UI_SPACE_1
#define UI_LIST_SYNC_W 24

// 卡片：同步页键值行与自然高度，空闲进度区不占位
#define UI_CARD_PAD 14
#define UI_CARD_GAP 10
#define UI_CARD_TITLE_GAP UI_SPACE_2
#define UI_CARD_KV_PAD_Y 3

// ---------- Toast 度量（板型可覆盖；缺省为 2.06 手表实测值，2.16 由 board_config 给桌面值） ----------
// 桌面原型：顶部居中胶囊 top 16、r20、1px #414146 描边、card2 97% 底（ux-desktop §6 / 原型 .toast）
#ifndef UI_TOAST_TOP
#define UI_TOAST_TOP (UI_SAFE_TOP + UI_SPACE_1)
#endif
#ifndef UI_TOAST_RADIUS
#define UI_TOAST_RADIUS UI_RADIUS_FULL
#endif
#ifndef UI_TOAST_BORDER_W
#define UI_TOAST_BORDER_W 0
#endif
#ifndef UI_TOAST_BORDER_HEX
#define UI_TOAST_BORDER_HEX 0x2C2C2E // 默认 card2（ BORDER_W=0 时不生效）
#endif
#ifndef UI_TOAST_BG_HEX
#define UI_TOAST_BG_HEX 0x1C1C1E // 默认 card
#endif
#ifndef UI_TOAST_BG_OPA
#define UI_TOAST_BG_OPA LV_OPA_90
#endif

// ---------- 2.16 桌面令牌（ux-desktop §6 / 已确认原型；仅 ui/desktop/ 使用） ----------
#define UI_DESK_INK lv_color_hex(0x101014)             // 琥珀底上的墨黑文字
#define UI_DESK_NOTICE_BG lv_color_hex(0x302711)       // 提示条：琥珀深底
#define UI_DESK_NOTICE_TEXT lv_color_hex(0xFFD48A)     // 提示条：琥珀文字
#define UI_DESK_DANGER_BG lv_color_hex(0x321719)       // 危险/录音中：深红底
#define UI_DESK_DANGER_TEXT lv_color_hex(0xFFB3B6)     // 危险/录音中：浅红文字
#define UI_DESK_NAV_BG lv_color_hex(0x121214)          // 底部导航底
#define UI_DESK_NAV_BORDER lv_color_hex(0x29292D)      // 底部导航描边
#define UI_DESK_NAV_ACTIVE_BG lv_color_hex(0x2B2417)   // 导航当前项琥珀深底
#define UI_DESK_DIALOG_ICON_BG lv_color_hex(0x3A1B1E)  // 浮层图标红底
#define UI_DESK_DIALOG_ICON_AMBER_BG lv_color_hex(0x342A16) // 浮层图标琥珀底
#define UI_DESK_ROW_SEPARATOR lv_color_hex(0x2A2A2D)   // 关于页行分隔线
// 用药提醒状态徽标（原型 .med-badge.ok/.warn/.danger/.blue）
#define UI_COLOR_MED_OK_BG lv_color_hex(0x1B3322)      // 已服用/已跳过成功底
#define UI_COLOR_MED_WARN_BG lv_color_hex(0x302711)    // 待打卡/部分记录底
#define UI_COLOR_MED_DANGER_BG lv_color_hex(0x321719)  // 错过/含错过底
#define UI_COLOR_MED_BLUE_BG lv_color_hex(0x162A44)    // 稍后中底
#define UI_COLOR_MED_BLUE_TEXT lv_color_hex(0x7AB8FF)  // 稍后中文字
#define UI_COLOR_MED_WARN_TEXT lv_color_hex(0xFFD48A)  // 待打卡/部分记录文字

// 常用文字样式速设（须在持有 LVGL 锁时调用）
void ui_theme_apply_screen(lv_obj_t *screen);           // 纯黑背景
void ui_theme_apply_page(lv_obj_t *container);          // 页面容器规范化：黑底/无边/零 pad/关滚动条
void ui_theme_apply_text(lv_obj_t *label, const lv_font_t *font,
                         lv_color_t color);               // 文字基础样式

#ifdef __cplusplus
}
#endif
