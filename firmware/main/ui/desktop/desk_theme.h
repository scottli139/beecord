// Beecord 2.16 桌面主题语义与按页面生效规则（P1）。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

typedef enum {
    DESK_THEME_CLASSIC = 0, // 内部回退，不作为正式主题入口
    DESK_THEME_PORCELAIN,
    DESK_THEME_GRAPHITE,
    DESK_THEME_COUNT,
} desk_theme_id_t;

typedef struct {
    lv_color_t bg;
    lv_color_t card;
    lv_color_t card2;
    lv_color_t text;
    lv_color_t text2;
    lv_color_t action;
    lv_color_t on_action;
    lv_color_t accent;
    lv_color_t recording;
    lv_color_t danger_action;
    lv_color_t on_danger;
    lv_color_t sync;
    lv_color_t sync_action;
    lv_color_t success;
    lv_color_t warning;
    lv_color_t line;
    lv_color_t danger_bg;
    lv_color_t danger_text;
    lv_color_t notice_bg;
    lv_color_t notice_text;
    lv_color_t success_bg;
    lv_color_t info_bg;
    lv_color_t info_text;
    lv_color_t nav_bg;
    lv_color_t nav_active;
    lv_color_t nav_border;
    lv_color_t control_border;
    lv_color_t toast_bg;
    lv_color_t toast_border;
    lv_color_t scrim;
    lv_color_t amber_soft;
    lv_opa_t toast_opa;
    lv_opa_t scrim_opa;
    bool card_border;
    // 小组件贴纸徽章与 H1 按压令牌（DESIGN_SYSTEM §3A.1-B／§3A.2）
    lv_color_t badge_violet_bg;
    lv_color_t badge_violet_text;
    lv_color_t action_pressed;
    lv_color_t danger_card_pressed;
    lv_color_t notice_card_pressed;
} desk_palette_t;

const desk_palette_t *desk_theme_palette(void);
desk_theme_id_t desk_theme_current(void);
desk_theme_id_t desk_theme_effective(void);
bool desk_theme_set(desk_theme_id_t id);
bool desk_theme_from_name(const char *name, desk_theme_id_t *out);
const char *desk_theme_name(desk_theme_id_t id);
const char *desk_theme_label(desk_theme_id_t id); // 中文名：暖瓷/石墨/经典暗色
void desk_theme_load_saved(void); // P3：启动从 settings 读取持久化主题并应用
void desk_theme_sync_page(void);
bool desk_theme_is_modern(void);

// 当前主题的导航与内容让位度量。
uint16_t desk_theme_nav_height(void);
uint16_t desk_theme_content_pad_bottom(void);
uint16_t desk_theme_clock_height(void);
uint16_t desk_theme_record_button_height(void);
uint16_t desk_theme_stat_height(void);
uint16_t desk_theme_recent_height(void);
uint16_t desk_theme_notice_height(void);
uint16_t desk_theme_page_head_height(void);
uint16_t desk_theme_setting_row_height(void);
uint16_t desk_theme_file_row_height(void);
uint16_t desk_theme_file_row_stride(void);
uint16_t desk_theme_list_summary_height(void);
uint16_t desk_theme_list_footer_height(void);
uint16_t desk_theme_sync_button_height(void);

#define D_BG (desk_theme_palette()->bg)
#define D_CARD (desk_theme_palette()->card)
#define D_CARD2 (desk_theme_palette()->card2)
#define D_TEXT (desk_theme_palette()->text)
#define D_TEXT2 (desk_theme_palette()->text2)
#define D_ACTION (desk_theme_palette()->action)
#define D_ON_ACTION (desk_theme_palette()->on_action)
#define D_ACCENT (desk_theme_palette()->accent)
#define D_RECORDING (desk_theme_palette()->recording)
#define D_DANGER_ACTION (desk_theme_palette()->danger_action)
#define D_ON_DANGER (desk_theme_palette()->on_danger)
#define D_SYNC (desk_theme_palette()->sync)
#define D_SYNC_ACTION (desk_theme_palette()->sync_action)
#define D_SUCCESS (desk_theme_palette()->success)
#define D_WARNING (desk_theme_palette()->warning)
#define D_LINE (desk_theme_palette()->line)
#define D_DANGER_BG (desk_theme_palette()->danger_bg)
#define D_DANGER_TEXT (desk_theme_palette()->danger_text)
#define D_NOTICE_BG (desk_theme_palette()->notice_bg)
#define D_NOTICE_TEXT (desk_theme_palette()->notice_text)
#define D_SUCCESS_BG (desk_theme_palette()->success_bg)
#define D_INFO_BG (desk_theme_palette()->info_bg)
#define D_INFO_TEXT (desk_theme_palette()->info_text)
#define D_NAV_BG (desk_theme_palette()->nav_bg)
#define D_NAV_ACTIVE (desk_theme_palette()->nav_active)
#define D_NAV_BORDER (desk_theme_palette()->nav_border)
#define D_CONTROL_BORDER (desk_theme_palette()->control_border)
#define D_TOAST_BG (desk_theme_palette()->toast_bg)
#define D_TOAST_BORDER (desk_theme_palette()->toast_border)
#define D_SCRIM (desk_theme_palette()->scrim)
#define D_AMBER_SOFT (desk_theme_palette()->amber_soft)
#define D_TOAST_OPA (desk_theme_palette()->toast_opa)
#define D_SCRIM_OPA (desk_theme_palette()->scrim_opa)
#define D_CARD_BORDER (desk_theme_palette()->card_border)
#define D_BADGE_VIOLET_BG (desk_theme_palette()->badge_violet_bg)
#define D_BADGE_VIOLET_TEXT (desk_theme_palette()->badge_violet_text)
#define D_ACTION_PRESSED (desk_theme_palette()->action_pressed)
#define D_DANGER_CARD_PRESSED (desk_theme_palette()->danger_card_pressed)
#define D_NOTICE_CARD_PRESSED (desk_theme_palette()->notice_card_pressed)

#ifdef __cplusplus
}
#endif
