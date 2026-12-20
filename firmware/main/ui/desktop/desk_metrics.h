// Beecord 2.16 桌面 UI 布局度量（desk_metrics.h）。
// 唯一取值处：桌面页面的尺寸/间距一律引用本文件与 theme.h 令牌，禁止散落字面量。
// 依据：ux-desktop-2.16.md §6 + prototype/desktop-2.16.html（已确认 30 场景）。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// ---------- 屏幕与安全区（§6：480×480 纯黑；上 20／左右 24／下 20） ----------
#define DESK_SCREEN_W 480
#define DESK_SCREEN_H 480
#define DESK_SAFE_TOP 20
#define DESK_SAFE_HOR 24
#define DESK_SAFE_BOTTOM 20

// ---------- 固定底部导航（§6：h64，距左右 16、距底 12；内容区底部让位 88） ----------
#define DESK_NAV_H 64
#define DESK_NAV_SIDE 16
#define DESK_NAV_BOTTOM 12
#define DESK_NAV_PAD 4
#define DESK_NAV_ICON 20
#define DESK_CONTENT_PAD_BOTTOM 88 // 12(导航间距)+64(导航)+12(导航距底)

// ---------- 页面骨架 ----------
#define DESK_STATUSBAR_H 28 // 主页状态栏
#define DESK_PAGE_HEAD_H 48 // 列表/同步/设置/关于标题区
#define DESK_PAGE_HEAD_INSET_X 12 // 实机圆角：页头相对正文再内缩
#define DESK_PAGE_HEAD_INSET_Y 4
#define DESK_TOUCH_MIN 48

// ---------- 桌面主页 ----------
#define DESK_CLOCK_H 84       // 大时间 56/58 + 日期 20 + 间距
#define DESK_RECORD_BTN_H 68  // 录音主按钮
#define DESK_RECORD_ICON 40   // 主按钮麦克风圆形底
#define DESK_STAT_H 62        // 状态卡
#define DESK_RECENT_H 54      // 最近录音行
#define DESK_NOTICE_H 34      // 提示条
#define DESK_HOME_GAP 10      // 主页内容间距

// ---------- 录音列表 ----------
#define DESK_LIST_SUMMARY_H 28
#define DESK_FILE_ROW_H 64
#define DESK_FILE_ROW_GAP 8
#define DESK_FILE_ROW_STRIDE (DESK_FILE_ROW_H + DESK_FILE_ROW_GAP)
#define DESK_LIST_FOOTER_H 22
#define DESK_LIST_VISIBLE_ROWS 6 // 虚拟列表常驻行对象（>一屏 4.2 行，留滚动余量）

// ---------- 同步 ----------
#define DESK_SYNC_MINI_H 58
#define DESK_SYNC_BTN_H 48
#define DESK_TRANSFER_MIN_H 82

// ---------- 设置 / 关于 / 外观（P3） ----------
#define DESK_SETTING_ROW_H 48
#define DESK_SETTING_ROW_GAP 8
#define DESK_ABOUT_ROW_MIN_H 48
#define DESK_APPEARANCE_CARD_MIN_H 112
#define DESK_APPEARANCE_CARD_GAP 12
#define DESK_APPEARANCE_CARD_PAD 14
#define DESK_APPEARANCE_CARD_RADIUS 16
#define DESK_APPEARANCE_PREVIEW_W 88
#define DESK_APPEARANCE_PREVIEW_H 66
#define DESK_APPEARANCE_PREVIEW_RADIUS 12
#define DESK_APPEARANCE_NOTE_GAP 12
#define DESK_APPEARANCE_CHECK_SIZE 22

// ---------- 录音会话页 ----------
#define DESK_REC_HEAD_H 48
#define DESK_REC_HEAD_SIDE_W 90
#define DESK_REC_STATE_H 22
#define DESK_REC_LEVEL_H 70
#define DESK_REC_BARS 28 // §3A 电平历史带：28 根 w7 r4
#define DESK_REC_BAR_W 7
#define DESK_REC_BAR_GAP 4
#define DESK_REC_MARK_TRACK_H 23 // 3px 轨道线 + 刻度/标签
#define DESK_REC_CONTROL_H 64

// ---------- 用药提醒 / 小组件（W1 P3；依据 prototype/desktop-2.16.html） ----------
#define DESK_WIDGET_CARD_MIN_H 126
#define DESK_WIDGET_FOOTNOTE_H 24
#define DESK_MED_CARD_RADIUS 14
#define DESK_MED_CARD_PAD 14
#define DESK_MED_ACTION_H 48
#define DESK_MED_ACTION_GAP 8
#define DESK_MED_ITEM_ROW_MIN_H 48
#define DESK_MED_BACK_H 48
#define DESK_MED_CONTENT_GAP 10
#define DESK_MED_DIALOG_W (DESK_SCREEN_W - 2 * 28)
#define DESK_MED_DIALOG_PAD 22

// ---------- 浮层 ----------
#define DESK_DIALOG_PAD 22
#define DESK_DIALOG_ICON 40
#define DESK_DIALOG_BTN_H 48
#define DESK_OVERLAY_SCRIM_OPA ((lv_opa_t)194) // rgba(0,0,0,.76)

#ifdef __cplusplus
}
#endif
