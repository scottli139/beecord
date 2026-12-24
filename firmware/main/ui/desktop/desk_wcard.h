// 2.16 通用五槽小组件 Feature Card（仅 2.16 与桌面 sim 编译；规范见 DESIGN_SYSTEM.md §3A.1-A／D）。
// 对象在 wcard_init 一次性预建复用，wcard_render 按脏检查更新文本与 Visual，不建删对象、不分配像素缓冲。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "desk_icons.h"
#include "desk_shell.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WCARD_HEIGHT 126u
#define WCARD_BADGE_SIZE 48u
#define WCARD_ICON_SIZE 40u
#define WCARD_MAX_BEANS 5u
#define WCARD_MAX_PEG_DISKS 6u
#define WCARD_MAX_BEAT_DOTS 6u

typedef enum {
    WCARD_BADGE_AMBER = 0,
    WCARD_BADGE_BLUE,
    WCARD_BADGE_MINT,
    WCARD_BADGE_VIOLET,
} wcard_badge_t;

typedef enum {
    WCARD_VIS_NONE = 0,
    WCARD_VIS_BEANS,
    WCARD_VIS_MINIBAR,
    WCARD_VIS_MINIPEGS,
    WCARD_VIS_BEATS, // W5 静态参数拍点（不复用用药豆颜色语义）
} wcard_vis_kind_t;

typedef enum {
    WCARD_BEAN_DONE = 0,
    WCARD_BEAN_DUE,
    WCARD_BEAN_MISSED,
    WCARD_BEAN_IDLE,
    WCARD_BEAN_PAUSED,
} wcard_bean_state_t;

typedef struct {
    uint8_t kind;           // wcard_vis_kind_t
    uint8_t bean_count;     // WCARD_VIS_BEANS：0..5
    uint8_t beans[WCARD_MAX_BEANS]; // wcard_bean_state_t
    uint8_t bar_pct;        // WCARD_VIS_MINIBAR：0..100
    uint8_t peg_h[3];       // WCARD_VIS_MINIPEGS：各柱盘数 0..6
    uint8_t peg_disks[3][WCARD_MAX_PEG_DISKS]; // 各柱底→顶圆盘尺寸 1..6（取圆盘色）
    uint8_t beat_count;     // WCARD_VIS_BEATS：0..6（有效为 2/3/4/6）
    uint8_t beat_accent;    // WCARD_VIS_BEATS：accent_first 首拍实心 D_ACCENT，否则全灰
} wcard_visual_t;

typedef struct {
    uint8_t badge;              // wcard_badge_t
    const lv_image_dsc_t *icon; // 40×40 贴纸位图源；NULL 时使用 fallback 线性图标（测试/工具卡）
    const char *title;
    const char *pill;           // NULL 或 "" 时隐藏 pill
    const char *big;
    const char *sub;            // NULL 或 "" 时隐藏 sub
    const char *desc;
    wcard_visual_t visual;
} wcard_model_t;

typedef struct {
    lv_obj_t *card;
    lv_obj_t *badge_box;
    lv_obj_t *icon_img;
    lv_obj_t *icon_linear;
    desk_icon_t fallback_icon;
    lv_obj_t *body;
    lv_obj_t *top_row;
    lv_obj_t *title;
    lv_obj_t *pill_box;
    lv_obj_t *pill_lab;
    lv_obj_t *spacer;
    lv_obj_t *arrow;
    lv_obj_t *main_row;
    lv_obj_t *state_row;
    lv_obj_t *big;
    lv_obj_t *sub;
    lv_obj_t *desc;
    lv_obj_t *visual;
    lv_obj_t *beans[WCARD_MAX_BEANS];
    lv_obj_t *bar_track;
    lv_obj_t *bar_fill;
    lv_obj_t *peg_base[3];
    lv_obj_t *peg_bar[3][WCARD_MAX_PEG_DISKS];
    lv_obj_t *beat_dots[WCARD_MAX_BEAT_DOTS];
    wcard_visual_t vis_cache;
    bool vis_valid;
    uint8_t badge_cache;
    bool badge_valid;
    const lv_image_dsc_t *img_src_cache;
    bool use_img_cache;
} wcard_t;

void wcard_init(wcard_t *w, lv_obj_t *parent, desk_icon_t fallback_icon);
void wcard_apply_theme(wcard_t *w, const wcard_model_t *m);
void wcard_render(wcard_t *w, const wcard_model_t *m);
lv_obj_t *wcard_obj(const wcard_t *w);
void wcard_set_target_page(wcard_t *w, desk_page_t target);

// 供测试/卡片列表复用的度量查询
uint32_t wcard_visual_width(uint8_t kind, uint8_t bean_count);

#ifdef __cplusplus
}
#endif
