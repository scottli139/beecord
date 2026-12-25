// W2 电源与诊断二级页与小组件卡模型实现（仅 2.16 与桌面 sim，BEECORD_HAS_PWR_WIDGET）。
#include "desk_pwr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "desk_icons.h"
#include "desk_widgets.h"
#include "desk_metrics.h"
#include "desk_theme.h"
#include "sys/diag_power.h"
#include "sys/pwrw_export.h"
#include "sys/pwrw_model.h"
#include "sys/pwrw_review.h"
#include "sys/pwrw_test.h"
#include "sys/pwrw_test_esp.h"
#include "sys/pwrw_bridge_esp.h"
#include "sys/pwrw_export_esp.h"
#include "theme.h"
#include "widget_icons.h"
#include "ui_toast.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_timer.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#define DPWR_EXT_RAM EXT_RAM_BSS_ATTR
#else
#include "pwrw_bridge_sim.h"
#include "pwrw_test_sim.h"
#include "sim_backend.h"
#define DPWR_EXT_RAM
#endif

extern const lv_font_t ui_font_num36;
#define FONT_PWR_NUM (&ui_font_num36)

// ---------- 字体与颜色角色 ----------

enum {
    FR_CALLOUT = 0,
    FR_CAPTION,
    FR_TINY,
    FR_BADGE,
    FR_KV,
    FR_KV_B,
    FR_LINE,
    FR_SECTION,
    FR_NOTE,
    FR_BACK,
    FR_META,
    FR_TOGGLE_B,
    FR_PANEL_HEAD,
    FR_TITLE16,
    FR_HERO_STATE,
    FR_NUM36,
    FR_BTN,
    FR_KEEP,
};

enum {
    CR_TEXT = 0,
    CR_TEXT2,
    CR_ACCENT,
    CR_GREEN,
    CR_NOTICE,
    CR_INFO,
    CR_ON_ACTION,
    CR_DANGER_TEXT,
};

enum {
    CLIP_DOT = 0,
    CLIP_CLIP,
    CLIP_WRAP,
};

typedef struct {
    lv_obj_t *lab;
    uint8_t fr;
    uint8_t cr;
    uint8_t wrap;
    uint8_t applied_fr;
    uint8_t applied_cr;
    uint8_t applied_wrap_mode;
    bool applied_ok;
} dp_lbl_t;

typedef struct {
    lv_obj_t *box;
    lv_obj_t *lab;
    int tone; // 0 默认灰 / 1 ok / 2 warn / 3 danger / 4 blue
    int applied_tone;
    bool applied_ok;
} dp_badge_t;

enum {
    CSK_BTN = 0,   // h48 圆角 10 居中按钮
    CSK_TOGGLE,    // h48 灰底整行（开关行/提示行）
    CSK_BANNER,    // 琥珀提示条
    CSK_BACK,      // 页头透明返回按钮
};

typedef struct {
    lv_obj_t *obj;
    dp_lbl_t *mlab;      // CSK_BTN 主文字句柄（随禁用/主色自动换色）
    uint16_t action;
    uint8_t index;
    uint8_t kind;
    bool primary;
    bool active;
    bool disabled;
    uint8_t applied_key;
    bool applied_ok;
} dp_ctl_t;

typedef struct {
    lv_obj_t *row;
    dp_lbl_t *k;
    dp_lbl_t *v;
    uint16_t action;
    uint8_t index;
    bool enabled;
    bool clickable;
} dp_kv_t;

#define DP_LBL_MAX 208u
#define DP_BADGE_MAX 16u
#define DP_CTL_MAX 48u
#define DP_KV_MAX 40u
#define DP_PANEL_MAX 40u
#define DP_BANNER_MAX 8u
#define DP_BAR_MAX 4u

static dp_lbl_t s_lbls[DP_LBL_MAX];
static uint16_t s_lbls_n;
static dp_badge_t s_badges[DP_BADGE_MAX];
static uint16_t s_badges_n;
static dp_ctl_t s_ctls[DP_CTL_MAX];
static uint16_t s_ctls_n;
static dp_kv_t s_kvs[DP_KV_MAX];
static uint16_t s_kvs_n;
static lv_obj_t *s_panels[DP_PANEL_MAX];
static uint16_t s_panels_n;
static lv_obj_t *s_banners[DP_BANNER_MAX];
static uint16_t s_banners_n;
static lv_obj_t *s_bar_tracks[DP_BAR_MAX];
static lv_obj_t *s_bar_fills[DP_BAR_MAX];
static uint8_t s_bar_last_pct[DP_BAR_MAX];
static uint16_t s_bars_n;


// ---------- 动作码 ----------

enum {
    ACT_NONE = 0,
    ACT_BACK_WIDGETS,
    ACT_BACK_PWR,
    ACT_BACK_SOURCE,          // 导出页返回来源（设置或电源）
    ACT_OPEN_TEST_INTRO,      // 主页进入体检说明页
    ACT_OPEN_EXPORT_PWR,      // 电源/复盘入口导出
    ACT_OPEN_REVIEW_UNREAD,   // 当前未读复盘
    ACT_OPEN_REVIEW_ROW,      // index = 主页启动列表行 0..2
    ACT_SCROLL_BOTTOM,        // 主页下滑到详情区
    ACT_REVIEW_ACK,           // 复盘「知道了」
    ACT_TEST_DUR,             // index = 5/10/20 分钟
    ACT_TEST_START,
    ACT_TEST_LAST,
    ACT_TEST_CANCEL,
    ACT_TEST_FINISH,
    ACT_TEST_AGAIN,
    ACT_TEST_FINISH_BACK,     // 报告「完成」回电源主页
    ACT_EXP_REDACT,
    ACT_EXP_START,
    ACT_EXP_CANCEL,
    ACT_EXP_AGAIN,            // 回确认页（不覆盖旧目录）
    ACT_EXP_FINISH,           // 完成回来源页
};

static void dp_action_run(uint16_t action, uint8_t index);
static uint32_t s_dp_action_calls;

// ---------- 小工具与构件构造函数 ----------

static void copy_cap(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    size_t i = 0u;
    if (src != NULL) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static void set_text(lv_obj_t *lab, const char *s)
{
    if (lab == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(lab);
    const char *next = s != NULL ? s : "";
    if (cur == NULL || strcmp(cur, next) != 0) {
        lv_label_set_text(lab, next);
    }
}

static void set_hidden(lv_obj_t *o, bool hidden)
{
    if (o != NULL && lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

static void set_mt(lv_obj_t *o, int32_t mt)
{
    if (o != NULL && (lv_obj_get_style_margin_top(o, 0) != mt)) {
        lv_obj_set_style_margin_top(o, mt, 0);
    }
}

static void set_pad_h(lv_obj_t *o, int32_t v)
{
    if (o != NULL && (lv_obj_get_style_pad_left(o, 0) != v ||
                      lv_obj_get_style_pad_right(o, 0) != v)) {
        lv_obj_set_style_pad_hor(o, v, 0);
    }
}

static void set_pad_v(lv_obj_t *o, int32_t v)
{
    if (o != NULL && (lv_obj_get_style_pad_top(o, 0) != v ||
                      lv_obj_get_style_pad_bottom(o, 0) != v)) {
        lv_obj_set_style_pad_ver(o, v, 0);
    }
}

static void set_min_h(lv_obj_t *o, int32_t v)
{
    if (o != NULL && (lv_obj_get_style_min_height(o, 0) != v)) {
        lv_obj_set_style_min_height(o, v, 0);
    }
}

static lv_color_t cr_color(uint8_t cr)
{
    switch (cr) {
    case CR_TEXT2: return D_TEXT2;
    case CR_ACCENT: return D_ACCENT;
    case CR_GREEN: return D_SUCCESS;
    case CR_NOTICE: return D_NOTICE_TEXT;
    case CR_INFO: return D_INFO_TEXT;
    case CR_ON_ACTION: return D_ON_ACTION;
    case CR_DANGER_TEXT: return D_DANGER_TEXT;
    default: return D_TEXT;
    }
}

static const lv_font_t *fr_font(uint8_t fr)
{
    const bool m = desk_theme_is_modern();
    switch (fr) {
    case FR_CALLOUT: return FONT_CALLOUT;
    case FR_CAPTION: return FONT_CAPTION;
    case FR_TINY: return FONT_TINY;
    case FR_BADGE: return m ? FONT_CALLOUT : FONT_TINY;
    case FR_KV: return m ? FONT_BODY : FONT_CALLOUT;
    case FR_KV_B: return FONT_BODY_STRONG;
    case FR_LINE: return m ? FONT_BODY : FONT_CALLOUT;
    case FR_SECTION: return m ? FONT_BODY : FONT_CAPTION;
    case FR_NOTE: return m ? FONT_CALLOUT : FONT_CAPTION;
    case FR_BACK: return m ? FONT_SUBTITLE : FONT_CALLOUT;
    case FR_META: return m ? FONT_CALLOUT : FONT_CAPTION;
    case FR_TOGGLE_B: return FONT_BODY_STRONG;
    case FR_PANEL_HEAD: return FONT_BODY_STRONG;
    case FR_TITLE16: return FONT_DESK_BODY_STRONG;
    case FR_HERO_STATE: return FONT_TITLE;
    case FR_NUM36: return FONT_PWR_NUM;
    case FR_BTN: return FONT_BODY_STRONG;
    default: return NULL;
    }
}

static void lbl_apply_f(dp_lbl_t *l, bool force)
{
    if (l == NULL || l->lab == NULL) {
        return;
    }
    const lv_label_long_mode_t lm = l->wrap == CLIP_WRAP ? LV_LABEL_LONG_WRAP
                                  : (l->wrap == CLIP_CLIP ? LV_LABEL_LONG_CLIP : LV_LABEL_LONG_DOT);
    const uint8_t wm = l->fr == FR_KEEP ? 0xFFu : (uint8_t)lm;
    if (!force && l->applied_ok && l->applied_fr == l->fr &&
        l->applied_cr == l->cr && l->applied_wrap_mode == wm) {
        return;
    }
    const lv_font_t *f = fr_font(l->fr);
    if (f != NULL) {
        lv_obj_set_style_text_font(l->lab, f, 0);
    }
    lv_obj_set_style_text_color(l->lab, cr_color(l->cr), 0);
    if (l->fr != FR_KEEP) {
        lv_label_set_long_mode(l->lab, lm);
    }
    l->applied_fr = l->fr;
    l->applied_cr = l->cr;
    l->applied_wrap_mode = wm;
    l->applied_ok = true;
}

static void lbl_apply(dp_lbl_t *l)
{
    lbl_apply_f(l, false);
}

static void lbl_style(dp_lbl_t *l, uint8_t fr, uint8_t cr)
{
    if (l == NULL) {
        return;
    }
    l->fr = fr;
    l->cr = cr;
    lbl_apply(l);
}

static void lbl_text(const dp_lbl_t *l, const char *s)
{
    if (l != NULL) {
        set_text(l->lab, s);
    }
}

static lv_obj_t *clear_obj(lv_obj_t *parent, bool column)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_outline_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_pad_row(o, 0, 0);
    lv_obj_set_style_pad_column(o, 0, 0);
    lv_obj_set_style_margin_all(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    if (column) {
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    } else {
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
    }
    return o;
}

static dp_lbl_t *lbl_make(lv_obj_t *parent, const char *text, uint8_t fr, uint8_t cr, uint8_t wrap)
{
    if (s_lbls_n >= DP_LBL_MAX) {
        return NULL;
    }
    lv_obj_t *o = lv_label_create(parent);
    dp_lbl_t *l = &s_lbls[s_lbls_n++];
    l->lab = o;
    l->fr = fr;
    l->cr = cr;
    l->wrap = wrap;
    l->applied_ok = false;
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_margin_all(o, 0, 0);
    lv_obj_set_clickable(o, false);
    lbl_apply(l);
    set_text(o, text);
    return l;
}

static lv_obj_t *panel_make(lv_obj_t *parent, uint16_t pad_h, uint16_t pad_v, int32_t mt)
{
    lv_obj_t *p = clear_obj(parent, true);
    lv_obj_set_width(p, LV_PCT(100));
    lv_obj_set_height(p, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(p, D_CARD, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, D_LINE, 0);
    lv_obj_set_style_border_side(p, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(p, D_CARD_BORDER ? 1 : 0, 0);
    lv_obj_set_style_radius(p, 14, 0);
    lv_obj_set_style_pad_hor(p, pad_h, 0);
    lv_obj_set_style_pad_ver(p, pad_v, 0);
    lv_obj_set_style_margin_top(p, mt, 0);
    if (s_panels_n < DP_PANEL_MAX) {
        s_panels[s_panels_n++] = p;
    }
    return p;
}

static void badge_apply_f(dp_badge_t *b, bool force)
{
    if (b == NULL || b->box == NULL) {
        return;
    }
    if (!force && b->applied_ok && b->applied_tone == b->tone) {
        return;
    }
    lv_color_t bg = D_CARD2, fg = D_TEXT2;
    switch (b->tone) {
    case 1: bg = D_SUCCESS_BG; fg = D_SUCCESS; break;
    case 2: bg = D_NOTICE_BG; fg = D_NOTICE_TEXT; break;
    case 3: bg = D_DANGER_BG; fg = D_DANGER_TEXT; break;
    case 4: bg = D_INFO_BG; fg = D_INFO_TEXT; break;
    default: break;
    }
    lv_obj_set_style_bg_color(b->box, bg, 0);
    lv_obj_set_style_bg_opa(b->box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(b->box, 0, 0);
    lv_obj_set_style_radius(b->box, 6, 0);
    lv_obj_set_style_pad_hor(b->box, 7, 0);
    lv_obj_set_style_pad_ver(b->box, 3, 0);
    lv_obj_set_style_margin_all(b->box, 0, 0);
    lv_obj_set_flex_flow(b->box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b->box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b->box, 0, 0);
    lv_obj_set_width(b->box, LV_SIZE_CONTENT);
    lv_obj_set_height(b->box, LV_SIZE_CONTENT);
    lv_obj_set_scrollable(b->box, false);
    lv_obj_set_clickable(b->box, false);
    if (b->lab != NULL) {
        lv_obj_set_style_text_font(b->lab, fr_font(FR_BADGE), 0);
        lv_obj_set_style_text_color(b->lab, fg, 0);
        lv_obj_set_style_pad_all(b->lab, 0, 0);
        lv_label_set_long_mode(b->lab, LV_LABEL_LONG_CLIP);
    }
    b->applied_tone = b->tone;
    b->applied_ok = true;
}

static void badge_apply(dp_badge_t *b)
{
    badge_apply_f(b, false);
}

static dp_badge_t *badge_make(lv_obj_t *parent, const char *text, int tone)
{
    if (s_badges_n >= DP_BADGE_MAX) {
        return NULL;
    }
    dp_badge_t *b = &s_badges[s_badges_n++];
    b->box = lv_obj_create(parent);
    b->lab = lv_label_create(b->box);
    b->tone = tone;
    b->applied_ok = false;
    badge_apply(b);
    set_text(b->lab, text);
    return b;
}

static void badge_set(dp_badge_t *b, const char *text, int tone)
{
    if (b == NULL) {
        return;
    }
    b->tone = tone;
    badge_apply(b);
    set_text(b->lab, text);
}

static void ctl_cb(lv_event_t *e);
static void kv_cb(lv_event_t *e);

static dp_ctl_t *ctl_make(lv_obj_t *parent, uint8_t kind, uint16_t action, uint8_t index)
{
    if (s_ctls_n >= DP_CTL_MAX) {
        return NULL;
    }
    dp_ctl_t *c = &s_ctls[s_ctls_n++];
    memset(c, 0, sizeof(*c));
    c->kind = kind;
    c->action = action;
    c->index = index;

    lv_obj_t *o = lv_obj_create(parent);
    c->obj = o;
    lv_obj_set_style_margin_all(o, 0, 0);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, ctl_cb, LV_EVENT_CLICKED, c);

    if (kind == CSK_BTN) {
        lv_obj_set_size(o, LV_PCT(100), 48);
        lv_obj_set_style_bg_color(o, D_CARD2, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_pad_all(o, 0, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    } else if (kind == CSK_TOGGLE) {
        lv_obj_set_size(o, LV_PCT(100), 48);
        lv_obj_set_style_bg_color(o, D_CARD2, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_pad_hor(o, 12, 0);
        lv_obj_set_style_pad_ver(o, 6, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(o, 8, 0);
    } else if (kind == CSK_BANNER) {
        lv_obj_set_size(o, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(o, D_NOTICE_BG, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_pad_hor(o, 10, 0);
        lv_obj_set_style_pad_ver(o, 7, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(o, 7, 0);
        if (s_banners_n < DP_BANNER_MAX) {
            s_banners[s_banners_n++] = o;
        }
    } else { // CSK_BACK
        lv_obj_set_size(o, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
        lv_obj_set_style_bg_opa(o, 0, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_pad_all(o, 0, 0);
        lv_obj_set_style_pad_right(o, 8, 0);
        lv_obj_set_style_pad_column(o, 3, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    return c;
}

static void ctl_apply_f(dp_ctl_t *c, bool force)
{
    if (c == NULL || c->obj == NULL) {
        return;
    }
    const uint8_t key = c->kind == CSK_BTN
                            ? (uint8_t)((c->disabled ? 1u : 0u) | (((c->primary || c->active) && !c->disabled) ? 2u : 0u))
                            : 0u;
    if (!force && c->applied_ok && c->applied_key == key) {
        return;
    }
    if (c->kind == CSK_BTN) {
        const bool amber = (c->primary || c->active) && !c->disabled;
        const lv_color_t bg = amber ? D_ACTION : D_CARD2;
        const uint8_t fgc = c->disabled ? CR_TEXT2 : (amber ? CR_ON_ACTION : CR_TEXT);
        lv_obj_set_style_bg_color(c->obj, bg, 0);
        lv_obj_set_style_bg_opa(c->obj, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c->obj, 0, 0);
        lv_obj_set_style_opa(c->obj, LV_OPA_COVER, 0);
        if (c->mlab != NULL) {
            lbl_style(c->mlab, FR_BTN, fgc);
        }
    } else if (c->kind == CSK_TOGGLE) {
        lv_obj_set_style_bg_color(c->obj, D_CARD2, 0);
        lv_obj_set_style_bg_opa(c->obj, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c->obj, 0, 0);
        lv_obj_set_style_opa(c->obj, LV_OPA_COVER, 0);
    } else if (c->kind == CSK_BANNER) {
        lv_obj_set_style_bg_color(c->obj, D_NOTICE_BG, 0);
        lv_obj_set_style_bg_opa(c->obj, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c->obj, 0, 0);
        lv_obj_set_style_opa(c->obj, LV_OPA_COVER, 0);
    } else if (c->kind == CSK_BACK) {
        lv_obj_set_style_bg_opa(c->obj, 0, 0);
        lv_obj_set_style_border_width(c->obj, 0, 0);
    }
    c->applied_key = key;
    c->applied_ok = true;
}

static void ctl_apply(dp_ctl_t *c)
{
    ctl_apply_f(c, false);
}

static lv_obj_t *s_sym_objs[16];
static uint8_t s_sym_cr[16];
static uint16_t s_sym_n;
static lv_obj_t *s_dots[24];
static uint16_t s_dots_n;

static lv_obj_t *sym_icon_make(lv_obj_t *parent, const char *sym, const lv_font_t *font, uint8_t cr, uint16_t w)
{
    lv_obj_t *ic = desk_symbol_create(parent, sym, font, cr_color(cr));
    if (w > 0u) {
        lv_obj_set_width(ic, w);
        lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_set_clickable(ic, false);
    if (s_sym_n < 16u) {
        s_sym_objs[s_sym_n] = ic;
        s_sym_cr[s_sym_n] = cr;
        s_sym_n++;
    }
    return ic;
}

static dp_ctl_t *back_head_make(lv_obj_t *page, const char *back_text, const char *meta_text,
                                dp_lbl_t **back_lab_out, dp_lbl_t **meta_out)
{
    lv_obj_t *head = clear_obj(page, false);
    lv_obj_set_size(head, LV_PCT(100), DESK_PAGE_HEAD_H);
    lv_obj_set_style_pad_hor(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_top(head, 0, 0);
    lv_obj_set_style_pad_bottom(head, 0, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    dp_ctl_t *b = ctl_make(head, CSK_BACK, ACT_NONE, 0);
    (void)sym_icon_make(b->obj, LV_SYMBOL_LEFT, &lv_font_montserrat_16, CR_ACCENT, 16);
    dp_lbl_t *bl = lbl_make(b->obj, back_text, FR_BACK, CR_ACCENT, CLIP_CLIP);
    if (back_lab_out != NULL) {
        *back_lab_out = bl;
    }

    dp_lbl_t *meta = lbl_make(head, meta_text, FR_META, CR_TEXT2, CLIP_CLIP);
    if (meta != NULL) {
        lv_obj_set_style_margin_top(meta->lab, 0, 0);
    }
    *meta_out = meta;
    return b;
}


static dp_kv_t *kv_make(lv_obj_t *parent, uint16_t pad_v, uint16_t min_h, bool is_last,
                        bool clickable, uint16_t action, uint8_t index)
{
    if (s_kvs_n >= DP_KV_MAX) {
        return NULL;
    }
    dp_kv_t *kv = &s_kvs[s_kvs_n++];
    memset(kv, 0, sizeof(*kv));
    kv->action = action;
    kv->index = index;
    kv->enabled = clickable;
    kv->clickable = clickable;

    lv_obj_t *r = clear_obj(parent, false);
    kv->row = r;
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(r, min_h, 0);
    lv_obj_set_style_pad_ver(r, pad_v, 0);
    lv_obj_set_style_pad_column(r, 10, 0);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_border_color(r, D_LINE, 0);
    lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(r, is_last ? 0 : 1, 0);
    lv_obj_set_clickable(r, clickable);
    if (clickable) {
        lv_obj_add_event_cb(r, kv_cb, LV_EVENT_CLICKED, kv);
    }

    kv->k = lbl_make(r, "", FR_KV, CR_TEXT2, CLIP_DOT);
    kv->v = lbl_make(r, "", FR_KV_B, CR_TEXT, CLIP_DOT);
    if (kv->k != NULL) {
        lv_obj_set_style_min_height(kv->k->lab, 18, 0);
    }
    if (kv->v != NULL) {
        lv_obj_set_style_min_height(kv->v->lab, 18, 0);
    }
    if (kv->k != NULL) {
        lv_obj_set_width(kv->k->lab, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(kv->k->lab, 0);
    }
    if (kv->v != NULL) {
        lv_obj_set_width(kv->v->lab, 0);
        lv_obj_set_flex_grow(kv->v->lab, 1);
        lv_obj_set_style_text_align(kv->v->lab, LV_TEXT_ALIGN_RIGHT, 0);
    }
    return kv;
}

static void bullet_row_make(lv_obj_t *parent, const char *text, int32_t mt)
{
    lv_obj_t *r = clear_obj(parent, false);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, LV_SIZE_CONTENT);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_margin_top(r, mt, 0);
    lv_obj_set_style_pad_column(r, 7, 0);
    lv_obj_t *dot = clear_obj(r, false);
    lv_obj_set_size(dot, 5, 5);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, D_INFO_TEXT, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    if (s_dots_n < 24u) {
        s_dots[s_dots_n++] = dot;
    }
    lv_obj_set_style_margin_top(dot, 7, 0);
    dp_lbl_t *l = lbl_make(r, text, FR_LINE, CR_TEXT, CLIP_WRAP);
    if (l != NULL) {
        lv_obj_set_width(l->lab, 0);
        lv_obj_set_flex_grow(l->lab, 1);
        lv_obj_set_style_min_height(l->lab, 19, 0);
    }
}

static lv_obj_t *btn_row2_make(lv_obj_t *parent, int32_t mt, dp_ctl_t **b0, dp_ctl_t **b1,
                               const char *t0, const char *t1, bool p0, bool p1,
                               uint16_t a0, uint16_t a1)
{
    lv_obj_t *row = clear_obj(parent, false);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 48);
    lv_obj_set_style_margin_top(row, mt, 0);
    lv_obj_set_style_pad_column(row, 10, 0);
    *b0 = ctl_make(row, CSK_BTN, a0, 0);
    *b1 = ctl_make(row, CSK_BTN, a1, 0);
    if (*b0 != NULL) {
        lv_obj_set_width((*b0)->obj, 0);
        lv_obj_set_flex_grow((*b0)->obj, 1);
        (*b0)->primary = p0;
        (*b0)->mlab = lbl_make((*b0)->obj, t0, FR_BTN, p0 ? CR_ON_ACTION : CR_TEXT, CLIP_CLIP);
    }
    if (*b1 != NULL) {
        lv_obj_set_width((*b1)->obj, 0);
        lv_obj_set_flex_grow((*b1)->obj, 1);
        (*b1)->primary = p1;
        (*b1)->mlab = lbl_make((*b1)->obj, t1, FR_BTN, p1 ? CR_ON_ACTION : CR_TEXT, CLIP_CLIP);
    }
    ctl_apply(*b0);
    ctl_apply(*b1);
    return row;
}

static lv_obj_t *progress_bar_make(lv_obj_t *parent, int32_t mt)
{
    if (s_bars_n >= DP_BAR_MAX) {
        return NULL;
    }
    lv_obj_t *track = clear_obj(parent, false);
    lv_obj_set_width(track, LV_PCT(100));
    lv_obj_set_height(track, 5);
    lv_obj_set_style_radius(track, 3, 0);
    lv_obj_set_style_bg_color(track, D_CARD2, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_top(track, mt, 0);
    lv_obj_t *fill = clear_obj(track, false);
    lv_obj_set_height(fill, 5);
    lv_obj_set_style_radius(fill, 3, 0);
    lv_obj_set_style_bg_color(fill, D_SYNC, 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    lv_obj_set_width(fill, LV_PCT(0));
    s_bar_tracks[s_bars_n] = track;
    s_bar_fills[s_bars_n] = fill;
    s_bar_last_pct[s_bars_n] = 0xFFu;
    s_bars_n++;
    return track;
}

static void bar_set_pct(lv_obj_t *track, uint32_t pct)
{
    if (track == NULL || s_bars_n == 0u) {
        return;
    }
    for (uint16_t i = 0u; i < s_bars_n; ++i) {
        if (s_bar_tracks[i] == track && s_bar_fills[i] != NULL) {
            const int32_t w = (int32_t)(pct > 100u ? 100u : pct);
            if (s_bar_last_pct[i] != (uint8_t)w) {
                lv_obj_set_width(s_bar_fills[i], LV_PCT(w));
                s_bar_last_pct[i] = (uint8_t)w;
            }
            return;
        }
    }
}

// ---------- 页面状态与静态句柄 ----------

enum {
    DP_TEST_INTRO = 0,
    DP_TEST_RUNNING = 1,
    DP_TEST_REPORT = 2,
};

typedef struct {
    uint32_t remain_s;
    uint32_t elapsed_s;
    uint32_t eff_off_s;
    uint32_t lit_s;
    uint32_t total_s;
    uint16_t vbat_now_mv;
    uint16_t steady_start_mv;
    uint16_t vbat_end_mv;
    int32_t pct_start;
    int32_t pct_end;
    uint8_t status; // pwrw_test_status_t
    bool stopped;
    char end_reason[8];
    char csv_name[24];
    bool ols_valid;
    pwrw_test_report_t ols;
    uint8_t reason;        // pwrw_test_reason_t
    uint8_t test_status;   // pwrw_test_status_t
} dp_test_fields_t;

typedef struct {
    int view; // DP_TEST_*
    bool running;
    uint8_t dur_min;
    bool sim_frozen;
    uint32_t sim_start_ms;
    dp_test_fields_t cur;
    bool has_last_report;
    dp_test_fields_t last;
    char last_slope_text[24];
    bool viewing_last;
    bool backend_finishing;
    bool last_incomplete;
    bool ev_init;
    uint32_t seen_report_ev;
    uint32_t seen_cancel_ev;
    uint32_t seen_error_ev;
} dp_test_model_t;

enum {
    DP_EXP_CONFIRM = 0,
    DP_EXP_RUNNING = 1,
    DP_EXP_DONE = 2,
    DP_EXP_PARTIAL = 3,
};

typedef struct {
    lv_obj_t *root;
    lv_obj_t *head;
    lv_obj_t *body;
    dp_ctl_t *back;
    dp_lbl_t *back_lab;
    dp_lbl_t *meta;
} dp_head_body_t;

typedef struct {
    dp_head_body_t hb;
    dp_ctl_t *banner;
    dp_lbl_t *banner_lab;
    lv_obj_t *banner_icon;
    lv_obj_t *hero;
    dp_lbl_t *hero_left;
    dp_lbl_t *hero_right;
    dp_lbl_t *hero_big;
    dp_lbl_t *hero_state;
    dp_lbl_t *hero_sub;
    dp_ctl_t *btn_test;
    dp_ctl_t *btn_exp;
    lv_obj_t *health;
    dp_lbl_t *health_title;
    dp_badge_t *health_badge;
    dp_lbl_t *health_l1;
    dp_lbl_t *health_l2;
    dp_ctl_t *hint;
    dp_lbl_t *hint_l;
    dp_lbl_t *hint_r;
    lv_obj_t *after_box;
    dp_lbl_t *t1;
    dp_lbl_t *t2;
    lv_obj_t *boots_panel;
    dp_kv_t *boot_kv[3];
    lv_obj_t *volt_panel;
    dp_kv_t *volt_kv[4];
    dp_lbl_t *volt_note;
    dp_lbl_t *bottom_note;
} dp_home_ui_t;

typedef struct {
    dp_head_body_t hb;
    lv_obj_t *p1;
    dp_lbl_t *title;
    dp_badge_t *badge;
    dp_lbl_t *desc;
    lv_obj_t *p2;
    dp_kv_t *kv[4];
    dp_lbl_t *note;
    dp_ctl_t *btn_ack;
    dp_ctl_t *btn_exp;
} dp_rev_ui_t;

typedef struct {
    dp_head_body_t hb;
    lv_obj_t *intro_box;
    dp_ctl_t *intro_banner;
    dp_lbl_t *intro_banner_lab;
    lv_obj_t *rule_panel;
    dp_lbl_t *dur_title;
    lv_obj_t *dur_row;
    dp_ctl_t *dur_btns[3];
    dp_lbl_t *dur_labels[3];
    dp_ctl_t *start_btn;
    dp_ctl_t *last_row;
    dp_lbl_t *last_val;

    lv_obj_t *run_box;
    lv_obj_t *run_hero;
    lv_obj_t *run_top;
    dp_lbl_t *run_top_l;
    dp_badge_t *run_badge;
    dp_lbl_t *run_big;
    dp_lbl_t *run_sub;
    lv_obj_t *run_bar;
    lv_obj_t *run_panel;
    dp_kv_t *run_kv[3];
    dp_lbl_t *run_note;
    dp_ctl_t *run_cancel;
    dp_ctl_t *run_finish;

    lv_obj_t *rep_box;
    dp_ctl_t *rep_banner;
    dp_lbl_t *rep_banner_lab;
    lv_obj_t *rep_panel;
    dp_lbl_t *rep_title;
    dp_badge_t *rep_badge;
    dp_lbl_t *rep_metric;
    dp_lbl_t *rep_cap;
    lv_obj_t *rep_kv_box;
    dp_kv_t *rep_kv[4];
    dp_ctl_t *rep_again;
    dp_ctl_t *rep_done;
    dp_lbl_t *rep_note;
} dp_test_ui_t;

typedef struct {
    dp_head_body_t hb;
    lv_obj_t *confirm_box;
    dp_ctl_t *c_banner;
    dp_lbl_t *c_banner_lab;
    lv_obj_t *c_panel;
    dp_lbl_t *c_path;
    dp_ctl_t *c_toggle;
    dp_lbl_t *c_tog_val;
    dp_ctl_t *c_start;
    dp_lbl_t *c_note;

    lv_obj_t *run_box;
    lv_obj_t *run_hero;
    lv_obj_t *run_top;
    dp_lbl_t *run_top_l;
    dp_badge_t *run_badge;
    dp_lbl_t *run_big;
    dp_lbl_t *run_sub;
    lv_obj_t *run_bar;
    lv_obj_t *run_panel;
    dp_lbl_t *run_l1;
    dp_lbl_t *run_l2;
    dp_ctl_t *run_cancel;

    lv_obj_t *done_box;
    lv_obj_t *d_panel;
    dp_badge_t *d_badge;
    dp_lbl_t *d_path;
    dp_kv_t *d_kv[3];
    dp_lbl_t *d_note;
    dp_ctl_t *d_again;
    dp_ctl_t *d_done;

    lv_obj_t *part_box;
    lv_obj_t *p_panel;
    dp_lbl_t *p_desc;
    dp_badge_t *p_badge;
    dp_kv_t *p_kv[2];
    dp_lbl_t *p_path;
    dp_ctl_t *p_again;
    dp_ctl_t *p_done;
} dp_exp_ui_t;

static dp_home_ui_t s_hu;
static dp_rev_ui_t s_ru;
static dp_test_ui_t s_tu;
static dp_exp_ui_t s_eu;

static dp_test_model_t s_test;
static pwrw_review_input_t s_rev_in_ov;
static bool s_rev_has_ov;

static bool s_exp_from_settings;
static int s_exp_stage = DP_EXP_CONFIRM;
static bool s_redact_names = true;
static bool s_exp_cancel_pending_ui;
static bool s_exp_started_by_ui;
static char s_exp_error_banner[96];
static char s_preview_dir[56];

static desk_page_t s_prev_cur = DESK_PAGE_HOME;
static uint8_t s_home_scroll_cmd; // 0 无 / 1 顶 / 2 底
static bool s_created;

static DPWR_EXT_RAM pwrw_bridge_snapshot_t s_snap;
static DPWR_EXT_RAM pwrw_bridge_snapshot_t s_card_snap;

static desk_page_t s_card_target = DESK_PAGE_PWR;

// ---------- 通用页头/滚动体/行辅助 ----------

static lv_obj_t *body_scroll_make(lv_obj_t *page)
{
    lv_obj_t *b = clear_obj(page, true);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_height(b, 0);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_scrollable(b, true);
    lv_obj_set_scroll_dir(b, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(b, LV_SCROLLBAR_MODE_OFF);
    // 滚动体作为非按钮卡片/文本区域的命中背景（子级按钮仍优先命中），避免命中外层不可滚动页根导致父链跳过本滚动体。
    lv_obj_set_clickable(b, true);
    return b;
}

static lv_obj_t *row_full(lv_obj_t *parent, int32_t h, int32_t mt)
{
    lv_obj_t *r = clear_obj(parent, false);
    lv_obj_set_width(r, LV_PCT(100));
    if (h > 0) {
        lv_obj_set_height(r, h);
    } else {
        lv_obj_set_height(r, LV_SIZE_CONTENT);
    }
    lv_obj_set_style_margin_top(r, mt, 0);
    return r;
}

static void center_lbl(dp_lbl_t *l)
{
    if (l != NULL) {
        lv_obj_set_width(l->lab, LV_PCT(100));
        lv_obj_set_style_text_align(l->lab, LV_TEXT_ALIGN_CENTER, 0);
    }
}

static void banner_setup(lv_obj_t *box, dp_lbl_t **lab_out, lv_obj_t **icon_out)
{
    lv_obj_t *ic = sym_icon_make(box, LV_SYMBOL_WARNING, &lv_font_montserrat_16, CR_NOTICE, 16);
    (void)ic;
    dp_lbl_t *l = lbl_make(box, "", FR_LINE, CR_NOTICE, CLIP_WRAP);
    if (l != NULL) {
        lv_obj_set_width(l->lab, 0);
        lv_obj_set_flex_grow(l->lab, 1);
        lv_obj_set_style_min_height(l->lab, 18, 0);
    }
    *lab_out = l;
    if (icon_out != NULL) {
        *icon_out = ic;
    }
}

static void fmt_mv3(uint16_t mv, char *out, size_t cap)
{
    (void)snprintf(out, cap, "%u.%03u", (unsigned)(mv / 1000u), (unsigned)(mv % 1000u));
}

static size_t fmt_supply_dur_pretty(uint32_t sec, char *out, size_t cap)
{
    const uint32_t h = sec / 3600u;
    const uint32_t m = (sec % 3600u) / 60u;
    const uint32_t s = sec % 60u;
    int n;
    if (h > 0u) {
        n = m > 0u ? snprintf(out, cap, "%u 小时 %u 分", (unsigned)h, (unsigned)m)
                   : snprintf(out, cap, "%u 小时", (unsigned)h);
    } else if (sec < 60u) {
        n = snprintf(out, cap, "%u 秒", (unsigned)sec);
    } else {
        n = s > 0u ? snprintf(out, cap, "%u 分 %u 秒", (unsigned)(sec / 60u), (unsigned)s)
                   : snprintf(out, cap, "%u 分钟", (unsigned)m);
    }
    return n > 0 ? (size_t)n : 0u;
}

// ---------- 主页构建与渲染 ----------

static void build_home(lv_obj_t *page)
{
    memset(&s_hu, 0, sizeof(s_hu));
    s_hu.hb.root = page;
    s_hu.hb.back = back_head_make(page, "小组件", "电源与诊断", NULL, &s_hu.hb.meta);
    s_hu.hb.back->action = ACT_BACK_WIDGETS;
    s_hu.hb.head = lv_obj_get_parent(s_hu.hb.back->obj);
    s_hu.hb.body = body_scroll_make(page);

    s_hu.banner = ctl_make(s_hu.hb.body, CSK_BANNER, ACT_OPEN_REVIEW_UNREAD, 0);
    banner_setup(s_hu.banner->obj, &s_hu.banner_lab, &s_hu.banner_icon);
    set_hidden(s_hu.banner->obj, true);

    s_hu.hero = panel_make(s_hu.hb.body, 14, 11, 0);
    lv_obj_set_flex_align(s_hu.hero, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *top = row_full(s_hu.hero, 18, 0);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_hu.hero_left = lbl_make(top, "当前电量", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    s_hu.hero_right = lbl_make(top, "", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    s_hu.hero_big = lbl_make(s_hu.hero, "93%", FR_NUM36, CR_GREEN, CLIP_CLIP);
    lv_obj_set_style_margin_top(s_hu.hero_big->lab, 0, 0);
    lv_obj_set_style_min_height(s_hu.hero_big->lab, 38, 0);
    center_lbl(s_hu.hero_big);
    s_hu.hero_state = lbl_make(s_hu.hero, "电池供电中", FR_HERO_STATE, CR_TEXT, CLIP_CLIP);
    lv_obj_set_style_margin_top(s_hu.hero_state->lab, 2, 0);
    center_lbl(s_hu.hero_state);
    s_hu.hero_sub = lbl_make(s_hu.hero, "", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    lv_obj_set_style_margin_top(s_hu.hero_sub->lab, 3, 0);
    center_lbl(s_hu.hero_sub);

    btn_row2_make(s_hu.hb.body, 4, &s_hu.btn_test, &s_hu.btn_exp, "待机体检", "导出诊断",
                  true, false, ACT_OPEN_TEST_INTRO, ACT_OPEN_EXPORT_PWR);

    s_hu.health = panel_make(s_hu.hb.body, 12, 8, 6);
    lv_obj_t *hh = row_full(s_hu.health, 24, 0);
    lv_obj_set_flex_align(hh, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_hu.health_title = lbl_make(hh, "供电健康", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    s_hu.health_badge = badge_make(hh, "正常", 1);
    s_hu.health_l1 = lbl_make(s_hu.health, "", FR_LINE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_style_margin_top(s_hu.health_l1->lab, 4, 0);
    lv_obj_set_width(s_hu.health_l1->lab, LV_PCT(100));
    s_hu.health_l2 = lbl_make(s_hu.health, "", FR_LINE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_style_margin_top(s_hu.health_l2->lab, 4, 0);
    lv_obj_set_width(s_hu.health_l2->lab, LV_PCT(100));

    s_hu.hint = ctl_make(s_hu.hb.body, CSK_TOGGLE, ACT_SCROLL_BOTTOM, 0);
    lv_obj_set_style_margin_top(s_hu.hint->obj, 4, 0);
    s_hu.hint_l = lbl_make(s_hu.hint->obj, "最近开关机与电压温度", FR_LINE, CR_TEXT, CLIP_CLIP);
    s_hu.hint_r = lbl_make(s_hu.hint->obj, "下滑查看 ›", FR_KV, CR_TEXT2, CLIP_CLIP);

    s_hu.after_box = clear_obj(s_hu.hb.body, true);
    lv_obj_set_width(s_hu.after_box, LV_PCT(100));
    lv_obj_set_height(s_hu.after_box, LV_SIZE_CONTENT);

    s_hu.t1 = lbl_make(s_hu.after_box, "最近开关机与复位", FR_SECTION, CR_TEXT2, CLIP_CLIP);
    if (s_hu.t1 != NULL) {
        lv_obj_set_style_margin_top(s_hu.t1->lab, 18, 0);
        lv_obj_set_width(s_hu.t1->lab, LV_PCT(100));
    }
    s_hu.boots_panel = panel_make(s_hu.after_box, 12, 6, 6);
    for (uint8_t i = 0u; i < 3u; ++i) {
        s_hu.boot_kv[i] = kv_make(s_hu.boots_panel, 3, 24, i == 2u, true, ACT_OPEN_REVIEW_ROW, i);
    }

    s_hu.t2 = lbl_make(s_hu.after_box, "电压与温度", FR_SECTION, CR_TEXT2, CLIP_CLIP);
    if (s_hu.t2 != NULL) {
        lv_obj_set_style_margin_top(s_hu.t2->lab, 10, 0);
        lv_obj_set_width(s_hu.t2->lab, LV_PCT(100));
    }
    s_hu.volt_panel = panel_make(s_hu.after_box, 12, 10, 6);
    for (uint8_t i = 0u; i < 4u; ++i) {
        static const char *const vkeys[4] = {"电池电压", "USB 输入", "系统电压", "PMIC 芯片温度"};
        s_hu.volt_kv[i] = kv_make(s_hu.volt_panel, 3, 24, i == 3u, false, ACT_NONE, i);
        lbl_text(s_hu.volt_kv[i]->k, vkeys[i]);
    }
    s_hu.volt_note = lbl_make(s_hu.volt_panel, "", FR_NOTE, CR_TEXT2, CLIP_WRAP);
    if (s_hu.volt_note != NULL) {
        lv_obj_set_style_margin_top(s_hu.volt_note->lab, 8, 0);
        lv_obj_set_width(s_hu.volt_note->lab, LV_PCT(100));
    }
    lbl_text(s_hu.volt_note, "电压与芯片温度正常每 30 秒更新一次（打开本页会请求后台补采一次），不是每秒瞬时值。");

    s_hu.bottom_note = lbl_make(s_hu.after_box,
                                "芯片温度不代表电池或环境温度\n本机无电池电流与有效电池温度读数 · 不预测剩余续航",
                                FR_NOTE, CR_TEXT2, CLIP_WRAP);
    if (s_hu.bottom_note != NULL) {
        lv_obj_set_width(s_hu.bottom_note->lab, LV_PCT(100));
        lv_obj_set_style_text_align(s_hu.bottom_note->lab, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_margin_top(s_hu.bottom_note->lab, 8, 0);
        lv_obj_set_style_text_line_space(s_hu.bottom_note->lab, 4, 0);
        lv_obj_set_style_margin_bottom(s_hu.bottom_note->lab, 4, 0);
    }
}

static DPWR_EXT_RAM pwrw_review_input_t s_row_in[3];
static DPWR_EXT_RAM pwrw_review_result_t s_row_res[3];
static char s_row_right[3][40];
static bool s_row_click[3];
static uint32_t s_row_cnt;

static void home_rows_model(const pwrw_bridge_snapshot_t *s)
{
    uint32_t n = s->recent_count < 3u ? s->recent_count : 3u;
    s_row_cnt = n;
    for (uint32_t i = 0u; i < 3u; ++i) {
        s_row_click[i] = false;
        s_row_right[i][0] = '\0';
        memset(&s_row_in[i], 0, sizeof(s_row_in[i]));
        if (i >= n) {
            continue;
        }
        const pwrw_recent_boot_t *r = &s->recent[i];
        pwrw_review_input_t *in = &s_row_in[i];
        in->seq = r->seq;
        in->reset_reason = r->reset_reason;
        in->rtc_valid = r->rtc_valid;
        in->boot_rtc_epoch_s = r->rtc_local_epoch_s;
        copy_cap(in->time_label, sizeof(in->time_label), r->time_label);
        in->cur_vbat_valid = (r->battery_pct != 0xFFu && r->battery_pct <= 100u);
        in->cur_vbat_mv = r->vbat_mv;
        in->cur_pct = r->battery_pct;
        in->cur_vbus_good = (r->reset_reason == PWRW_RESET_USB) || s->pwr.vbus_present;
        in->cur_vbus_mv = (s->pwr.diag_valid && s->pwr.diag.vbus_mv > 0u)
                              ? s->pwr.diag.vbus_mv
                              : (r->reset_reason == PWRW_RESET_USB ? 4960u : 0u);
        in->expected_manual_poweroff = (r->cls == PWRW_REVIEW_NORMAL);
        pwrw_review_classify(in, &s_row_res[i]);

        if (i == 0u && s->review_ready) {
            s_row_in[i] = s->review_in;
        }
        const bool click = r->detail_available &&
                           (r->cls == PWRW_REVIEW_LOSS || r->cls == PWRW_REVIEW_LOWVOLT ||
                            r->cls == PWRW_REVIEW_PANIC || r->cls == PWRW_REVIEW_USB);
        s_row_click[i] = click;
        if (click && r->cls == PWRW_REVIEW_USB) {
            copy_cap(s_row_right[i], sizeof(s_row_right[i]), "USB 复位 · 点按查看原因");
        } else if (r->type_label[0] != '\0') {
            copy_cap(s_row_right[i], sizeof(s_row_right[i]), r->type_label);
        } else {
            copy_cap(s_row_right[i], sizeof(s_row_right[i]), "重启（原因未确认）");
        }
    }
}

static void render_home(const pwrw_bridge_snapshot_t *s)
{
    const bool known = s->supply_in.pct_known && s->pwr.pct_known;
    const uint8_t pct = s->supply_in.pct <= 100u ? s->supply_in.pct : s->pwr.ui_pct;
    const bool low = known && pct < PWRW_LOW_PCT_DISPLAY && s->supply_mode == PWRW_SUPPLY_BATTERY;

    if (s->has_unread_review) {
        char sub[40], desc[64], line[96];
        pwrw_review_card_text(&s->review_in, &s->review_res, sub, sizeof(sub), desc, sizeof(desc));
        (void)snprintf(line, sizeof(line), "新记录：%s ›", sub);
        lbl_text(s_hu.banner_lab, line);
        s_hu.banner->action = ACT_OPEN_REVIEW_UNREAD;
        s_hu.banner->disabled = false;
        lv_obj_set_clickable(s_hu.banner->obj, true);
        set_hidden(s_hu.banner->obj, false);
        set_mt(s_hu.hero, 4);
    } else if (s->health == PWRW_HEALTH_FAIL) {
        lbl_text(s_hu.banner_lab, "供电保护异常 · 当前读数可能不准，建议导出诊断");
        s_hu.banner->action = ACT_NONE;
        s_hu.banner->disabled = true;
        lv_obj_set_clickable(s_hu.banner->obj, false);
        set_hidden(s_hu.banner->obj, false);
        set_mt(s_hu.hero, 4);
    } else {
        set_hidden(s_hu.banner->obj, true);
        set_mt(s_hu.hero, 0);
    }

    lbl_text(s_hu.hero_left, "当前电量");
    char tbuf[32];
    if (known) {
        (void)snprintf(tbuf, sizeof(tbuf), "更新于 %u 秒前", (unsigned)(s->pwr.sample_age_ms / 1000u));
    } else {
        (void)snprintf(tbuf, sizeof(tbuf), "采样异常");
    }
    lbl_text(s_hu.hero_right, tbuf);

    if (known) {
        (void)snprintf(tbuf, sizeof(tbuf), "%u%%", (unsigned)pct);
    } else {
        (void)snprintf(tbuf, sizeof(tbuf), "--%%");
    }
    lbl_text(s_hu.hero_big, tbuf);
    lbl_style(s_hu.hero_big, FR_NUM36, low ? CR_NOTICE : CR_GREEN);

    if (!known) {
        lbl_text(s_hu.hero_state, "电量读数暂不可用");
        lbl_text(s_hu.hero_sub, "后台自动重试采样，恢复前不显示估算值");
        lbl_style(s_hu.hero_sub, FR_CALLOUT, CR_TEXT2);
    } else {
        char dur[32], line[128];
        (void)fmt_supply_dur_pretty(s->interval_duration_s, dur, sizeof(dur));
        if (s->supply_mode == PWRW_SUPPLY_CHARGING) {
            lbl_text(s_hu.hero_state, "USB 充电中");
            (void)snprintf(line, sizeof(line), "本次充电已持续 %s", dur);
        } else if (s->supply_mode == PWRW_SUPPLY_USB_FULL) {
            lbl_text(s_hu.hero_state, "USB 供电 · 电池已满");
            (void)snprintf(line, sizeof(line), "已接 USB %s · 满充保护停充，正在用 USB 供电", dur);
        } else if (s->supply_mode == PWRW_SUPPLY_USB_IDLE) {
            lbl_text(s_hu.hero_state, "USB 供电 · 暂未充电");
            (void)snprintf(line, sizeof(line), "已接 USB %s · 当前未向电池充电", dur);
        } else {
            lbl_text(s_hu.hero_state, "电池供电中");
            (void)snprintf(line, sizeof(line), "本次使用电池 %s", dur);
        }
        if (low) {
            lbl_text(s_hu.hero_sub, "请接电源充电 · 低于 10% 停录 · 低电不测体检");
            lbl_style(s_hu.hero_sub, FR_CALLOUT, CR_NOTICE);
        } else {
            lbl_text(s_hu.hero_sub, line);
            lbl_style(s_hu.hero_sub, FR_CALLOUT, CR_TEXT2);
        }
    }

    // 主页「待机体检」按钮禁用：PLAN §5（未充电 <20% / 未知 / 录音中），UX §G 实色禁用样式
    const bool t_block = s->rec_busy || !known || (!s->pwr.charging && pct < PWRW_TEST_GATE_MIN_PCT);
    s_hu.btn_test->disabled = t_block;
    ctl_apply(s_hu.btn_test);

    // 健康卡四档
    set_min_h(s_hu.health_l1->lab, 18);
    set_min_h(s_hu.health_l2->lab, 18);
    char line1[64], line2[128], ago[24];
    (void)snprintf(ago, sizeof(ago), "%u 秒前", (unsigned)(s->pwr.sample_age_ms / 1000u));
    set_hidden(s_hu.health_l2->lab, false);
    lbl_style(s_hu.health_title, FR_PANEL_HEAD, CR_TEXT);
    lbl_style(s_hu.health_l1, FR_LINE, CR_TEXT2);
    set_pad_h(s_hu.health, 12);
    if (s->health == PWRW_HEALTH_UNKNOWN) {
        set_mt(s_hu.health, 6);
        set_pad_v(s_hu.health, 8);
        badge_set(s_hu.health_badge, "待确认", 0);
        lbl_text(s_hu.health_l1, "电源采样暂不可用，健康状态待确认");
        lbl_text(s_hu.health_l2, "建议稍后重试或导出诊断查看原始计数");
        set_mt(s_hu.health_l1->lab, 4);
    } else if (s->health == PWRW_HEALTH_RECOVERED) {
        set_mt(s_hu.health, 6);
        set_pad_v(s_hu.health, 8);
        badge_set(s_hu.health_badge, "已自愈", 2);
        if (s->pwr.rail_drift_events > 0u) {
            (void)snprintf(line1, sizeof(line1), "电压轨曾漂移 %u 次，已自动恢复",
                           (unsigned)s->pwr.rail_drift_events);
            (void)snprintf(line2, sizeof(line2), "总线瞬断自愈 %u 次 · 当前采样正常",
                           (unsigned)s->pwr.i2c_recover_ok);
        } else if (s->pwr.i2c_resync_fail > 0u) {
            (void)snprintf(line1, sizeof(line1), "%s", "总线曾波动已恢复 · 当前采样正常");
            (void)snprintf(line2, sizeof(line2), "此前发生 %u 次总线异常，均已自动恢复",
                           (unsigned)s->pwr.i2c_resync_fail);
        } else {
            (void)snprintf(line1, sizeof(line1), "%s", "电源配置已自动恢复");
            (void)snprintf(line2, sizeof(line2), "总线瞬断自愈 %u 次 · 当前采样正常",
                           (unsigned)s->pwr.i2c_recover_ok);
        }
        lbl_text(s_hu.health_l1, line1);
        lbl_text(s_hu.health_l2, line2);
        set_mt(s_hu.health_l1->lab, 4);
    } else if (s->health == PWRW_HEALTH_FAIL) {
        set_mt(s_hu.health, 4);
        set_pad_v(s_hu.health, 3);
        set_min_h(s_hu.health_l1->lab, 16);
        lbl_style(s_hu.health_title, FR_CALLOUT, CR_TEXT);
        badge_set(s_hu.health_badge, "需检查", 3);
        lbl_style(s_hu.health_l1, FR_CALLOUT, CR_TEXT2);
        lbl_text(s_hu.health_l1, "电压轨修复或总线重同步失败，读数可能不准");
        set_mt(s_hu.health_l1->lab, 2);
        set_hidden(s_hu.health_l2->lab, true);
    } else {
        set_mt(s_hu.health, 6);
        set_pad_v(s_hu.health, 8);
        badge_set(s_hu.health_badge, "正常", 1);
        lbl_text(s_hu.health_l1, "电压轨稳定 · 低电保护待命 · 落盘正常");
        if (s->pwr.i2c_recover_ok > 0u) {
            (void)snprintf(line2, sizeof(line2), "总线瞬时波动 %u 次均已自愈 · 更新于 %s",
                           (unsigned)s->pwr.i2c_recover_ok, ago);
        } else {
            (void)snprintf(line2, sizeof(line2), "后台自愈统计无异常 · 更新于 %s", ago);
        }
        lbl_text(s_hu.health_l2, line2);
        set_mt(s_hu.health_l1->lab, 4);
    }

    // 最近开关机 3 行
    home_rows_model(s);
    for (uint32_t i = 0u; i < 3u; ++i) {
        dp_kv_t *kv = s_hu.boot_kv[i];
        if (kv == NULL) {
            continue;
        }
        if (i < s_row_cnt && s->recent[i].valid) {
            lbl_text(kv->k, s->recent[i].time_label[0] != '\0' ? s->recent[i].time_label : "--");
            lbl_text(kv->v, s_row_right[i]);
            kv->enabled = s_row_click[i];
            set_hidden(kv->row, false);
        } else {
            kv->enabled = false;
            set_hidden(kv->row, false); // 原型固定 3 行展示位，缺数据时行文本 --（生产 history 恒 ≥3）
            lbl_text(kv->k, "--");
            lbl_text(kv->v, "--");
        }
    }

    // 电压与温度 4 行
    char mv[16];
    if (known || s->pwr.vbat_mv > 0u) {
        (void)pwrw_fmt_mv(s->pwr.vbat_mv, mv, sizeof(mv));
    } else {
        copy_cap(mv, sizeof(mv), "--");
    }
    lbl_text(s_hu.volt_kv[0]->v, mv);

    if (s->supply_mode == PWRW_SUPPLY_BATTERY || !s->supply_in.vbus_present) {
        lbl_text(s_hu.volt_kv[1]->v, "未连接");
    } else if (s->pwr.diag_valid && (s->pwr.diag.adc_valid_mask & DIAG_ADC_VALID_VBUS) != 0u) {
        (void)pwrw_fmt_mv(s->pwr.diag.vbus_mv, mv, sizeof(mv));
        lbl_text(s_hu.volt_kv[1]->v, mv);
    } else {
        lbl_text(s_hu.volt_kv[1]->v, "--");
    }

    if (s->pwr.diag_valid && s->pwr.diag.vsys_mv > 0u) {
        (void)pwrw_fmt_mv(s->pwr.diag.vsys_mv, mv, sizeof(mv));
        lbl_text(s_hu.volt_kv[2]->v, mv);
    } else {
        lbl_text(s_hu.volt_kv[2]->v, "--");
    }
    if (s->pwr.diag_valid && (s->pwr.diag.adc_valid_mask & DIAG_ADC_VALID_DIE) != 0u &&
        s->pwr.vbat_mv > 0u) {
        (void)snprintf(tbuf, sizeof(tbuf), "%.1f °C",
                       22.0 + (7274.0 - (double)s->pwr.diag.die_raw) / 20.0);
        lbl_text(s_hu.volt_kv[3]->v, tbuf);
    } else {
        lbl_text(s_hu.volt_kv[3]->v, "--");
    }
}

// ---------- 复盘详情页构建与渲染 ----------

static void build_review(lv_obj_t *page)
{
    memset(&s_ru, 0, sizeof(s_ru));
    s_ru.hb.root = page;
    s_ru.hb.back = back_head_make(page, "电源", "异常复盘", NULL, &s_ru.hb.meta);
    s_ru.hb.back->action = ACT_BACK_PWR;
    s_ru.hb.head = lv_obj_get_parent(s_ru.hb.back->obj);
    s_ru.hb.body = body_scroll_make(page);

    s_ru.p1 = panel_make(s_ru.hb.body, 12, 10, 0);
    lv_obj_t *head = row_full(s_ru.p1, 24, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head, 8, 0);
    s_ru.title = lbl_make(head, "", FR_TITLE16, CR_TEXT, CLIP_CLIP);
    if (s_ru.title != NULL) {
        lv_obj_set_width(s_ru.title->lab, 0);
        lv_obj_set_flex_grow(s_ru.title->lab, 1);
    }
    s_ru.badge = badge_make(head, "", 2);
    s_ru.desc = lbl_make(s_ru.p1, "", FR_LINE, CR_TEXT2, CLIP_WRAP);
    if (s_ru.desc != NULL) {
        lv_obj_set_style_margin_top(s_ru.desc->lab, 6, 0);
        lv_obj_set_width(s_ru.desc->lab, 392);
        lv_obj_set_style_min_height(s_ru.desc->lab, 36, 0);
        lv_obj_set_style_text_line_space(s_ru.desc->lab, 3, 0);
    }

    s_ru.p2 = panel_make(s_ru.hb.body, 12, 10, 8);
    for (uint8_t i = 0u; i < 4u; ++i) {
        s_ru.kv[i] = kv_make(s_ru.p2, 3, 24, i == 3u, false, ACT_NONE, i);
    }
    s_ru.note = lbl_make(s_ru.hb.body, "", FR_NOTE, CR_TEXT2, CLIP_CLIP);
    if (s_ru.note != NULL) {
        lv_obj_set_style_margin_top(s_ru.note->lab, 4, 0);
        lv_obj_set_width(s_ru.note->lab, LV_PCT(100));
    }

    btn_row2_make(s_ru.hb.body, 8, &s_ru.btn_ack, &s_ru.btn_exp, "知道了", "导出诊断",
                  false, true, ACT_REVIEW_ACK, ACT_OPEN_EXPORT_PWR);
}

static void render_review(const pwrw_bridge_snapshot_t *s)
{
    const pwrw_review_input_t *in;
    pwrw_review_result_t res;
    if (s_rev_has_ov) {
        in = &s_rev_in_ov;
    } else {
        in = &s->review_in;
    }
    if (!s_rev_has_ov && !s->review_ready) {
        // 防御：桥尚未就绪时构造最小可分类输入
        memset(&s_rev_in_ov, 0, sizeof(s_rev_in_ov));
        s_rev_in_ov.seq = 1u;
        s_rev_in_ov.reset_reason = PWRW_RESET_USB;
        in = &s_rev_in_ov;
    }
    pwrw_review_classify(in, &res);

    pwrw_review_view_t view;
    memset(&view, 0, sizeof(view));
    if (pwrw_review_build_view(in, &res, &view) != 0) {
        lbl_text(s_ru.title, "无异常复盘详情");
        lbl_text(s_ru.desc, "本次启动不属于异常复盘类，返回电源主页查看最近开关机记录。");
        badge_set(s_ru.badge, "正常", 1);
        lbl_text(s_ru.kv[0]->k, "发生时间");
        lbl_text(s_ru.kv[0]->v, in->time_label[0] != '\0' ? in->time_label : "--");
        for (uint8_t i = 1u; i < 4u; ++i) {
            lbl_text(s_ru.kv[i]->k, "");
            lbl_text(s_ru.kv[i]->v, "");
        }
        lbl_text(s_ru.note, "");
        return;
    }
    lbl_text(s_ru.title, view.title);
    lbl_text(s_ru.desc, view.desc);
    int btone = 2;
    if (view.badge_tone == PWRW_TONE_WARN) {
        btone = 2;
    } else if (view.badge_tone == PWRW_TONE_DANGER) {
        btone = 3;
    } else if (view.badge_tone == PWRW_TONE_BLUE) {
        btone = 4;
    }
    badge_set(s_ru.badge, view.badge_label, btone);
    for (uint8_t i = 0u; i < 4u; ++i) {
        lbl_text(s_ru.kv[i]->k, view.rows[i].key);
        lbl_text(s_ru.kv[i]->v, view.rows[i].val);
    }
    lbl_text(s_ru.note, view.note);
}

// ---------- 体检页构建与渲染 ----------

static void build_test(lv_obj_t *page)
{
    memset(&s_tu, 0, sizeof(s_tu));
    memset(&s_test, 0, sizeof(s_test));
    s_test.view = DP_TEST_INTRO;
    s_test.dur_min = 10u;
    s_test.has_last_report = false;
    copy_cap(s_test.last_slope_text, sizeof(s_test.last_slope_text), "-1.10 mV/min");

    s_tu.hb.root = page;
    s_tu.hb.back = back_head_make(page, "电源", "待机体检", NULL, &s_tu.hb.meta);
    s_tu.hb.back->action = ACT_BACK_PWR;
    s_tu.hb.head = lv_obj_get_parent(s_tu.hb.back->obj);
    s_tu.hb.body = body_scroll_make(page);

    // ---- intro ----
    s_tu.intro_box = clear_obj(s_tu.hb.body, true);
    lv_obj_set_width(s_tu.intro_box, LV_PCT(100));
    lv_obj_set_height(s_tu.intro_box, LV_SIZE_CONTENT);

    s_tu.intro_banner = ctl_make(s_tu.intro_box, CSK_BANNER, ACT_NONE, 0);
    banner_setup(s_tu.intro_banner->obj, &s_tu.intro_banner_lab, NULL);
    set_hidden(s_tu.intro_banner->obj, true);

    s_tu.rule_panel = panel_make(s_tu.intro_box, 12, 8, 0);
    lv_obj_t *rh = row_full(s_tu.rule_panel, 24, 0);
    lv_obj_set_flex_align(rh, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    (void)lbl_make(rh, "熄屏待机耗电自测", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    (void)badge_make(rh, "纯电池", 4);
    lv_obj_t *blist = clear_obj(s_tu.rule_panel, true);
    lv_obj_set_width(blist, LV_PCT(100));
    lv_obj_set_height(blist, LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(blist, 4, 0);
    bullet_row_make(blist, "拔 USB 熄屏静置，测电压变化率（非 mA）", 0);
    bullet_row_make(blist, "提醒照常响铃；提醒或开录发生自动结束", 2);
    bullet_row_make(blist, "熄屏与离页不中断 · 完成不自动亮屏", 2);

    s_tu.dur_title = lbl_make(s_tu.intro_box, "测试时长", FR_SECTION, CR_TEXT2, CLIP_CLIP);
    if (s_tu.dur_title != NULL) {
        lv_obj_set_style_margin_top(s_tu.dur_title->lab, 8, 0);
        lv_obj_set_width(s_tu.dur_title->lab, LV_PCT(100));
    }
    s_tu.dur_row = row_full(s_tu.intro_box, 48, 4);
    lv_obj_set_style_pad_column(s_tu.dur_row, 8, 0);
    static const uint16_t dur_m[3] = {5u, 10u, 20u};
    static const char *const dur_t[3] = {"5 分钟", "10 分钟", "20 分钟"};
    for (uint8_t i = 0u; i < 3u; ++i) {
        dp_ctl_t *b = ctl_make(s_tu.dur_row, CSK_BTN, ACT_TEST_DUR, (uint8_t)dur_m[i]);
        s_tu.dur_btns[i] = b;
        if (b != NULL) {
            lv_obj_set_width(b->obj, 0);
            lv_obj_set_flex_grow(b->obj, 1);
            b->mlab = lbl_make(b->obj, dur_t[i], FR_BTN, CR_TEXT, CLIP_CLIP);
        }
    }
    s_tu.start_btn = ctl_make(s_tu.intro_box, CSK_BTN, ACT_TEST_START, 0);
    if (s_tu.start_btn != NULL) {
        lv_obj_set_style_margin_top(s_tu.start_btn->obj, 8, 0);
        s_tu.start_btn->primary = true;
        s_tu.start_btn->mlab = lbl_make(s_tu.start_btn->obj, "开始测试", FR_BTN, CR_ON_ACTION, CLIP_CLIP);
    }
    s_tu.last_row = ctl_make(s_tu.intro_box, CSK_TOGGLE, ACT_TEST_LAST, 0);
    if (s_tu.last_row != NULL) {
        lv_obj_set_style_margin_top(s_tu.last_row->obj, 6, 0);
        (void)lbl_make(s_tu.last_row->obj, "上次体检报告", FR_LINE, CR_TEXT, CLIP_CLIP);
        s_tu.last_val = lbl_make(s_tu.last_row->obj, "-1.10 mV/min ›", FR_TOGGLE_B, CR_GREEN, CLIP_CLIP);
        set_hidden(s_tu.last_row->obj, true);
    }

    // ---- running ----
    s_tu.run_box = clear_obj(s_tu.hb.body, true);
    lv_obj_set_width(s_tu.run_box, LV_PCT(100));
    lv_obj_set_height(s_tu.run_box, LV_SIZE_CONTENT);
    s_tu.run_hero = panel_make(s_tu.run_box, 14, 10, 0);
    lv_obj_set_flex_align(s_tu.run_hero, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_tu.run_top = row_full(s_tu.run_hero, 24, 0);
    lv_obj_set_flex_align(s_tu.run_top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_tu.run_top_l = lbl_make(s_tu.run_top, "待机体检进行中", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    s_tu.run_badge = badge_make(s_tu.run_top, "", 4);
    s_tu.run_big = lbl_make(s_tu.run_hero, "07:24", FR_NUM36, CR_TEXT, CLIP_CLIP);
    center_lbl(s_tu.run_big);
    lv_obj_set_style_min_height(s_tu.run_big->lab, 38, 0);
    s_tu.run_sub = lbl_make(s_tu.run_hero, "", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    center_lbl(s_tu.run_sub);
    lv_obj_set_style_min_height(s_tu.run_sub->lab, 16, 0);
    lv_obj_set_style_margin_top(s_tu.run_sub->lab, 3, 0);
    s_tu.run_bar = progress_bar_make(s_tu.run_hero, 10);

    s_tu.run_panel = panel_make(s_tu.run_box, 12, 6, 8);
    static const char *const rk[3] = {"有效熄屏累计", "当前电池电压", "当前阶段"};
    for (uint8_t i = 0u; i < 3u; ++i) {
        s_tu.run_kv[i] = kv_make(s_tu.run_panel, 2, 24, i == 2u, false, ACT_NONE, i);
        lbl_text(s_tu.run_kv[i]->k, rk[i]);
    }
    s_tu.run_note = lbl_make(s_tu.run_box, "可熄屏或返回，后台继续测量 · 完成不自动亮屏",
                             FR_NOTE, CR_TEXT2, CLIP_CLIP);
    if (s_tu.run_note != NULL) {
        lv_obj_set_style_margin_top(s_tu.run_note->lab, 4, 0);
        center_lbl(s_tu.run_note);
    }
    btn_row2_make(s_tu.run_box, 8, &s_tu.run_cancel, &s_tu.run_finish,
                  "取消并删除", "提前结束出报告", false, true, ACT_TEST_CANCEL, ACT_TEST_FINISH);

    // ---- report ----
    s_tu.rep_box = clear_obj(s_tu.hb.body, true);
    lv_obj_set_width(s_tu.rep_box, LV_PCT(100));
    lv_obj_set_height(s_tu.rep_box, LV_SIZE_CONTENT);
    s_tu.rep_banner = ctl_make(s_tu.rep_box, CSK_BANNER, ACT_NONE, 0);
    s_tu.rep_banner->disabled = true;
    banner_setup(s_tu.rep_banner->obj, &s_tu.rep_banner_lab, NULL);
    set_hidden(s_tu.rep_banner->obj, true);

    s_tu.rep_panel = panel_make(s_tu.rep_box, 12, 8, 0);
    lv_obj_t *ph = row_full(s_tu.rep_panel, 24, 0);
    lv_obj_set_flex_align(ph, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_tu.rep_title = lbl_make(ph, "待机体检报告", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    s_tu.rep_badge = badge_make(ph, "", 1);
    s_tu.rep_metric = lbl_make(s_tu.rep_panel, "", FR_NUM36, CR_TEXT, CLIP_CLIP);
    center_lbl(s_tu.rep_metric);
    set_mt(s_tu.rep_metric->lab, 4);
    lv_obj_set_style_min_height(s_tu.rep_metric->lab, 36, 0);
    s_tu.rep_cap = lbl_make(s_tu.rep_panel, "", FR_CAPTION, CR_TEXT2, CLIP_CLIP);
    center_lbl(s_tu.rep_cap);
    set_mt(s_tu.rep_cap->lab, 3);
    lv_obj_set_style_min_height(s_tu.rep_cap->lab, 16, 0);

    s_tu.rep_kv_box = clear_obj(s_tu.rep_panel, true);
    lv_obj_set_width(s_tu.rep_kv_box, LV_PCT(100));
    lv_obj_set_height(s_tu.rep_kv_box, LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(s_tu.rep_kv_box, 4, 0);
    static const char *const rpk[4] = {"稳态电压变化", "表显电量", "有效熄屏时长", "记录文件"};
    for (uint8_t i = 0u; i < 4u; ++i) {
        s_tu.rep_kv[i] = kv_make(s_tu.rep_kv_box, 3, 24, i == 3u, false, ACT_NONE, i);
        lbl_text(s_tu.rep_kv[i]->k, rpk[i]);
    }

    btn_row2_make(s_tu.rep_box, 6, &s_tu.rep_again, &s_tu.rep_done,
                  "再测一次", "完成", false, true, ACT_TEST_AGAIN, ACT_TEST_FINISH_BACK);
    s_tu.rep_note = lbl_make(s_tu.rep_box, "注：电压斜率不是电流 mA · 相近电量区间对比 · CSV 已存 TF 卡",
                             FR_NOTE, CR_TEXT2, CLIP_CLIP);
    if (s_tu.rep_note != NULL) {
        lv_obj_set_style_margin_top(s_tu.rep_note->lab, 3, 0);
        lv_obj_set_width(s_tu.rep_note->lab, LV_PCT(100));
    }

    set_hidden(s_tu.run_box, true);
    set_hidden(s_tu.rep_box, true);
}

static pwrw_test_gate_in_t test_gate_input(const pwrw_bridge_snapshot_t *s, bool export_busy)
{
    pwrw_test_gate_in_t in;
    memset(&in, 0, sizeof(in));
    in.vbus_sample_ok = s->pwr.sample_ok && s->pwr.vbus_valid;
    in.vbus_present = s->supply_in.vbus_present;
    in.rec_busy = s->rec_busy;
    in.fw_busy = s->ota_busy;
    in.export_busy = export_busy;
    in.slog_running = s->pslog_running;
    in.format_busy = s->format_busy;
    in.metronome_running = s->metronome_running;
    in.sd_mounted = s->sd_mounted;
    // UI 预览不触发 FAT I/O；worker/启动后台硬校验会复查真实剩余空间 >= 4MB
    in.sd_free_bytes = PWRW_TEST_MIN_FREE_BYTES;
    in.pct_known = s->supply_in.pct_known;
    in.pct = s->supply_in.pct;
    in.power_low_confirmed = s->pwr.low_pct_confirmed;
    return in;
}

static bool test_gate_text(pwrw_test_block_t b, uint8_t pct, char *out, size_t cap)
{
    switch (b) {
    case PWRW_TEST_BLOCK_OK:
        out[0] = '\0';
        return false;
    case PWRW_TEST_BLOCK_VBUS:
        copy_cap(out, cap, "当前仍插着 USB：请拔掉 USB 线后再开始纯电池测试");
        return true;
    case PWRW_TEST_BLOCK_REC:
        copy_cap(out, cap, "录音进行中：录音优先，停止录音后再做待机测试");
        return true;
    case PWRW_TEST_BLOCK_FW:
        copy_cap(out, cap, "固件升级中：升级完成后再开始待机测试");
        return true;
    case PWRW_TEST_BLOCK_EXPORT:
        copy_cap(out, cap, "诊断导出进行中：导出完成后再开始待机测试");
        return true;
    case PWRW_TEST_BLOCK_SLOG:
        copy_cap(out, cap, "电源曲线记录中：请稍后再试或先停止曲线记录");
        return true;
    case PWRW_TEST_BLOCK_FORMAT:
        copy_cap(out, cap, "存储卡格式化中：格式化完成后再开始待机测试");
        return true;
    case PWRW_TEST_BLOCK_METRONOME:
        copy_cap(out, cap, "节拍器运行中：请停止节拍器后再做待机测试");
        return true;
    case PWRW_TEST_BLOCK_SD:
        copy_cap(out, cap, "存储卡不可用：测试记录需写入 TF 卡，请检查存储卡");
        return true;
    case PWRW_TEST_BLOCK_PCT_UNKNOWN:
        copy_cap(out, cap, "电量读数暂不可用：请稍后重试再做待机测试");
        return true;
    case PWRW_TEST_BLOCK_LOW_PCT:
    default:
        (void)snprintf(out, cap, "当前电量 %u%%（低于 20%%）：不建议放电测试，请先充电",
                       (unsigned)pct);
        return true;
    }
}

static void fill_fields_from_slot(dp_test_fields_t *f, const pwrw_test_report_slot_t *slot)
{
    memset(f, 0, sizeof(*f));
    f->ols = slot->report;
    f->ols_valid = true;
    f->test_status = slot->test_status;
    f->status = slot->test_status;
    f->reason = slot->reason;
    f->stopped = (slot->test_status == PWRW_TEST_STATUS_ABORTED);
    f->eff_off_s = slot->report.effective_screen_off_s;
    f->lit_s = slot->report.screen_on_s;
    f->elapsed_s = slot->report.elapsed_s;
    f->total_s = slot->report.elapsed_s > 0u ? slot->report.elapsed_s : slot->report.requested_duration_s;
    f->steady_start_mv = slot->report.vbat_ref_start_mv;
    f->vbat_end_mv = slot->report.vbat_ref_end_mv;
    f->vbat_now_mv = slot->report.vbat_ref_end_mv;
    f->pct_start = slot->report.pct_start;
    f->pct_end = slot->report.pct_end;
    f->remain_s = 0u;
    copy_cap(f->csv_name, sizeof(f->csv_name), slot->csv_name);
}

static const char *test_stop_banner_text(const dp_test_fields_t *f)
{
    switch (f->reason) {
    case PWRW_TEST_REASON_MED:
        return "因用药提醒自动结束 · 提醒已正常响铃";
    case PWRW_TEST_REASON_USB:
        return "中途接入 USB · 已自动结束测试";
    case PWRW_TEST_REASON_REC:
        return "因开始录音自动结束 · 录音优先";
    case PWRW_TEST_REASON_LOW:
        return "因电量偏低自动结束测试，请先充电";
    case PWRW_TEST_REASON_FW:
        return "因固件升级自动结束测试";
    case PWRW_TEST_REASON_METRO:
        return "因节拍器启动自动结束测试";
    case PWRW_TEST_REASON_SD_IO:
        return "存储写入失败，测试已停止，请检查 TF 卡";
    default:
        return "测试提前结束 · 原始记录已保留";
    }
}

static void test_report_view(const dp_test_fields_t *f, pwrw_test_badge_t *badge_out,
                             char *slope_text, size_t slope_cap, char *cap_text, size_t cap_cap,
                             char vals[4][80])
{
    if (f->ols_valid) {
        const pwrw_test_report_t *r = &f->ols;
        const bool has_slope = r->has_slope;
        *badge_out = r->badge;
        (void)pwrw_test_format_slope_text(r, slope_text, slope_cap);
        if (has_slope) {
            copy_cap(cap_text, cap_cap, f->stopped ? "有效熄屏平均电压变化率（参考）"
                                                   : "有效熄屏平均电压变化率");
        } else {
            copy_cap(cap_text, cap_cap, "有效熄屏不足 3 分钟，不计算斜率");
        }
        char a[16], b[16], dur_e[32], dur_l[32];
        if (r->vbat_refs_valid) {
            fmt_mv3(r->vbat_ref_start_mv, a, sizeof(a));
            fmt_mv3(r->vbat_ref_end_mv, b, sizeof(b));
            (void)snprintf(vals[0], 80, "%.12s → %.12s V（%s%d mV）", a, b,
                           r->delta_mv > 0 ? "+" : "", (int)r->delta_mv);
        } else {
            copy_cap(vals[0], 80, "--");
        }
        if (r->pct_start >= 0 && r->pct_end >= 0) {
            const int dpct = r->pct_end - r->pct_start;
            (void)snprintf(vals[1], 80, "%d%% → %d%%（%s%d%%）",
                           (int)r->pct_start, (int)r->pct_end, dpct > 0 ? "+" : "", dpct);
        } else {
            copy_cap(vals[1], 80, "--");
        }
        (void)pwrw_fmt_test_min_cn(r->effective_screen_off_s, dur_e, sizeof(dur_e));
        if (r->screen_on_s > 0u) {
            (void)pwrw_fmt_test_min_cn(r->screen_on_s, dur_l, sizeof(dur_l));
            (void)snprintf(vals[2], 80, "%.20s（剔除 %.20s亮屏）", dur_e, dur_l);
        } else {
            (void)snprintf(vals[2], 80, "%.24s（占 %u%%）", dur_e, (unsigned)r->ratio_pct);
        }
        copy_cap(vals[3], 80, f->csv_name[0] != '\0' ? f->csv_name : "--");
        return;
    }

    const bool has_slope = f->eff_off_s >= PWRW_TEST_MIN_SLOPE_EFF_S &&
                           f->steady_start_mv > 0u && f->vbat_end_mv > 0u;
    const double mins = (double)f->eff_off_s / 60.0;
    const double slope = has_slope
                             ? ((double)((int32_t)f->vbat_end_mv - (int32_t)f->steady_start_mv) / mins)
                             : 0.0;
    *badge_out = pwrw_test_badge_for((pwrw_test_status_t)f->status, has_slope, f->lit_s);
    if (has_slope) {
        (void)snprintf(slope_text, slope_cap, "%s%.2f mV/min", slope > 0.0 ? "+" : "", slope);
        copy_cap(cap_text, cap_cap, f->stopped ? "有效熄屏平均电压变化率（参考）"
                                               : "有效熄屏平均电压变化率");
    } else {
        copy_cap(slope_text, slope_cap, "--");
        copy_cap(cap_text, cap_cap, "有效熄屏不足 3 分钟，不计算斜率");
    }
    char a[16], b[16], dur_e[32], dur_l[32];
    fmt_mv3(f->steady_start_mv, a, sizeof(a));
    fmt_mv3(f->vbat_end_mv, b, sizeof(b));
    const int dmv = (int)f->vbat_end_mv - (int)f->steady_start_mv;
    (void)snprintf(vals[0], 80, "%.12s → %.12s V（%s%d mV）", a, b, dmv > 0 ? "+" : "", dmv);
    const int dpct = (int)f->pct_end - (int)f->pct_start;
    (void)snprintf(vals[1], 80, "%d%% → %d%%（%s%d%%）", (int)f->pct_start, (int)f->pct_end,
                   dpct > 0 ? "+" : "", dpct);
    (void)pwrw_fmt_test_min_cn(f->eff_off_s, dur_e, sizeof(dur_e));
    if (f->lit_s > 0u) {
        (void)pwrw_fmt_test_min_cn(f->lit_s, dur_l, sizeof(dur_l));
        (void)snprintf(vals[2], 80, "%.20s（剔除 %.20s亮屏）", dur_e, dur_l);
    } else {
        const uint32_t ratio = f->total_s > 0u
                                   ? (uint32_t)(((uint64_t)f->eff_off_s * 100u + f->total_s / 2u) / f->total_s)
                                   : 0u;
        (void)snprintf(vals[2], 80, "%.24s（占 %u%%）", dur_e, (unsigned)ratio);
    }
    copy_cap(vals[3], 80, f->csv_name[0] != '\0' ? f->csv_name : "--");
}

// 后端权威体检状态 -> 本地视图缓存（目标与 sim 共用同一函数；不在此处主动亮屏或跨一级页导航）。
static void sync_test_backend_to_ui(bool emit_events)
{
    pwrw_test_esp_status_t ts;
    pwrw_test_esp_get_status(&ts);

    if (!s_test.ev_init) {
        s_test.ev_init = true;
        s_test.seen_report_ev = ts.report_event_seq;
        s_test.seen_cancel_ev = ts.cancel_event_seq;
        s_test.seen_error_ev = ts.error_event_seq;
    }

    if (s_test.seen_cancel_ev != ts.cancel_event_seq) {
        s_test.seen_cancel_ev = ts.cancel_event_seq;
        if (emit_events) {
            s_test.view = DP_TEST_INTRO;
            s_test.viewing_last = false;
            s_test.running = false;
            s_test.backend_finishing = false;
            if (s_created) {
                ui_toast_show("已取消测试，本次临时记录已删除", false);
            }
        }
    }
    if (s_test.seen_error_ev != ts.error_event_seq) {
        s_test.seen_error_ev = ts.error_event_seq;
        if (emit_events) {
            s_test.view = DP_TEST_INTRO;
            s_test.viewing_last = false;
            s_test.running = false;
            s_test.backend_finishing = false;
            if (s_created) {
                char etxt[96];
                if (ts.error_is_block) {
                    if (!test_gate_text((pwrw_test_block_t)ts.block_code, ts.pct_now,
                                        etxt, sizeof(etxt))) {
                        copy_cap(etxt, sizeof(etxt), "当前状态不可开始待机体检");
                    }
                } else {
                    copy_cap(etxt, sizeof(etxt), ts.error_text);
                }
                if (etxt[0] != '\0') {
                    ui_toast_show(etxt, true);
                }
            }
        }
    }

    const bool busy_view = ts.stage == PWRW_TEST_STAGE_RUNNING ||
                           ts.stage == PWRW_TEST_STAGE_STOPPING ||
                           ts.stage == PWRW_TEST_STAGE_FINALIZING;
    if (busy_view) {
        s_test.viewing_last = false;
        s_test.view = DP_TEST_RUNNING;
        s_test.running = ts.running;
        s_test.dur_min = ts.dur_min;
        s_test.backend_finishing = ts.finishing;
        dp_test_fields_t *f = &s_test.cur;
        f->ols_valid = false;
        f->total_s = ts.total_s;
        f->remain_s = ts.remain_s;
        f->elapsed_s = ts.elapsed_s;
        f->eff_off_s = ts.eff_off_s;
        f->lit_s = ts.lit_s;
        f->vbat_now_mv = ts.vbat_now_mv;
        f->steady_start_mv = ts.vbat_now_mv;
        return;
    }

    s_test.backend_finishing = false;
    if (ts.stage == PWRW_TEST_STAGE_REPORT) {
        fill_fields_from_slot(&s_test.cur, &ts.cur);
        s_test.running = false;
        if (ts.report_event_seq != s_test.seen_report_ev) {
            s_test.seen_report_ev = ts.report_event_seq;
            s_test.viewing_last = false;
            if (desk_shell_current() == DESK_PAGE_PWR_TEST) {
                s_test.view = DP_TEST_REPORT;
            }
        }
    } else {
        s_test.running = false;
    }

    if (s_test.viewing_last && ts.has_last_report) {
        fill_fields_from_slot(&s_test.cur, &ts.last);
        s_test.view = DP_TEST_REPORT;
    } else if (s_test.viewing_last && !ts.has_last_report) {
        s_test.viewing_last = false;
        s_test.view = DP_TEST_INTRO;
    }

    s_test.has_last_report = ts.has_last_report;
    if (ts.has_last_report) {
        fill_fields_from_slot(&s_test.last, &ts.last);
        copy_cap(s_test.last_slope_text, sizeof(s_test.last_slope_text), ts.last_slope_text);
    }
    s_test.last_incomplete = ts.last_incomplete;
}

static void render_test(const pwrw_bridge_snapshot_t *s)
{
    const bool v_intro = s_test.view == DP_TEST_INTRO;
    const bool v_run = s_test.view == DP_TEST_RUNNING;
    set_hidden(s_tu.intro_box, !v_intro);
    set_hidden(s_tu.run_box, !v_run);
    set_hidden(s_tu.rep_box, s_test.view != DP_TEST_REPORT);
    lbl_text(s_tu.hb.meta, v_intro ? "待机体检" : (v_run ? "待机体检中" : "体检报告"));

    if (v_intro) {
        const bool exp_busy = pwrw_export_is_running();
        pwrw_test_gate_in_t gin = test_gate_input(s, exp_busy);
        const pwrw_test_block_t blk = pwrw_test_gate_check(&gin);
        char gtxt[96];
        const bool blocked = test_gate_text(blk, s->supply_in.pct, gtxt, sizeof(gtxt));
        const bool show_banner = blocked || s_test.last_incomplete;
        set_hidden(s_tu.intro_banner->obj, !show_banner);
        if (show_banner) {
            lbl_text(s_tu.intro_banner_lab,
                     blocked ? gtxt : "上次测试未完成（可能中途断电），原始 CSV 已保留在存储卡");
            set_mt(s_tu.rule_panel, 4);
        } else {
            set_mt(s_tu.rule_panel, 0);
        }
        static const uint16_t durs[3] = {5u, 10u, 20u};
        for (uint8_t i = 0u; i < 3u; ++i) {
            if (s_tu.dur_btns[i] != NULL) {
                s_tu.dur_btns[i]->active = (s_test.dur_min == (uint8_t)durs[i]);
                s_tu.dur_btns[i]->primary = false;
                ctl_apply(s_tu.dur_btns[i]);
            }
        }
        if (s_tu.start_btn != NULL) {
            s_tu.start_btn->disabled = blocked;
            s_tu.start_btn->primary = true;
            ctl_apply(s_tu.start_btn);
        }
        if (s_tu.last_row != NULL) {
            set_hidden(s_tu.last_row->obj, !s_test.has_last_report);
            char lv[40];
            (void)snprintf(lv, sizeof(lv), "%s ›", s_test.last_slope_text);
            lbl_text(s_tu.last_val, lv);
        }
        return;
    }

    if (v_run) {
        const dp_test_fields_t *f = &s_test.cur;
        const uint32_t total = f->total_s > 0u ? f->total_s : (uint32_t)s_test.dur_min * 60u;
        const uint32_t pct = total > 0u
                                 ? (uint32_t)(((uint64_t)f->elapsed_s * 100u + total / 2u) / total)
                                 : 0u;
        char b[64], dur[32];
        (void)snprintf(b, sizeof(b), "目标 %u 分钟", (unsigned)s_test.dur_min);
        badge_set(s_tu.run_badge, b, 4);
        (void)snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(f->remain_s / 60u),
                       (unsigned)(f->remain_s % 60u));
        lbl_text(s_tu.run_big, b);
        if (s_test.backend_finishing) {
            lbl_text(s_tu.run_sub, "正在生成体检报告，请稍候");
        } else {
            (void)pwrw_fmt_test_min_cn(f->elapsed_s, dur, sizeof(dur));
            (void)snprintf(b, sizeof(b), "剩余时间 · 已测 %s", dur);
            lbl_text(s_tu.run_sub, b);
        }
        bar_set_pct(s_tu.run_bar, pct > 100u ? 100u : pct);

        (void)pwrw_fmt_test_min_cn(f->eff_off_s, dur, sizeof(dur));
        lbl_text(s_tu.run_kv[0]->v, dur);
        char mv[16], line[48];
        fmt_mv3(f->vbat_now_mv, mv, sizeof(mv));
        (void)snprintf(line, sizeof(line), "%s V（%u%%）", mv,
                       (unsigned)(s->supply_in.pct <= 100u ? s->supply_in.pct : 0u));
        lbl_text(s_tu.run_kv[1]->v, line);
        lbl_text(s_tu.run_kv[2]->v, s_test.backend_finishing ? "收尾分析与写卡中"
                                   : (f->eff_off_s < 60u ? "前段弛豫中（斜率剔除首分钟）" : "稳态统计中"));
        if (s_tu.run_cancel != NULL) {
            s_tu.run_cancel->disabled = s_test.backend_finishing;
            ctl_apply(s_tu.run_cancel);
        }
        if (s_tu.run_finish != NULL) {
            s_tu.run_finish->disabled = s_test.backend_finishing;
            ctl_apply(s_tu.run_finish);
        }
        return;
    }

    const dp_test_fields_t *f = &s_test.cur;
    pwrw_test_badge_t bt;
    char slope[32], cap[64], vals[4][80];
    test_report_view(f, &bt, slope, sizeof(slope), cap, sizeof(cap), vals);

    int btone = 1;
    const char *blab = "完整测量";
    if (bt == PWRW_TEST_BADGE_REF_VALID) {
        blab = "参考有效"; btone = 4;
    } else if (bt == PWRW_TEST_BADGE_REF_EARLY) {
        blab = "参考结果"; btone = 2;
    } else if (bt == PWRW_TEST_BADGE_INSUFFICIENT) {
        blab = "样本不足"; btone = 2;
    }

    set_hidden(s_tu.rep_banner->obj, !f->stopped);
    if (f->stopped) {
        lbl_text(s_tu.rep_banner_lab, test_stop_banner_text(f));
        set_mt(s_tu.rep_panel, 4);
        lbl_text(s_tu.rep_title, "测试提前结束");
    } else {
        set_mt(s_tu.rep_panel, 0);
        lbl_text(s_tu.rep_title, "待机体检报告");
    }
    badge_set(s_tu.rep_badge, blab, btone);
    lbl_text(s_tu.rep_metric, slope);
    lbl_text(s_tu.rep_cap, cap);
    for (uint8_t i = 0u; i < 4u; ++i) {
        lbl_text(s_tu.rep_kv[i]->v, vals[i]);
    }
}

// ---------- 导出页构建与渲染 ----------

static void build_export(lv_obj_t *page)
{
    memset(&s_eu, 0, sizeof(s_eu));
    s_eu.hb.root = page;
    s_eu.hb.back = back_head_make(page, "电源", "诊断导出", &s_eu.hb.back_lab, &s_eu.hb.meta);
    s_eu.hb.back->action = ACT_BACK_SOURCE;
    s_eu.hb.head = lv_obj_get_parent(s_eu.hb.back->obj);
    s_eu.hb.body = body_scroll_make(page);

    // ---- confirm ----
    s_eu.confirm_box = clear_obj(s_eu.hb.body, true);
    lv_obj_set_width(s_eu.confirm_box, LV_PCT(100));
    lv_obj_set_height(s_eu.confirm_box, LV_SIZE_CONTENT);

    s_eu.c_banner = ctl_make(s_eu.confirm_box, CSK_BANNER, ACT_NONE, 0);
    s_eu.c_banner->disabled = true;
    banner_setup(s_eu.c_banner->obj, &s_eu.c_banner_lab, NULL);
    set_hidden(s_eu.c_banner->obj, true);

    s_eu.c_panel = panel_make(s_eu.confirm_box, 12, 8, 0);
    lv_obj_t *ch = row_full(s_eu.c_panel, 24, 0);
    lv_obj_set_flex_align(ch, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    (void)lbl_make(ch, "导出全部日志与诊断数据", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    (void)badge_make(ch, "独立文件夹", 4);
    lv_obj_t *cl = clear_obj(s_eu.c_panel, true);
    lv_obj_set_width(cl, LV_PCT(100));
    lv_obj_set_height(cl, LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(cl, 4, 0);
    bullet_row_make(cl, "manifest 清单与固件匹配哈希（最后落盘）", 0);
    bullet_row_make(cl, "启动历史、电源窗口与事故快照 JSONL", 1);
    bullet_row_make(cl, "本次启动运行日志环 + 各模块状态与栈余量", 1);
    bullet_row_make(cl, "用药提醒事件 + 崩溃转储（如有）", 1);

    s_eu.c_toggle = ctl_make(s_eu.confirm_box, CSK_TOGGLE, ACT_EXP_REDACT, 0);
    if (s_eu.c_toggle != NULL) {
        lv_obj_set_style_margin_top(s_eu.c_toggle->obj, 6, 0);
        (void)lbl_make(s_eu.c_toggle->obj, "隐藏用药计划中的药品名称", FR_LINE, CR_TEXT, CLIP_CLIP);
        s_eu.c_tog_val = lbl_make(s_eu.c_toggle->obj, "开（推荐）", FR_TOGGLE_B, CR_GREEN, CLIP_CLIP);
    }
    s_eu.c_path = lbl_make(s_eu.confirm_box, "", FR_LINE, CR_TEXT2, CLIP_CLIP);
    if (s_eu.c_path != NULL) {
        lv_obj_set_style_margin_top(s_eu.c_path->lab, 4, 0);
        lv_obj_set_width(s_eu.c_path->lab, LV_PCT(100));
    }
    s_eu.c_start = ctl_make(s_eu.confirm_box, CSK_BTN, ACT_EXP_START, 0);
    if (s_eu.c_start != NULL) {
        lv_obj_set_style_margin_top(s_eu.c_start->obj, 6, 0);
        s_eu.c_start->primary = true;
        s_eu.c_start->mlab = lbl_make(s_eu.c_start->obj, "开始导出", FR_BTN, CR_ON_ACTION, CLIP_CLIP);
    }
    s_eu.c_note = lbl_make(s_eu.confirm_box, "含设备标识与文件名，请按需分享 · 不删除录音与旧目录",
                           FR_NOTE, CR_TEXT2, CLIP_CLIP);
    if (s_eu.c_note != NULL) {
        lv_obj_set_style_margin_top(s_eu.c_note->lab, 4, 0);
        lv_obj_set_width(s_eu.c_note->lab, LV_PCT(100));
    }

    // ---- running ----
    s_eu.run_box = clear_obj(s_eu.hb.body, true);
    lv_obj_set_width(s_eu.run_box, LV_PCT(100));
    lv_obj_set_height(s_eu.run_box, LV_SIZE_CONTENT);
    s_eu.run_hero = panel_make(s_eu.run_box, 14, 10, 0);
    lv_obj_set_flex_align(s_eu.run_hero, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_eu.run_top = row_full(s_eu.run_hero, 24, 0);
    lv_obj_set_flex_align(s_eu.run_top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_eu.run_top_l = lbl_make(s_eu.run_top, "正在导出诊断数据", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    s_eu.run_badge = badge_make(s_eu.run_top, "", 4);
    s_eu.run_big = lbl_make(s_eu.run_hero, "", FR_NUM36, CR_TEXT, CLIP_CLIP);
    center_lbl(s_eu.run_big);
    lv_obj_set_style_min_height(s_eu.run_big->lab, 38, 0);
    s_eu.run_sub = lbl_make(s_eu.run_hero, "", FR_CALLOUT, CR_TEXT2, CLIP_CLIP);
    center_lbl(s_eu.run_sub);
    set_mt(s_eu.run_sub->lab, 3);
    lv_obj_set_style_min_height(s_eu.run_sub->lab, 16, 0);
    s_eu.run_bar = progress_bar_make(s_eu.run_hero, 10);

    s_eu.run_panel = panel_make(s_eu.run_box, 12, 8, 8);
    s_eu.run_l1 = lbl_make(s_eu.run_panel, "后台任务写入中：可离开本页或熄屏，不会中断", FR_LINE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_width(s_eu.run_l1->lab, LV_PCT(100));
    s_eu.run_l2 = lbl_make(s_eu.run_panel, "完成时不强制亮屏；录音/升级/同步中不可开始", FR_LINE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_width(s_eu.run_l2->lab, LV_PCT(100));
    set_mt(s_eu.run_l2->lab, 4);
    s_eu.run_cancel = ctl_make(s_eu.run_box, CSK_BTN, ACT_EXP_CANCEL, 0);
    if (s_eu.run_cancel != NULL) {
        lv_obj_set_style_margin_top(s_eu.run_cancel->obj, 8, 0);
        s_eu.run_cancel->mlab = lbl_make(s_eu.run_cancel->obj, "取消导出", FR_BTN, CR_TEXT, CLIP_CLIP);
    }

    // ---- done ----
    s_eu.done_box = clear_obj(s_eu.hb.body, true);
    lv_obj_set_width(s_eu.done_box, LV_PCT(100));
    lv_obj_set_height(s_eu.done_box, LV_SIZE_CONTENT);
    s_eu.d_panel = panel_make(s_eu.done_box, 12, 8, 0);
    lv_obj_t *dh = row_full(s_eu.d_panel, 24, 0);
    lv_obj_set_flex_align(dh, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    (void)lbl_make(dh, "诊断导出完成", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    s_eu.d_badge = badge_make(dh, "全部成功", 1);
    s_eu.d_path = lbl_make(s_eu.d_panel, "", FR_NOTE, CR_TEXT, CLIP_CLIP);
    lv_obj_set_width(s_eu.d_path->lab, LV_PCT(100));
    set_mt(s_eu.d_path->lab, 4);
    lv_obj_t *dk = clear_obj(s_eu.d_panel, true);
    lv_obj_set_width(dk, LV_PCT(100));
    lv_obj_set_height(dk, LV_SIZE_CONTENT);
    set_mt(dk, 4);
    static const char *const dkk[3] = {"写入与校验", "崩溃转储", "运行日志覆盖"};
    for (uint8_t i = 0u; i < 3u; ++i) {
        s_eu.d_kv[i] = kv_make(dk, 3, 24, i == 2u, false, ACT_NONE, i);
        lbl_text(s_eu.d_kv[i]->k, dkk[i]);
    }
    s_eu.d_note = lbl_make(s_eu.done_box,
                           "拷贝方法：先关机再取卡（或用读卡器），切勿开机直接拔卡；将整个文件夹原样发给技术支持。manifest.json 最后生成，存在即完整收尾。",
                           FR_NOTE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_style_text_line_space(s_eu.d_note->lab, 4, 0);
    if (s_eu.d_note != NULL) {
        lv_obj_set_style_margin_top(s_eu.d_note->lab, 6, 0);
        lv_obj_set_width(s_eu.d_note->lab, LV_PCT(100));
    }
    btn_row2_make(s_eu.done_box, 6, &s_eu.d_again, &s_eu.d_done, "再导一份", "完成",
                  false, true, ACT_EXP_AGAIN, ACT_EXP_FINISH);

    // ---- partial ----
    s_eu.part_box = clear_obj(s_eu.hb.body, true);
    lv_obj_set_width(s_eu.part_box, LV_PCT(100));
    lv_obj_set_height(s_eu.part_box, LV_SIZE_CONTENT);
    s_eu.p_panel = panel_make(s_eu.part_box, 12, 10, 0);
    lv_obj_t *ph2 = row_full(s_eu.p_panel, 24, 0);
    lv_obj_set_flex_align(ph2, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    (void)lbl_make(ph2, "部分数据未导出", FR_PANEL_HEAD, CR_TEXT, CLIP_CLIP);
    s_eu.p_badge = badge_make(ph2, "", 2);
    s_eu.p_desc = lbl_make(s_eu.p_panel,
                           "成功文件完整可用，未完成原因已如实写入 manifest.json（status=partial），不会伪装成完整成功。",
                           FR_LINE, CR_TEXT2, CLIP_WRAP);
    lv_obj_set_width(s_eu.p_desc->lab, LV_PCT(100));
    set_mt(s_eu.p_desc->lab, 6);
    lv_obj_set_style_min_height(s_eu.p_desc->lab, 36, 0);
    lv_obj_set_style_text_line_space(s_eu.p_desc->lab, 3, 0);
    s_eu.p_kv[0] = kv_make(s_eu.p_panel, 3, 24, false, false, ACT_NONE, 0);
    lbl_text(s_eu.p_kv[0]->k, "未完成文件");
    set_mt(s_eu.p_kv[0]->row, 6);
    s_eu.p_kv[1] = kv_make(s_eu.p_panel, 3, 24, true, false, ACT_NONE, 1);
    lbl_text(s_eu.p_kv[1]->k, "失败原因");
    s_eu.p_path = lbl_make(s_eu.p_panel, "", FR_NOTE, CR_TEXT, CLIP_CLIP);
    lv_obj_set_width(s_eu.p_path->lab, LV_PCT(100));
    set_mt(s_eu.p_path->lab, 6);
    lv_obj_set_style_min_height(s_eu.p_path->lab, 16, 0);

    s_eu.p_again = ctl_make(s_eu.part_box, CSK_BTN, ACT_EXP_AGAIN, 0);
    if (s_eu.p_again != NULL) {
        lv_obj_set_style_margin_top(s_eu.p_again->obj, 8, 0);
        s_eu.p_again->primary = true;
        s_eu.p_again->mlab = lbl_make(s_eu.p_again->obj, "重新导出（新建文件夹）", FR_BTN, CR_ON_ACTION, CLIP_CLIP);
    }
    s_eu.p_done = ctl_make(s_eu.part_box, CSK_BTN, ACT_EXP_FINISH, 0);
    if (s_eu.p_done != NULL) {
        lv_obj_set_style_margin_top(s_eu.p_done->obj, 8, 0);
        s_eu.p_done->mlab = lbl_make(s_eu.p_done->obj, "完成", FR_BTN, CR_TEXT, CLIP_CLIP);
    }

    set_hidden(s_eu.run_box, true);
    set_hidden(s_eu.done_box, true);
    set_hidden(s_eu.part_box, true);
}

static void export_gate_text(pwrw_export_gate_t g, char *out, size_t cap)
{
    switch (g) {
    case PWRW_EXPORT_GATE_NO_SD:
        copy_cap(out, cap, "未检测到存储卡：请插入 FAT32 存储卡");
        break;
    case PWRW_EXPORT_GATE_LOW_SPACE:
        copy_cap(out, cap, "存储空间不足：请清理后重试");
        break;
    case PWRW_EXPORT_GATE_REC_BUSY:
        copy_cap(out, cap, "录音进行中：停止录音后再导出");
        break;
    case PWRW_EXPORT_GATE_OTA_BUSY:
        copy_cap(out, cap, "固件升级中：升级完成后再导出");
        break;
    case PWRW_EXPORT_GATE_DL_BUSY:
        copy_cap(out, cap, "文件同步传输中：同步完成后再导出");
        break;
    case PWRW_EXPORT_GATE_FORMAT_BUSY:
        copy_cap(out, cap, "正在格式化存储卡：请稍后再导出");
        break;
    case PWRW_EXPORT_GATE_PSLOG_RUNNING:
        if (pwrw_test_esp_is_active()) {
            copy_cap(out, cap, "待机体检记录中，结束体检后可导出");
        } else {
            copy_cap(out, cap, "电源曲线记录中：记录结束后再导出");
        }
        break;
    case PWRW_EXPORT_GATE_EXPORT_RUNNING:
        copy_cap(out, cap, "导出进行中");
        break;
    default:
        out[0] = '\0';
        break;
    }
}

static void exp_handle_terminal(const pwrw_export_status_t *est)
{
    switch (est->state) {
    case PWRW_EXPORT_ST_DONE:
        s_exp_stage = DP_EXP_DONE;
        break;
    case PWRW_EXPORT_ST_PARTIAL:
        s_exp_stage = DP_EXP_PARTIAL;
        break;
    case PWRW_EXPORT_ST_ABORTED_REC:
        s_exp_stage = DP_EXP_CONFIRM;
        (void)snprintf(s_exp_error_banner, sizeof(s_exp_error_banner),
                       "已开始录音：导出已让路中止，未生成 manifest");
        ui_toast_show("已开始录音：导出已让路中止", true);
        break;
    case PWRW_EXPORT_ST_CANCELLED:
        s_exp_stage = DP_EXP_CONFIRM;
        s_exp_error_banner[0] = '\0';
        break;
    case PWRW_EXPORT_ST_ERROR:
    default:
        s_exp_stage = DP_EXP_CONFIRM;
        if (est->block_gate != PWRW_EXPORT_GATE_OK) {
            export_gate_text(est->block_gate, s_exp_error_banner, sizeof(s_exp_error_banner));
        } else {
            (void)snprintf(s_exp_error_banner, sizeof(s_exp_error_banner),
                           "导出未完成（错误码 %d）：目录无有效 manifest，请重试",
                           (int)est->last_error);
        }
        break;
    }
}

static void render_export(const pwrw_bridge_snapshot_t *s)
{
    pwrw_export_status_t est;
    pwrw_export_esp_get_status(&est);
    const bool run_b = (est.state == PWRW_EXPORT_ST_QUEUED || est.state == PWRW_EXPORT_ST_RUNNING);

    if (s_exp_cancel_pending_ui) {
        s_exp_stage = DP_EXP_CONFIRM;
        if (!run_b) {
            s_exp_cancel_pending_ui = false;
            s_exp_started_by_ui = false;
            s_exp_error_banner[0] = '\0';
        }
    } else if (run_b) {
        s_exp_stage = DP_EXP_RUNNING;
        s_exp_started_by_ui = true;
    } else if (s_exp_stage == DP_EXP_RUNNING || s_exp_started_by_ui) {
        exp_handle_terminal(&est);
        s_exp_started_by_ui = false;
    }

    const bool from_s = s_exp_from_settings;
    lbl_text(s_eu.hb.meta, "诊断导出");
    lbl_text(s_eu.hb.back_lab, from_s ? "设置" : "电源");

    set_hidden(s_eu.confirm_box, s_exp_stage != DP_EXP_CONFIRM);
    set_hidden(s_eu.run_box, s_exp_stage != DP_EXP_RUNNING);
    set_hidden(s_eu.done_box, s_exp_stage != DP_EXP_DONE);
    set_hidden(s_eu.part_box, s_exp_stage != DP_EXP_PARTIAL);

    const char *dir_lbl = est.dir_name[0] != '\0' ? est.dir_name : s_preview_dir;

    if (s_exp_stage == DP_EXP_CONFIRM) {
        const pwrw_export_gate_t gate = pwrw_export_check_gate_now();
        char gtxt[96];
        export_gate_text(gate, gtxt, sizeof(gtxt));
        const char *btxt = gtxt[0] != '\0' ? gtxt : s_exp_error_banner;
        const bool show_b = btxt[0] != '\0' && gate != PWRW_EXPORT_GATE_EXPORT_RUNNING;
        set_hidden(s_eu.c_banner->obj, !show_b);
        if (show_b) {
            lbl_text(s_eu.c_banner_lab, btxt);
            set_mt(s_eu.c_panel, 4);
        } else {
            set_mt(s_eu.c_panel, 0);
        }
        const bool dis = (gate != PWRW_EXPORT_GATE_OK);
        s_eu.c_start->disabled = dis;
        s_eu.c_start->primary = true;
        ctl_apply(s_eu.c_start);
        lbl_text(s_eu.c_tog_val, s_redact_names ? "开（推荐）" : "关");
        char pline[112];
        (void)snprintf(pline, sizeof(pline), "存至 TF 卡 / %s/ · 约 230 KB",
                       s_preview_dir[0] != '\0' ? s_preview_dir : dir_lbl);
        lbl_text(s_eu.c_path, pline);
        set_min_h(s_eu.c_path->lab, 18);
        return;
    }

    if (s_exp_stage == DP_EXP_RUNNING) {
        char b[32];
        (void)snprintf(b, sizeof(b), "%u/%u 文件", (unsigned)est.files_done, (unsigned)est.files_total);
        badge_set(s_eu.run_badge, b, 4);
        (void)snprintf(b, sizeof(b), "%u%%", (unsigned)(est.progress_pct > 100u ? 100u : est.progress_pct));
        lbl_text(s_eu.run_big, b);
        const uint32_t pct = est.progress_pct;
        lbl_text(s_eu.run_sub, pct < 12u ? "正在汇总启动与电源历史"
                              : (pct < 80u ? "正在写入运行日志与状态快照" : "正在回读校验与生成清单"));
        bar_set_pct(s_eu.run_bar, pct);
        set_min_h(s_eu.run_l1->lab, 18);
        set_min_h(s_eu.run_l2->lab, 18);
        return;
    }

    if (s_exp_stage == DP_EXP_DONE) {
        char path[112], line[80];
        (void)snprintf(path, sizeof(path), "TF 卡 / %s/", dir_lbl);
        lbl_text(s_eu.d_path, path);
        (void)snprintf(line, sizeof(line), "%u 个文件回读一致 · %.1f KB",
                       (unsigned)est.files_total, (double)est.total_bytes / 1024.0);
        lbl_text(s_eu.d_kv[0]->v, line);
        lbl_text(s_eu.d_kv[1]->v, s->review_in.coredump_present ? "已包含 core_dump.elf"
                                                                : "无历史崩溃转储（正常）");
        lbl_text(s_eu.d_kv[2]->v, s->log_ring.dropped_bytes == 0u ? "本次启动完整保留（无截断）"
                                                                  : "环内日志已部分覆盖（见 manifest）");
        return;
    }

    // partial
    char badge_t[24], path[112];
    (void)snprintf(badge_t, sizeof(badge_t), "%u/%u 成功", (unsigned)est.files_done, (unsigned)est.files_total);
    badge_set(s_eu.p_badge, badge_t, 2);
    lbl_text(s_eu.p_kv[0]->v, est.failed_file[0] != '\0' ? est.failed_file : "--");
    lbl_text(s_eu.p_kv[1]->v, est.fail_reason[0] != '\0' ? est.fail_reason : "--");
    (void)snprintf(path, sizeof(path), "TF 卡 / %s/", dir_lbl);
    lbl_text(s_eu.p_path, path);
}

// ---------- 小组件电源卡模型（真实 pwrw_card_build） ----------

static void compute_card_view(pwrw_card_view_t *cv)
{
    memset(cv, 0, sizeof(*cv));
    if (!pwrw_bridge_get_snapshot(&s_card_snap)) {
        memset(&s_card_snap, 0, sizeof(s_card_snap));
    }
    pwrw_card_input_t ci;
    memset(&ci, 0, sizeof(ci));
    ci.supply = s_card_snap.supply_in;
    if (!s_card_snap.supply_in.pct_known && s_card_snap.pwr.pct_known) {
        ci.supply.pct_known = true;
        ci.supply.pct = s_card_snap.pwr.ui_pct;
    }
    ci.battery_interval_s = s_card_snap.interval_duration_s;
    pwrw_test_esp_status_t ts_card;
    pwrw_test_esp_get_status(&ts_card);
    ci.test_running = pwrw_test_esp_is_active();
    ci.test_remain_s = ts_card.remain_s;
    ci.has_unread_review = s_card_snap.has_unread_review;
    ci.review_class = s_card_snap.review_res.cls;
    ci.review_has_vbat = s_card_snap.review_res.has_aligned_pre_power;
    ci.review_vbat_mv = s_card_snap.review_res.pre_vbat_mv;
    (void)pwrw_card_build(&ci, cv);

    switch (cv->target) {
    case PWRW_CARD_TARGET_TEST:
        s_card_target = DESK_PAGE_PWR_TEST;
        break;
    case PWRW_CARD_TARGET_REVIEW:
        s_card_target = DESK_PAGE_PWR_REVIEW;
        break;
    default:
        s_card_target = DESK_PAGE_PWR;
        break;
    }
}

void desk_pwr_fill_wcard_model(wcard_model_t *m, char *big, size_t big_cap,
                               char *sub, size_t sub_cap, char *pill, size_t pill_cap,
                               char *desc, size_t desc_cap)
{
    if (m == NULL) {
        return;
    }
    pwrw_card_view_t cv;
    compute_card_view(&cv);

    if (big != NULL && big_cap > 0u) copy_cap(big, big_cap, cv.big);
    if (sub != NULL && sub_cap > 0u) copy_cap(sub, sub_cap, cv.sub);
    if (pill != NULL && pill_cap > 0u) copy_cap(pill, pill_cap, cv.pill);
    if (desc != NULL && desc_cap > 0u) copy_cap(desc, desc_cap, cv.desc);

    memset(m, 0, sizeof(*m));
    m->badge = cv.badge == PWRW_BADGE_AMBER ? WCARD_BADGE_AMBER : WCARD_BADGE_BLUE;
    m->icon = &wicon_st_power_40;
    m->title = "电源状态";
    m->pill = pill;
    m->big = big;
    m->sub = sub;
    m->desc = desc;
    m->visual.kind = WCARD_VIS_MINIBAR;
    m->visual.bar_pct = cv.bar_pct;
}

uint32_t desk_pwr_card_sig(void)
{
    pwrw_card_view_t cv;
    compute_card_view(&cv);
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)&cv.state;
    const size_t head_bytes = offsetof(pwrw_card_view_t, pill) - offsetof(pwrw_card_view_t, state);
    for (size_t i = 0u; i < head_bytes; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    const char *strs[4] = {cv.pill, cv.big, cv.sub, cv.desc};
    for (uint8_t s = 0u; s < 4u; ++s) {
        for (const uint8_t *q = (const uint8_t *)strs[s]; *q != '\0'; ++q) {
            h ^= *q;
            h *= 16777619u;
        }
        h ^= 0xFFu;
        h *= 16777619u;
    }
    h ^= (uint32_t)s_card_target;
    return h;
}

desk_page_t desk_pwr_card_target_page(void)
{
    pwrw_card_view_t cv;
    compute_card_view(&cv);
    (void)cv;
    return s_card_target;
}

// ---------- 打开入口辅助 ----------

static void compute_preview_dir(void)
{
#ifdef ESP_PLATFORM
    rtc_datetime_t dt;
    bool ok = false;
    rtc_pcf_clock_snapshot(&dt, &ok);
    char dh[32];
    dh[0] = '\0';
    if (ok && rtc_datetime_valid(&dt)) {
        (void)snprintf(dh, sizeof(dh), "%04u%02u%02u_%02u%02u%02u",
                       (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
                       (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    }
    uint32_t boot_seq = 0u;
    uint32_t up_s = (uint32_t)(lv_tick_get() / 1000u);
    if (pwrw_bridge_get_snapshot(&s_card_snap)) {
        boot_seq = s_card_snap.review_in.seq;
    }
    if (pwrw_export_make_dirname(dh[0] != '\0' ? dh : NULL, boot_seq, up_s, 0u,
                                 s_preview_dir, sizeof(s_preview_dir)) != 0) {
        copy_cap(s_preview_dir, sizeof(s_preview_dir), "DIAG_BOOT");
    }
#else
    pwrw_export_status_t est;
    pwrw_export_esp_get_status(&est);
    copy_cap(s_preview_dir, sizeof(s_preview_dir),
             est.dir_name[0] != '\0' ? est.dir_name : "DIAG_20261225_091500");
#endif
}

void desk_pwr_open_home(void)
{
    s_home_scroll_cmd = 1u;
    desk_shell_navigate(DESK_PAGE_PWR);
}

void desk_pwr_open_review_current(void)
{
    pwrw_bridge_snapshot_t snap;
    if (pwrw_bridge_get_snapshot(&snap)) {
        const pwrw_review_input_t *in = &snap.review_in;
        pwrw_review_input_t fallback_in;
        if (!snap.review_ready) {
            memset(&fallback_in, 0, sizeof(fallback_in));
            fallback_in.seq = 1u;
            fallback_in.reset_reason = PWRW_RESET_USB;
            in = &fallback_in;
        }
        pwrw_review_result_t res;
        pwrw_review_classify(in, &res);
        pwrw_review_view_t view;
        if (pwrw_review_build_view(in, &res, &view) != 0) {
            ui_toast_show("本次无异常复盘详情", false);
            return;
        }
    }
    s_rev_has_ov = false;
    desk_shell_navigate(DESK_PAGE_PWR_REVIEW);
}

void desk_pwr_open_export(bool from_settings)
{
    s_exp_from_settings = from_settings;
    const bool running = pwrw_export_is_running();
    s_exp_stage = running ? DP_EXP_RUNNING : DP_EXP_CONFIRM;
    s_exp_started_by_ui = running;
    s_exp_cancel_pending_ui = false;
    s_exp_error_banner[0] = '\0';
    compute_preview_dir();
    desk_shell_navigate(DESK_PAGE_PWR_EXPORT);
}

bool desk_pwr_export_from_settings(void)
{
    return s_exp_from_settings;
}

// ---------- 动作分发与点击回调 ----------

static void dp_action_run(uint16_t action, uint8_t index)
{
    s_dp_action_calls++;
    switch (action) {
    case ACT_NONE:
        return;
    case ACT_BACK_WIDGETS:
        desk_shell_navigate(DESK_PAGE_WIDGETS);
        break;
    case ACT_BACK_PWR:
        desk_shell_navigate(DESK_PAGE_PWR);
        break;
    case ACT_BACK_SOURCE:
    case ACT_EXP_FINISH:
        desk_shell_navigate(s_exp_from_settings ? DESK_PAGE_SETTINGS : DESK_PAGE_PWR);
        break;
    case ACT_OPEN_TEST_INTRO:
        if (s_hu.btn_test != NULL && s_hu.btn_test->disabled) {
            return;
        }
        s_test.viewing_last = false;
        if (pwrw_test_esp_is_active()) {
            s_test.view = DP_TEST_RUNNING;
        } else {
            s_test.view = DP_TEST_INTRO;
        }
        desk_shell_navigate(DESK_PAGE_PWR_TEST);
        break;
    case ACT_OPEN_EXPORT_PWR:
        desk_pwr_open_export(false);
        break;
    case ACT_OPEN_REVIEW_UNREAD:
        desk_pwr_open_review_current();
        break;
    case ACT_OPEN_REVIEW_ROW: {
        if (index >= 3u) {
            return;
        }
        if (pwrw_bridge_get_snapshot(&s_card_snap)) {
            home_rows_model(&s_card_snap);
        }
        if (!s_row_click[index]) {
            return;
        }
        s_rev_in_ov = s_row_in[index];
        s_rev_has_ov = true;
        desk_shell_navigate(DESK_PAGE_PWR_REVIEW);
        break;
    }
    case ACT_SCROLL_BOTTOM:
        if (s_hu.hb.body != NULL) {
            lv_obj_scroll_to_y(s_hu.hb.body, 100000, LV_ANIM_OFF);
        }
        break;
    case ACT_REVIEW_ACK:
        pwrw_bridge_request_ack_review();
        s_rev_has_ov = false;
        desk_shell_navigate(DESK_PAGE_PWR);
        break;
    case ACT_TEST_DUR:
        if (pwrw_test_duration_min_valid(index)) {
            s_test.dur_min = index;
        }
        break;
    case ACT_TEST_START: {
        const pwrw_test_block_t blk = pwrw_test_esp_request_start(s_test.dur_min);
        if (blk != PWRW_TEST_BLOCK_OK) {
            char gtxt[96];
            uint8_t pct = 0u;
            if (pwrw_bridge_get_snapshot(&s_card_snap) && s_card_snap.supply_in.pct_known) {
                pct = s_card_snap.supply_in.pct;
            }
            if (!test_gate_text(blk, pct, gtxt, sizeof(gtxt))) {
                copy_cap(gtxt, sizeof(gtxt), "当前状态不可开始待机体检");
            }
            ui_toast_show(gtxt, true);
            return;
        }
        s_test.viewing_last = false;
        s_test.view = DP_TEST_RUNNING;
        s_test.running = true;
        s_test.backend_finishing = false;
        memset(&s_test.cur, 0, sizeof(s_test.cur));
        s_test.cur.total_s = (uint32_t)s_test.dur_min * 60u;
        s_test.cur.remain_s = s_test.cur.total_s;
        if (pwrw_bridge_get_snapshot(&s_card_snap)) {
            s_test.cur.vbat_now_mv = s_card_snap.pwr.vbat_mv;
            s_test.cur.steady_start_mv = s_test.cur.vbat_now_mv;
            s_test.cur.vbat_end_mv = s_test.cur.vbat_now_mv;
        }
        break;
    }
    case ACT_TEST_LAST:
        if (s_test.has_last_report) {
            s_test.cur = s_test.last;
            s_test.view = DP_TEST_REPORT;
            s_test.viewing_last = true;
            s_test.running = false;
        }
        break;
    case ACT_TEST_CANCEL:
        pwrw_test_esp_request_cancel();
        s_test.backend_finishing = true;
        sync_test_backend_to_ui(true);
        break;
    case ACT_TEST_FINISH:
        if (s_test.view == DP_TEST_RUNNING || pwrw_test_esp_is_active()) {
            pwrw_test_esp_finish_early();
            s_test.backend_finishing = true;
            sync_test_backend_to_ui(true);
        }
        break;
    case ACT_TEST_AGAIN:
        s_test.viewing_last = false;
        s_test.view = DP_TEST_INTRO;
        s_test.running = false;
        s_test.backend_finishing = false;
        break;
    case ACT_TEST_FINISH_BACK:
        s_test.viewing_last = false;
        s_test.running = false;
        desk_shell_navigate(DESK_PAGE_PWR);
        break;
    case ACT_EXP_REDACT:
        s_redact_names = !s_redact_names;
        s_exp_error_banner[0] = '\0';
        break;
    case ACT_EXP_START: {
        const pwrw_export_gate_t g = pwrw_export_request_start(s_redact_names);
        s_exp_error_banner[0] = '\0';
        if (g == PWRW_EXPORT_GATE_OK) {
            s_exp_stage = DP_EXP_RUNNING;
            s_exp_started_by_ui = true;
            s_exp_cancel_pending_ui = false;
        } else if (g == PWRW_EXPORT_GATE_EXPORT_RUNNING) {
            s_exp_stage = DP_EXP_RUNNING;
            s_exp_started_by_ui = true;
        }
        break;
    }
    case ACT_EXP_CANCEL:
        pwrw_export_request_cancel();
        s_exp_cancel_pending_ui = true;
        s_exp_stage = DP_EXP_CONFIRM;
        ui_toast_show("已取消导出；未完成目录无 manifest，可忽略", true);
        break;
    case ACT_EXP_AGAIN:
        s_exp_stage = DP_EXP_CONFIRM;
        s_exp_started_by_ui = false;
        s_exp_cancel_pending_ui = false;
        s_exp_error_banner[0] = '\0';
        compute_preview_dir();
        break;
    default:
        break;
    }
}

static void ctl_cb(lv_event_t *e)
{
    dp_ctl_t *c = (dp_ctl_t *)lv_event_get_user_data(e);
    if (c == NULL || c->disabled || c->action == ACT_NONE) {
        return;
    }
    dp_action_run(c->action, c->index);
    if (s_created) {
        desk_pwr_render();
    }
}

static void kv_cb(lv_event_t *e)
{
    dp_kv_t *kv = (dp_kv_t *)lv_event_get_user_data(e);
    if (kv == NULL || !kv->clickable || !kv->enabled || kv->action == ACT_NONE) {
        return;
    }
    dp_action_run(kv->action, kv->index);
    if (s_created) {
        desk_pwr_render();
    }
}

// ---------- 主题与周期渲染入口 ----------

static void retheme_common(void)
{
    for (uint16_t i = 0u; i < s_lbls_n; ++i) lbl_apply_f(&s_lbls[i], true);
    for (uint16_t i = 0u; i < s_badges_n; ++i) badge_apply_f(&s_badges[i], true);
    for (uint16_t i = 0u; i < s_ctls_n; ++i) ctl_apply_f(&s_ctls[i], true);
    for (uint16_t i = 0u; i < s_kvs_n; ++i) {
        if (s_kvs[i].row != NULL) {
            lv_obj_set_style_border_color(s_kvs[i].row, D_LINE, 0);
        }
    }
    for (uint16_t i = 0u; i < s_panels_n; ++i) {
        lv_obj_t *p = s_panels[i];
        if (p != NULL) {
            lv_obj_set_style_bg_color(p, D_CARD, 0);
            lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(p, D_LINE, 0);
            lv_obj_set_style_border_width(p, D_CARD_BORDER ? 1 : 0, 0);
        }
    }
    for (uint16_t i = 0u; i < s_banners_n; ++i) {
        if (s_banners[i] != NULL) {
            lv_obj_set_style_bg_color(s_banners[i], D_NOTICE_BG, 0);
            lv_obj_set_style_bg_opa(s_banners[i], LV_OPA_COVER, 0);
        }
    }
    for (uint16_t i = 0u; i < s_bars_n; ++i) {
        lv_obj_set_style_bg_color(s_bar_tracks[i], D_CARD2, 0);
        lv_obj_set_style_bg_color(s_bar_fills[i], D_SYNC, 0);
    }
    for (uint16_t i = 0u; i < s_sym_n; ++i) {
        lv_obj_set_style_text_color(s_sym_objs[i], cr_color(s_sym_cr[i]), 0);
    }
    for (uint16_t i = 0u; i < s_dots_n; ++i) {
        lv_obj_set_style_bg_color(s_dots[i], D_INFO_TEXT, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    }
    const uint16_t hh = desk_theme_page_head_height();
    lv_obj_set_height(s_hu.hb.head, hh);
    lv_obj_set_height(s_ru.hb.head, hh);
    lv_obj_set_height(s_tu.hb.head, hh);
    lv_obj_set_height(s_eu.hb.head, hh);
}

void desk_pwr_apply_theme(void)
{
    if (!s_created) {
        return;
    }
    retheme_common();
    if (pwrw_bridge_get_snapshot(&s_snap)) {
        render_home(&s_snap);
        render_review(&s_snap);
        render_test(&s_snap);
        render_export(&s_snap);
    }
}

static uint32_t s_dp_perf_calls;
static uint32_t s_dp_perf_sum_us;
static uint32_t s_dp_perf_max_us;

static int64_t dp_now_us(void)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    return 0;
#endif
}

static void desk_pwr_render_w2(void)
{
    if (!s_created) {
        return;
    }
    sync_test_backend_to_ui(true);
    const desk_page_t cur = desk_shell_current();
    const bool is_w2 = cur == DESK_PAGE_PWR || cur == DESK_PAGE_PWR_REVIEW ||
                       cur == DESK_PAGE_PWR_TEST || cur == DESK_PAGE_PWR_EXPORT;
    if (!is_w2) {
        s_prev_cur = cur;
        return;
    }
    const bool entered = (cur != s_prev_cur);
    const desk_page_t prev = s_prev_cur;
    s_prev_cur = cur;

    if (!pwrw_bridge_get_snapshot(&s_snap)) {
        return;
    }

    if (entered) {
        if (cur == DESK_PAGE_PWR) {
                pwrw_bridge_request_refresh();
            uint8_t cmd = s_home_scroll_cmd;
            s_home_scroll_cmd = 0u;
            if (cmd == 0u && prev != DESK_PAGE_PWR_REVIEW) {
                cmd = 1u;
            }
            if (cmd != 0u && s_hu.hb.body != NULL) {
                render_home(&s_snap);
                lv_obj_update_layout(s_hu.hb.body);
                lv_obj_scroll_to_y(s_hu.hb.body, cmd == 2u ? 100000 : 0, LV_ANIM_OFF);
            }
        } else {
            lv_obj_t *b = cur == DESK_PAGE_PWR_REVIEW ? s_ru.hb.body
                        : (cur == DESK_PAGE_PWR_TEST ? s_tu.hb.body : s_eu.hb.body);
            if (b != NULL) {
                lv_obj_scroll_to_y(b, 0, LV_ANIM_OFF);
            }
        }
    }

    switch (cur) {
    case DESK_PAGE_PWR:
        render_home(&s_snap);
        break;
    case DESK_PAGE_PWR_REVIEW:
        render_review(&s_snap);
        break;
    case DESK_PAGE_PWR_TEST:
        render_test(&s_snap);
        break;
    case DESK_PAGE_PWR_EXPORT:
        render_export(&s_snap);
        break;
    default:
        break;
    }
}

void desk_pwr_render(void)
{
    const int64_t t0 = dp_now_us();
    desk_pwr_render_w2();
    const int64_t dt = dp_now_us() - t0;
    const uint32_t us = dt > 0 ? (uint32_t)dt : 0u;
    s_dp_perf_calls++;
    s_dp_perf_sum_us += us;
    if (us > s_dp_perf_max_us) {
        s_dp_perf_max_us = us;
    }
}

void desk_pwr_perf_stats(uint32_t *out_calls, uint32_t *out_sum_us, uint32_t *out_max_us,
                         bool reset_counters)
{
    if (out_calls != NULL) *out_calls = s_dp_perf_calls;
    if (out_sum_us != NULL) *out_sum_us = s_dp_perf_sum_us;
    if (out_max_us != NULL) *out_max_us = s_dp_perf_max_us;
    if (reset_counters) {
        s_dp_perf_calls = 0u;
        s_dp_perf_sum_us = 0u;
        s_dp_perf_max_us = 0u;
        s_dp_action_calls = 0u;
    }
}

void *desk_pwr_debug_body_obj(void)
{
    return (void *)s_hu.hb.body;
}

int32_t desk_pwr_debug_scroll_y(void)
{
    return s_hu.hb.body != NULL ? lv_obj_get_scroll_y(s_hu.hb.body) : -1;
}

uint32_t desk_pwr_debug_action_calls(void)
{
    return s_dp_action_calls;
}

void desk_pwr_create_pages(lv_obj_t *page_pwr, lv_obj_t *page_review,
                           lv_obj_t *page_test, lv_obj_t *page_export)
{
    s_lbls_n = s_badges_n = s_ctls_n = s_kvs_n = 0u;
    s_panels_n = s_banners_n = s_bars_n = 0u;
    s_sym_n = 0u;
    s_dots_n = 0u;
    s_redact_names = true;
    s_exp_from_settings = false;
    s_exp_stage = DP_EXP_CONFIRM;
    s_home_scroll_cmd = 1u;
    s_prev_cur = DESK_PAGE_HOME;

    build_home(page_pwr);
    build_review(page_review);
    build_test(page_test);
    build_export(page_export);
    compute_preview_dir();
    sync_test_backend_to_ui(false);
    s_created = true;
    desk_pwr_apply_theme();
}

#ifndef ESP_PLATFORM
// ---------- 仿真测试接口（不进目标符号表） ----------

lv_obj_t *lv_indev_search_obj(lv_obj_t *obj, lv_point_t *point);

static void refresh_cards_now(void)
{
#ifdef BEECORD_HAS_MED
    desk_widgets_render(desk_shell_med_snapshot());
#endif
}

static uint32_t s_mark_scroll_y;
static int32_t s_mark_pwr_body_scroll_y;

void desk_pwr_sim_reset_for_scene(void)
{
    pwrw_sim_bridge_reset_default();
    sim_backend_set_power(93u, false);
    desk_shell_set_power(93u, false);
    pwrw_sim_bridge_set_export_live_outcome(PWRW_EXPORT_ST_DONE, "medical_events.json", "ESP_ERR_TIMEOUT");
    pwrw_test_sim_reset();
    memset(&s_test, 0, sizeof(s_test));
    s_test.view = DP_TEST_INTRO;
    s_test.dur_min = 10u;
    s_rev_has_ov = false;
    s_exp_from_settings = false;
    s_exp_stage = DP_EXP_CONFIRM;
    s_redact_names = true;
    s_exp_cancel_pending_ui = false;
    s_exp_started_by_ui = false;
    s_exp_error_banner[0] = '\0';
    s_home_scroll_cmd = 1u;
    s_prev_cur = (desk_page_t)0xFFu;
    s_mark_scroll_y = 0u;
    s_mark_pwr_body_scroll_y = 0;
    compute_preview_dir();
    sync_test_backend_to_ui(false);
}

static void set_pwr_vbus_fields(pwrw_bridge_snapshot_t *e, bool vbus, bool charging, uint8_t pct,
                                uint16_t vbat, uint16_t vbus_mv, uint32_t interval_s)
{
    e->pwr.vbus_present = vbus;
    e->pwr.charging = charging;
    e->pwr.pct_known = true;
    e->pwr.ui_pct = pct;
    e->pwr.raw_pct = pct;
    e->pwr.smoothed_pct = pct;
    e->pwr.vbat_mv = vbat;
    e->pwr.last_raw_vbat_mv = vbat;
    e->pwr.sample_ok = true;
    e->pwr.diag_valid = true;
    e->pwr.diag.vbat_mv = vbat;
    e->pwr.diag.vbus_mv = vbus_mv;
    if (vbus) {
        e->pwr.diag.adc_valid_mask |= DIAG_ADC_VALID_VBUS;
        e->pwr.diag.flags |= DIAG_POWER_FLAG_VBUS_GOOD;
    } else {
        e->pwr.diag.adc_valid_mask &= (uint8_t)~DIAG_ADC_VALID_VBUS;
        e->pwr.diag.flags &= (uint16_t)~DIAG_POWER_FLAG_VBUS_GOOD;
    }
    e->interval_duration_s = interval_s;
    sim_backend_set_power(pct, charging);
    desk_shell_set_power(pct, charging);
    pwrw_sim_bridge_sync_derived();
}

static void fill_home_default_recent(pwrw_bridge_snapshot_t *e)
{
    e->recent_count = 3u;
    for (uint8_t i = 0u; i < 3u; ++i) {
        memset(&e->recent[i], 0, sizeof(e->recent[i]));
        e->recent[i].valid = true;
        e->recent[i].seq = 130u - i;
        e->recent[i].battery_pct = 93u;
        e->recent[i].vbat_mv = 4150u;
    }
    e->recent[0].reset_reason = PWRW_RESET_POWERON;
    e->recent[0].cls = PWRW_REVIEW_UNKNOWN_RESET;
    e->recent[0].detail_available = false;
    copy_cap(e->recent[0].time_label, sizeof(e->recent[0].time_label), "今天 07:00");
    copy_cap(e->recent[0].type_label, sizeof(e->recent[0].type_label), "电源键开机");

    e->recent[1].reset_reason = PWRW_RESET_POWERON;
    e->recent[1].cls = PWRW_REVIEW_NORMAL;
    e->recent[1].detail_available = false;
    copy_cap(e->recent[1].time_label, sizeof(e->recent[1].time_label), "昨天 23:18");
    copy_cap(e->recent[1].type_label, sizeof(e->recent[1].type_label), "手动关机 · 正常");

    e->recent[2].reset_reason = PWRW_RESET_USB;
    e->recent[2].cls = PWRW_REVIEW_USB;
    e->recent[2].detail_available = true;
    copy_cap(e->recent[2].time_label, sizeof(e->recent[2].time_label), "昨天 22:05");
    copy_cap(e->recent[2].type_label, sizeof(e->recent[2].type_label), "USB 复位 · 点按查看原因");
}

static uint8_t reason_enum_from_str(const char *s)
{
    if (s == NULL) return PWRW_TEST_REASON_DURATION;
    if (strcmp(s, "med") == 0) return PWRW_TEST_REASON_MED;
    if (strcmp(s, "usb") == 0) return PWRW_TEST_REASON_USB;
    if (strcmp(s, "rec") == 0) return PWRW_TEST_REASON_REC;
    if (strcmp(s, "low") == 0) return PWRW_TEST_REASON_LOW;
    if (strcmp(s, "fw") == 0) return PWRW_TEST_REASON_FW;
    if (strcmp(s, "metro") == 0) return PWRW_TEST_REASON_METRO;
    if (strcmp(s, "sd_io") == 0) return PWRW_TEST_REASON_SD_IO;
    return PWRW_TEST_REASON_DURATION;
}

static void seed_standard_last_report(pwrw_test_esp_status_t *ts)
{
    pwrw_test_sim_make_slot(&ts->last, "PL_W2T_0011.CSV", 600u, 600u, 600u, 0u,
                            4075u, 4064u, 93, 93, -1.10, true,
                            PWRW_TEST_STATUS_DONE, PWRW_TEST_REASON_DURATION);
    ts->has_last_report = true;
    (void)pwrw_test_format_slope_text(&ts->last.report, ts->last_slope_text,
                                      sizeof(ts->last_slope_text));
}

static void enter_test_scene(uint32_t elapsed_s, uint32_t eff_off_s, uint32_t lit_s,
                             uint32_t remain_s, uint16_t steady_mv, uint16_t end_mv,
                             uint8_t status, bool stopped, const char *reason)
{
    (void)stopped;
    pwrw_test_esp_status_t *ts = pwrw_test_sim_edit();
    const bool is_running = (remain_s > 0u && status == PWRW_TEST_STATUS_DONE);
    ts->dur_min = 10u;
    ts->total_s = 600u;
    ts->vbat_now_mv = end_mv > 0u ? end_mv : 4064u;
    ts->pct_now = 93u;
    if (is_running) {
        ts->stage = PWRW_TEST_STAGE_RUNNING;
        ts->running = true;
        ts->finishing = false;
        ts->remain_s = remain_s;
        ts->elapsed_s = elapsed_s;
        ts->eff_off_s = eff_off_s;
        ts->lit_s = lit_s;
        pwrw_test_sim_set_frozen(true);
    } else {
        const double slope = eff_off_s > 0u
                                 ? ((double)end_mv - (double)steady_mv) / ((double)eff_off_s / 60.0)
                                 : 0.0;
        const bool has_slope = eff_off_s >= PWRW_TEST_MIN_SLOPE_EFF_S && steady_mv > 0u && end_mv > 0u;
        const uint8_t r_enum = reason_enum_from_str(reason);
        pwrw_test_report_slot_t slot;
        pwrw_test_sim_make_slot(&slot, "PL_W2T_0012.CSV", 600u, elapsed_s, eff_off_s, lit_s,
                                steady_mv, end_mv, 93, 93, slope, has_slope, status, r_enum);
        ts->cur = slot;
        ts->stage = PWRW_TEST_STAGE_REPORT;
        ts->running = false;
        ts->finishing = false;
        ts->remain_s = 0u;
        ts->eff_off_s = eff_off_s;
        ts->lit_s = lit_s;
        ts->elapsed_s = elapsed_s;
        pwrw_test_sim_set_frozen(true);
    }
    pwrw_test_sim_commit();
}

static bool card_scene_scroll_to_pwr(void)
{
    lv_obj_t *list = desk_widgets_sim_list_obj();
    const int ps = desk_widgets_sim_pwr_slot();
    if (list == NULL || ps < 0) {
        return false;
    }
    lv_obj_t *card = desk_widgets_sim_card_obj((uint8_t)ps);
    if (card == NULL) {
        return false;
    }
    lv_obj_update_layout(list);
    lv_area_t la, a;
    lv_obj_get_coords(list, &la);
    lv_obj_get_coords(card, &a);
    const int32_t dy = (int32_t)a.y1 - (int32_t)la.y1;
    lv_obj_scroll_to_y(list, lv_obj_get_scroll_y(list) + dy, LV_ANIM_OFF);
    lv_obj_update_layout(list);
    return true;
}

bool desk_pwr_sim_apply_scene(const char *name)
{
    if (name == NULL || strncmp(name, "pwr-", 4) != 0) {
        return false;
    }
    desk_pwr_sim_reset_for_scene();
    pwrw_bridge_snapshot_t *e = pwrw_sim_bridge_edit();
    if (strcmp(name, "pwr-widgets") == 0 || strcmp(name, "pwr-widgets-charging") == 0 ||
        strcmp(name, "pwr-widgets-usb-full") == 0 || strcmp(name, "pwr-widgets-low") == 0 ||
        strcmp(name, "pwr-widgets-incident") == 0) {
        if (strcmp(name, "pwr-widgets-charging") == 0) {
            set_pwr_vbus_fields(e, true, true, 93u, 4140u, 4971u, 720u);
            e->pwr.diag.vsys_mv = 4380u;
        } else if (strcmp(name, "pwr-widgets-usb-full") == 0) {
            set_pwr_vbus_fields(e, true, false, 100u, 4151u, 5114u, 720u);
            e->pwr.diag.vsys_mv = 4400u;
        } else if (strcmp(name, "pwr-widgets-low") == 0) {
            set_pwr_vbus_fields(e, false, false, 12u, 3680u, 0u, 8100u);
            e->pwr.diag.vsys_mv = 3684u;
        } else if (strcmp(name, "pwr-widgets-incident") == 0) {
            pwrw_sim_bridge_set_review_scenario(PWRW_REVIEW_LOSS, true, 4140u, 93u, "今天 08:42");
        }
        pwrw_sim_bridge_sync_derived();
        refresh_cards_now();
        desk_shell_navigate(DESK_PAGE_WIDGETS);
        refresh_cards_now();
        if (strcmp(name, "pwr-widgets") != 0) {
            (void)card_scene_scroll_to_pwr();
        } else if (desk_widgets_sim_list_obj() != NULL) {
            lv_obj_scroll_to_y(desk_widgets_sim_list_obj(), 0, LV_ANIM_OFF);
        }
        s_prev_cur = DESK_PAGE_WIDGETS;
        s_home_scroll_cmd = 0u;
        desk_widgets_render(desk_shell_med_snapshot());
        return true;
    }

    if (strcmp(name, "pwr-settings-entry") == 0) {
        s_exp_from_settings = true;
        desk_shell_navigate(DESK_PAGE_SETTINGS);
        s_prev_cur = DESK_PAGE_SETTINGS;
        s_home_scroll_cmd = 0u;
        return true;
    }

    if (strcmp(name, "pwr-home") == 0 || strcmp(name, "pwr-home-scrolled") == 0 ||
        strcmp(name, "pwr-charging") == 0 || strcmp(name, "pwr-usb-full") == 0 ||
        strcmp(name, "pwr-low") == 0 || strcmp(name, "pwr-unknown") == 0 ||
        strcmp(name, "pwr-health-recovered") == 0 || strcmp(name, "pwr-health-bus-recovered") == 0 ||
        strcmp(name, "pwr-health-fail") == 0) {
        fill_home_default_recent(e);
        if (strcmp(name, "pwr-charging") == 0) {
            set_pwr_vbus_fields(e, true, true, 93u, 4140u, 4971u, 720u);
            e->pwr.diag.vsys_mv = 4380u;
            e->pwr.diag.die_raw = 6924u; // 39.5°C
        } else if (strcmp(name, "pwr-usb-full") == 0) {
            set_pwr_vbus_fields(e, true, false, 100u, 4151u, 5114u, 720u);
            e->pwr.diag.vsys_mv = 4400u;
            e->pwr.diag.die_raw = 6926u; // 39.4°C
        } else if (strcmp(name, "pwr-low") == 0) {
            set_pwr_vbus_fields(e, false, false, 12u, 3680u, 0u, 8100u);
            e->pwr.diag.vsys_mv = 3684u;
        } else if (strcmp(name, "pwr-unknown") == 0) {
            e->pwr.pct_known = false;
            e->pwr.ui_pct = 0xFFu;
            e->pwr.raw_pct = 0xFFu;
            e->pwr.smoothed_pct = 0xFFu;
            e->pwr.vbat_mv = 0u;
            e->pwr.sample_ok = false;
            e->pwr.diag.vbat_mv = 0u;
            e->pwr.diag.vsys_mv = 0u;
            e->pwr.diag.adc_valid_mask &= (uint8_t)~(DIAG_ADC_VALID_DIE | DIAG_ADC_VALID_VBAT | DIAG_ADC_VALID_VSYS);
            e->health = PWRW_HEALTH_UNKNOWN;
        } else if (strcmp(name, "pwr-health-recovered") == 0) {
            e->pwr.rail_drift_events = 1u;
            e->pwr.i2c_recover_ok = 4u;
        } else if (strcmp(name, "pwr-health-bus-recovered") == 0) {
            set_pwr_vbus_fields(e, true, false, 100u, 4154u, 5119u, 3812u);
            e->pwr.diag.vsys_mv = 4400u;
            e->pwr.i2c_first_err = 3u;
            e->pwr.i2c_recover_ok = 2u;
            e->pwr.i2c_resync_fail = 1u;
            e->pwr.consec_sample_errs = 0u;
        } else if (strcmp(name, "pwr-health-fail") == 0) {
            e->pwr.rail_fix_fail = 1u;
        }
        pwrw_sim_bridge_sync_derived();
        refresh_cards_now();
        desk_shell_navigate(DESK_PAGE_PWR);
        desk_pwr_apply_theme();
        if (s_hu.hb.body != NULL) {
            lv_obj_update_layout(s_hu.hb.body);
            if (strcmp(name, "pwr-home-scrolled") == 0) {
                lv_obj_scroll_to_y(s_hu.hb.body, 100000, LV_ANIM_OFF);
            } else {
                lv_obj_scroll_to_y(s_hu.hb.body, 0, LV_ANIM_OFF);
            }
            lv_obj_update_layout(s_hu.hb.body);
        }
        s_prev_cur = DESK_PAGE_PWR;
        s_home_scroll_cmd = 0u;
        return true;
    }

    if (strcmp(name, "pwr-review-loss") == 0 || strcmp(name, "pwr-review-lowvolt") == 0 ||
        strcmp(name, "pwr-review-panic") == 0 || strcmp(name, "pwr-review-usb") == 0) {
        pwrw_review_class_t cls = PWRW_REVIEW_LOSS;
        const char *tl = "今天 08:42";
        uint16_t vbat = 4140u;
        uint8_t pct = 93u;
        if (strcmp(name, "pwr-review-lowvolt") == 0) {
            cls = PWRW_REVIEW_LOWVOLT; tl = "昨天 21:16"; vbat = 3440u; pct = 6u;
        } else if (strcmp(name, "pwr-review-panic") == 0) {
            cls = PWRW_REVIEW_PANIC; tl = "昨天 16:08";
        } else if (strcmp(name, "pwr-review-usb") == 0) {
            cls = PWRW_REVIEW_USB; tl = "今天 09:09";
        }
        pwrw_sim_bridge_set_review_scenario(cls, true, vbat, pct, tl);
        s_rev_has_ov = false;
        refresh_cards_now();
        desk_shell_navigate(DESK_PAGE_PWR_REVIEW);
        s_prev_cur = DESK_PAGE_PWR_REVIEW;
        s_home_scroll_cmd = 0u;
        if (s_ru.hb.body != NULL) {
            lv_obj_scroll_to_y(s_ru.hb.body, 0, LV_ANIM_OFF);
            lv_obj_update_layout(s_ru.hb.body);
        }
        return true;
    }

    if (strncmp(name, "pwr-test-", 9) == 0) {
        pwrw_test_esp_status_t *ts = pwrw_test_sim_edit();
        ts->stage = PWRW_TEST_STAGE_IDLE;
        ts->running = false;
        ts->finishing = false;
        ts->has_last_report = false;
        ts->last_incomplete = false;
        ts->dur_min = 10u;
        ts->total_s = 600u;
        ts->elapsed_s = 0u;
        ts->remain_s = 0u;
        ts->eff_off_s = 0u;
        ts->lit_s = 0u;

        int desired_view = DP_TEST_INTRO;
        if (strcmp(name, "pwr-test-intro") == 0) {
            seed_standard_last_report(ts);
        } else if (strcmp(name, "pwr-test-need-unplug") == 0) {
            set_pwr_vbus_fields(e, true, false, 93u, 4064u, 4971u, 8100u);
        } else if (strcmp(name, "pwr-test-rec-block") == 0) {
            e->rec_busy = true;
        } else if (strcmp(name, "pwr-test-running") == 0) {
            enter_test_scene(156u, 95u, 0u, 444u, 4075u, 4064u, PWRW_TEST_STATUS_DONE, false, "");
            desired_view = DP_TEST_RUNNING;
        } else if (strcmp(name, "pwr-test-done") == 0) {
            enter_test_scene(600u, 600u, 0u, 0u, 4075u, 4064u, PWRW_TEST_STATUS_DONE, false, "");
            desired_view = DP_TEST_REPORT;
        } else if (strcmp(name, "pwr-test-done-lit") == 0) {
            enter_test_scene(600u, 480u, 120u, 0u, 4072u, 4064u, PWRW_TEST_STATUS_DONE, false, "");
            desired_view = DP_TEST_REPORT;
        } else if (strcmp(name, "pwr-test-stop-med") == 0) {
            enter_test_scene(380u, 372u, 8u, 0u, 4070u, 4065u, PWRW_TEST_STATUS_ABORTED, true, "med");
            desired_view = DP_TEST_REPORT;
        } else if (strcmp(name, "pwr-test-stop-usb") == 0) {
            enter_test_scene(365u, 360u, 5u, 0u, 4070u, 4064u, PWRW_TEST_STATUS_ABORTED, true, "usb");
            desired_view = DP_TEST_REPORT;
        } else {
            return false;
        }
        pwrw_test_sim_commit();
        pwrw_sim_bridge_sync_derived();
        refresh_cards_now();
        desk_shell_navigate(DESK_PAGE_PWR_TEST);
        sync_test_backend_to_ui(false);
        s_test.view = desired_view;
        s_test.viewing_last = false;
        s_prev_cur = DESK_PAGE_PWR_TEST;
        s_home_scroll_cmd = 0u;
        if (s_tu.hb.body != NULL) {
            lv_obj_update_layout(s_tu.hb.body);
            lv_obj_scroll_to_y(s_tu.hb.body, 0, LV_ANIM_OFF);
            lv_obj_update_layout(s_tu.hb.body);
        }
        return true;
    }

    if (strncmp(name, "pwr-export-", 11) == 0) {
        const char *sub = name + 11;
        s_exp_from_settings = false;
        s_redact_names = true;
        s_exp_started_by_ui = false;
        s_exp_cancel_pending_ui = false;
        s_exp_error_banner[0] = '\0';
        s_exp_stage = DP_EXP_CONFIRM;

        if (strcmp(sub, "confirm") == 0) {
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_IDLE, 0u, 8u, 0u);
        } else if (strcmp(sub, "nocard") == 0) {
            e->sd_mounted = false;
            sim_backend_set_storage(DEVICE_STORAGE_UNAVAILABLE);
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_IDLE, 0u, 8u, 0u);
        } else if (strcmp(sub, "rec") == 0) {
            e->rec_busy = true;
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_IDLE, 0u, 8u, 0u);
        } else if (strcmp(sub, "running") == 0) {
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_RUNNING, 3u, 8u, 45u);
            s_exp_stage = DP_EXP_RUNNING;
        } else if (strcmp(sub, "done") == 0) {
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_DONE, 8u, 8u, 100u);
            e->review_in.coredump_present = true;
            s_exp_stage = DP_EXP_DONE;
        } else if (strcmp(sub, "partial") == 0) {
            pwrw_sim_bridge_set_export_preset(PWRW_EXPORT_ST_PARTIAL, 7u, 8u, 88u);
            s_exp_stage = DP_EXP_PARTIAL;
        } else {
            return false;
        }
        pwrw_sim_bridge_sync_derived();
        compute_preview_dir();
        refresh_cards_now();
        desk_shell_navigate(DESK_PAGE_PWR_EXPORT);
        s_prev_cur = DESK_PAGE_PWR_EXPORT;
        s_home_scroll_cmd = 0u;
        if (s_eu.hb.body != NULL) {
            lv_obj_update_layout(s_eu.hb.body);
            lv_obj_scroll_to_y(s_eu.hb.body, 0, LV_ANIM_OFF);
            lv_obj_update_layout(s_eu.hb.body);
        }
        return true;
    }

    return false;
}

static dp_ctl_t *ctl_for_op(uint8_t op)
{
    switch (op) {
    case 53:
        switch (desk_shell_current()) {
        case DESK_PAGE_PWR: return s_hu.hb.back;
        case DESK_PAGE_PWR_REVIEW: return s_ru.hb.back;
        case DESK_PAGE_PWR_TEST: return s_tu.hb.back;
        case DESK_PAGE_PWR_EXPORT: return s_eu.hb.back;
        default: return s_hu.hb.back;
        }
    case 54: return s_hu.btn_test;
    case 55: return s_hu.btn_exp;
    case 56: return s_hu.hint;
    case 57: return s_hu.banner;
    case 62: return s_ru.btn_ack;
    case 63: return s_ru.btn_exp;
    case 64: return s_tu.dur_btns[0];
    case 65: return s_tu.dur_btns[1];
    case 66: return s_tu.dur_btns[2];
    case 67: return s_tu.start_btn;
    case 68: return s_tu.last_row;
    case 69: return s_tu.run_cancel;
    case 70: return s_tu.run_finish;
    case 71: return s_tu.rep_again;
    case 72: return s_tu.rep_done;
    case 73: return s_eu.c_toggle;
    case 74: return s_eu.c_start;
    case 75: return s_eu.run_cancel;
    case 76: return !lv_obj_is_hidden(s_eu.done_box) ? s_eu.d_again : s_eu.p_again;
    case 77: return !lv_obj_is_hidden(s_eu.done_box) ? s_eu.d_done : s_eu.p_done;
    default: return NULL;
    }
}

static dp_kv_t *kv_for_op(uint8_t op)
{
    if (op >= 58u && op <= 60u) {
        return s_hu.boot_kv[op - 58u];
    }
    return NULL;
}

lv_obj_t *desk_pwr_sim_op_obj(uint8_t op)
{
    if (op == 52u) {
        const int ps = desk_widgets_sim_pwr_slot();
        return ps >= 0 ? desk_widgets_sim_card_obj((uint8_t)ps) : NULL;
    }
    dp_ctl_t *c = ctl_for_op(op);
    if (c != NULL) {
        return c->obj;
    }
    dp_kv_t *kv = kv_for_op(op);
    return kv != NULL ? kv->row : NULL;
}

bool desk_pwr_sim_btn_disabled(uint8_t op)
{
    dp_ctl_t *c = ctl_for_op(op);
    if (c != NULL) {
        return c->disabled;
    }
    dp_kv_t *kv = kv_for_op(op);
    if (kv != NULL) {
        return !kv->enabled;
    }
    return false;
}

void desk_pwr_sim_set_test_running(bool running, uint32_t remain_s)
{
    pwrw_test_esp_status_t *ts = pwrw_test_sim_edit();
    if (running) {
        ts->stage = PWRW_TEST_STAGE_RUNNING;
        ts->running = true;
        ts->finishing = false;
        ts->dur_min = 10u;
        ts->total_s = 600u;
        ts->remain_s = remain_s > 600u ? 600u : remain_s;
        ts->elapsed_s = 600u - ts->remain_s;
        ts->eff_off_s = ts->elapsed_s > 60u ? ts->elapsed_s - 60u : 0u;
        ts->vbat_now_mv = 4064u;
        pwrw_test_sim_set_frozen(true);
    } else {
        ts->stage = PWRW_TEST_STAGE_IDLE;
        ts->running = false;
        ts->finishing = false;
    }
    pwrw_test_sim_commit();
    sync_test_backend_to_ui(false);
    refresh_cards_now();
}

void desk_pwr_sim_set_test_view_report(uint32_t elapsed_s, uint32_t eff_off_s, uint32_t lit_s,
                                       bool stopped, const char *end_reason)
{
    enter_test_scene(elapsed_s, eff_off_s, lit_s, 0u, 4075u,
                     eff_off_s > 0u ? (uint16_t)(4075u - eff_off_s / 600u) : 4064u,
                     stopped ? PWRW_TEST_STATUS_ABORTED : PWRW_TEST_STATUS_DONE,
                     stopped, end_reason);
    sync_test_backend_to_ui(false);
    s_test.view = DP_TEST_REPORT;
    if (desk_shell_current() == DESK_PAGE_PWR_TEST) {
        desk_pwr_render();
    }
}

void desk_pwr_sim_set_last_report(const char *slope_text)
{
    pwrw_test_esp_status_t *ts = pwrw_test_sim_edit();
    seed_standard_last_report(ts);
    if (slope_text != NULL && strcmp(slope_text, "-1.10 mV/min") != 0) {
        copy_cap(ts->last_slope_text, sizeof(ts->last_slope_text), slope_text);
    }
    pwrw_test_sim_commit();
    sync_test_backend_to_ui(false);
}

void desk_pwr_sim_act(uint8_t act, int32_t arg)
{
    pwrw_bridge_snapshot_t *e = pwrw_sim_bridge_edit();
    switch (act) {
    case 105:
        if (arg == 1) {
            set_pwr_vbus_fields(e, true, true, 93u, 4140u, 4971u, 720u);
            e->pwr.diag.vsys_mv = 4380u;
        } else if (arg == 2) {
            set_pwr_vbus_fields(e, true, false, 100u, 4151u, 5114u, 720u);
            e->pwr.diag.vsys_mv = 4400u;
        } else if (arg == 3) {
            set_pwr_vbus_fields(e, true, false, 85u, 4010u, 4971u, 720u);
            e->pwr.diag.vsys_mv = 4350u;
        } else {
            set_pwr_vbus_fields(e, false, false, 93u, 4064u, 0u, 8100u);
            e->pwr.diag.vsys_mv = 4071u;
        }
        pwrw_sim_bridge_sync_derived();
        break;
    case 106:
        desk_pwr_sim_set_test_running(arg > 0, arg > 0 ? (uint32_t)arg : 0u);
        desk_pwr_render();
        return;
    case 107:
        pwrw_sim_bridge_set_review_scenario(PWRW_REVIEW_LOSS, arg != 0, 4140u, 93u, "今天 08:42");
        break;
    case 108:
        pwrw_sim_bridge_simulated_reboot();
        break;
    case 109:
        e->rec_busy = (arg != 0);
        break;
    case 110:
        e->sd_mounted = (arg != 0);
        sim_backend_set_storage(arg != 0 ? DEVICE_STORAGE_MOUNTED : DEVICE_STORAGE_UNAVAILABLE);
        break;
    case 111:
        if (desk_widgets_sim_list_obj() != NULL) {
            s_mark_scroll_y = (uint32_t)lv_obj_get_scroll_y(desk_widgets_sim_list_obj());
        }
        return;
    case 112:
        e->pwr.pct_known = (arg >= 0 && arg <= 100);
        e->pwr.ui_pct = (uint8_t)(arg < 0 ? 0 : (arg > 100 ? 100 : arg));
        e->pwr.raw_pct = e->pwr.ui_pct;
        e->pwr.smoothed_pct = e->pwr.ui_pct;
        e->pwr.vbat_mv = (uint16_t)(3650 + (int)e->pwr.ui_pct * 5);
        e->pwr.diag.vbat_mv = e->pwr.vbat_mv;
        sim_backend_set_power(e->pwr.ui_pct, e->pwr.charging);
        pwrw_sim_bridge_sync_derived();
        break;
    case 113:
        pwrw_sim_bridge_set_export_live_outcome(PWRW_EXPORT_ST_PARTIAL,
                                                "medical_events.json", "用药事件存储读取超时");
        return;
    case 114:
        if (desk_widgets_sim_list_obj() != NULL) {
            lv_obj_scroll_to_y(desk_widgets_sim_list_obj(), arg, LV_ANIM_OFF);
            lv_obj_update_layout(desk_widgets_sim_list_obj());
        }
        return;
    case 116:
        if (s_hu.hb.body != NULL) {
            s_mark_pwr_body_scroll_y = lv_obj_get_scroll_y(s_hu.hb.body);
        }
        return;
    case 117:
        if (s_hu.hb.body != NULL) {
            lv_obj_update_layout(s_hu.hb.body);
            lv_obj_scroll_to_y(s_hu.hb.body, arg, LV_ANIM_OFF);
            lv_obj_update_layout(s_hu.hb.body);
        }
        return;
    case 115:
        pwrw_test_sim_edit()->last_incomplete = (arg != 0);
        pwrw_test_sim_commit();
        sync_test_backend_to_ui(false);
        if (desk_shell_current() == DESK_PAGE_PWR_TEST) {
            desk_pwr_render();
        }
        return;
    default:
        return;
    }
    refresh_cards_now();
    desk_pwr_render();
}

static bool chain_hidden_self(const lv_obj_t *o)
{
    const lv_obj_t *p = o;
    while (p != NULL) {
        if (lv_obj_is_hidden(p)) {
            return true;
        }
        p = lv_obj_get_parent(p);
    }
    return false;
}

static bool obj_fits_body(lv_obj_t *o, lv_obj_t *body)
{
    if (o == NULL || body == NULL || chain_hidden_self(o)) {
        return false;
    }
    lv_obj_update_layout(body);
    lv_area_t a, ba;
    lv_obj_get_coords(o, &a);
    lv_obj_get_coords(body, &ba);
    return a.y1 >= ba.y1 - 1 && a.y2 <= ba.y2 + 1 && a.y2 > a.y1;
}

static bool token_eq_val(const char *tok, const char *key, const char **val_out)
{
    const size_t klen = strlen(key);
    if (strncmp(tok, key, klen) != 0 || tok[klen] != '=') {
        return false;
    }
    *val_out = tok + klen + 1;
    return true;
}

bool desk_pwr_sim_eval_token(const char *tok)
{
    if (tok == NULL) {
        return false;
    }
    const desk_page_t cur = desk_shell_current();
    if (strcmp(tok, "w2-page-widgets") == 0) return cur == DESK_PAGE_WIDGETS;
    if (strcmp(tok, "w2-page-pwr") == 0) return cur == DESK_PAGE_PWR;
    if (strcmp(tok, "w2-page-review") == 0) return cur == DESK_PAGE_PWR_REVIEW;
    if (strcmp(tok, "w2-page-test") == 0) return cur == DESK_PAGE_PWR_TEST;
    if (strcmp(tok, "w2-page-export") == 0) return cur == DESK_PAGE_PWR_EXPORT;
    if (strcmp(tok, "w2-page-settings") == 0) return cur == DESK_PAGE_SETTINGS;
    if (strcmp(tok, "w2-page-home") == 0) return cur == DESK_PAGE_HOME;
    if (strcmp(tok, "w2-nav-widgets") == 0) return desk_shell_sim_nav_active_index() == 2;
    if (strcmp(tok, "w2-nav-settings") == 0) return desk_shell_sim_nav_active_index() == 4;

    if (strcmp(tok, "w2-cards-4") == 0) return desk_widgets_sim_card_count() == 4u;
    if (strcmp(tok, "w2-pwr-slot-2") == 0) return desk_widgets_sim_pwr_slot() == 2;
    if (strcmp(tok, "w2-met-slot-1") == 0) return desk_widgets_sim_metronome_slot() == 1;
    if (strcmp(tok, "w2-hanoi-slot-3") == 0) return desk_widgets_sim_hanoi_slot() == 3;
    if (strcmp(tok, "w2-card-target-pwr") == 0) return desk_pwr_card_target_page() == DESK_PAGE_PWR;
    if (strcmp(tok, "w2-card-target-review") == 0) return desk_pwr_card_target_page() == DESK_PAGE_PWR_REVIEW;
    if (strcmp(tok, "w2-card-target-test") == 0) return desk_pwr_card_target_page() == DESK_PAGE_PWR_TEST;

    const char *val = NULL;
    if (token_eq_val(tok, "w2-card-pill", &val)) {
        const int ps = desk_widgets_sim_pwr_slot();
        lv_obj_t *l = ps >= 0 ? desk_widgets_sim_card_pill_label((uint8_t)ps) : NULL;
        return l != NULL && strcmp(lv_label_get_text(l), val) == 0;
    }
    if (token_eq_val(tok, "w2-card-big", &val)) {
        const int ps = desk_widgets_sim_pwr_slot();
        lv_obj_t *l = ps >= 0 ? desk_widgets_sim_card_big_label((uint8_t)ps) : NULL;
        return l != NULL && strcmp(lv_label_get_text(l), val) == 0;
    }
    if (token_eq_val(tok, "w2-card-desc", &val)) {
        const int ps = desk_widgets_sim_pwr_slot();
        lv_obj_t *l = ps >= 0 ? desk_widgets_sim_card_desc_label((uint8_t)ps) : NULL;
        return l != NULL && strstr(lv_label_get_text(l), val) != NULL;
    }

    if (token_eq_val(tok, "w2-unread", &val)) {
        pwrw_bridge_snapshot_t sn;
        if (!pwrw_bridge_get_snapshot(&sn)) return false;
        return sn.has_unread_review == (strcmp(val, "1") == 0);
    }
    if (strcmp(tok, "w2-ack-nvs-wrote") == 0) {
        return pwrw_sim_bridge_ack_nvs_write_count() > 0u;
    }
    if (strcmp(tok, "w2-nvs-ack-eq-seq") == 0) {
        pwrw_bridge_snapshot_t sn;
        return pwrw_bridge_get_snapshot(&sn) && pwrw_sim_bridge_ack_seq_nvs() == sn.review_in.seq;
    }
    if (strcmp(tok, "w2-refresh-req") == 0) {
        return pwrw_sim_bridge_refresh_req_count() >= 1u;
    }

    if (token_eq_val(tok, "w2-test-view", &val)) {
        if (strcmp(val, "intro") == 0) return s_test.view == DP_TEST_INTRO;
        if (strcmp(val, "running") == 0) return s_test.view == DP_TEST_RUNNING;
        if (strcmp(val, "report") == 0) return s_test.view == DP_TEST_REPORT;
        return false;
    }
    if (token_eq_val(tok, "w2-test-dur", &val)) {
        return s_test.dur_min == (uint8_t)strtol(val, NULL, 10);
    }
    if (token_eq_val(tok, "w2-test-incomplete", &val)) {
        return s_test.last_incomplete == (strcmp(val, "1") == 0);
    }
    if (strcmp(tok, "w2-test-start-fit") == 0) {
        return obj_fits_body(s_tu.start_btn->obj, s_tu.hb.body);
    }
    if (strcmp(tok, "w2-test-last-visible") == 0) {
        return s_tu.last_row != NULL && !chain_hidden_self(s_tu.last_row->obj);
    }
    if (strcmp(tok, "w2-test-last-hidden") == 0) {
        return s_tu.last_row != NULL && chain_hidden_self(s_tu.last_row->obj);
    }
    if (strcmp(tok, "w2-test-start-dis") == 0) return s_tu.start_btn != NULL && s_tu.start_btn->disabled;
    if (strcmp(tok, "w2-test-start-en") == 0) return s_tu.start_btn != NULL && !s_tu.start_btn->disabled;
    if (token_eq_val(tok, "w2-last-slope", &val)) {
        return strcmp(s_test.last_slope_text, val) == 0;
    }

    if (token_eq_val(tok, "w2-exp-stage", &val)) {
        if (strcmp(val, "confirm") == 0) return s_exp_stage == DP_EXP_CONFIRM;
        if (strcmp(val, "running") == 0) return s_exp_stage == DP_EXP_RUNNING;
        if (strcmp(val, "done") == 0) return s_exp_stage == DP_EXP_DONE;
        if (strcmp(val, "partial") == 0) return s_exp_stage == DP_EXP_PARTIAL;
        return false;
    }
    if (token_eq_val(tok, "w2-redact", &val)) {
        return s_redact_names == (strcmp(val, "1") == 0);
    }
    if (strcmp(tok, "w2-exp-start-dis") == 0) return s_eu.c_start != NULL && s_eu.c_start->disabled;
    if (strcmp(tok, "w2-exp-start-en") == 0) return s_eu.c_start != NULL && !s_eu.c_start->disabled;

    if (token_eq_val(tok, "w2-review-title", &val)) {
        return s_ru.title != NULL && strcmp(lv_label_get_text(s_ru.title->lab), val) == 0;
    }
    if (strcmp(tok, "w2-home-test-dis") == 0) {
        return s_hu.btn_test != NULL && s_hu.btn_test->disabled;
    }
    if (strcmp(tok, "w2-home-test-en") == 0) {
        return s_hu.btn_test != NULL && !s_hu.btn_test->disabled;
    }
    if (token_eq_val(tok, "w2-btn-dis", &val)) {
        return desk_pwr_sim_btn_disabled((uint8_t)strtol(val, NULL, 10));
    }
    if (token_eq_val(tok, "w2-btn-en", &val)) {
        return !desk_pwr_sim_btn_disabled((uint8_t)strtol(val, NULL, 10));
    }

    if (strcmp(tok, "w2-home-fold-ok") == 0) {
        lv_obj_t *b = s_hu.hb.body;
        if (b == NULL || chain_hidden_self(s_hu.hero)) return false;
        lv_obj_update_layout(b);
        lv_area_t ba, t1a;
        lv_obj_get_coords(b, &ba);
        if (s_hu.t1 == NULL || s_hu.t1->lab == NULL) return false;
        lv_obj_get_coords(s_hu.t1->lab, &t1a);
        const bool hero_ok = obj_fits_body(s_hu.hero, b);
        const bool btns_ok = obj_fits_body(s_hu.btn_test->obj, b) && obj_fits_body(s_hu.btn_exp->obj, b);
        const bool health_ok = obj_fits_body(s_hu.health, b);
        const bool hint_ok = obj_fits_body(s_hu.hint->obj, b);
        const bool t1_below = t1a.y1 > ba.y2;
        if (!(hero_ok && btns_ok && health_ok && hint_ok && t1_below)) {
            fprintf(stderr, "[w2-fold] hero=%d btns=%d health=%d hint=%d t1_below=%d (hint.y2 vs body.y2 / t1.y1)\n",
                    hero_ok, btns_ok, health_ok, hint_ok, t1_below);
            lv_area_t ha, hia;
            lv_obj_get_coords(s_hu.hero, &ha);
            lv_obj_get_coords(s_hu.hint->obj, &hia);
            fprintf(stderr, "[w2-fold] body=[%d,%d] hero=[%d,%d] hint=[%d,%d] t1.y1=%d\n",
                    (int)ba.y1, (int)ba.y2, (int)ha.y1, (int)ha.y2,
                    (int)hia.y1, (int)hia.y2, (int)t1a.y1);
            return false;
        }
        return true;
    }
    if (strcmp(tok, "w2-health-i2c-recovered") == 0) {
        if (s_hu.health_badge == NULL || s_hu.health_badge->lab == NULL || s_hu.health_l1 == NULL ||
            s_hu.health_l1->lab == NULL || s_hu.banner == NULL || s_hu.banner->obj == NULL) return false;
        return strcmp(lv_label_get_text(s_hu.health_badge->lab), "已自愈") == 0 &&
               s_hu.health_badge->tone == 2 &&
               strcmp(lv_label_get_text(s_hu.health_l1->lab), "总线曾波动已恢复 · 当前采样正常") == 0 &&
               lv_obj_is_hidden(s_hu.banner->obj);
    }
    if (strcmp(tok, "w2-health-fail-banner") == 0) {
        if (s_hu.health_badge == NULL || s_hu.health_badge->lab == NULL || s_hu.banner == NULL ||
            s_hu.banner->obj == NULL || s_hu.banner_lab == NULL || s_hu.banner_lab->lab == NULL) return false;
        return strcmp(lv_label_get_text(s_hu.health_badge->lab), "需检查") == 0 &&
               s_hu.health_badge->tone == 3 &&
               !lv_obj_is_hidden(s_hu.banner->obj) &&
               strcmp(lv_label_get_text(s_hu.banner_lab->lab), "供电保护异常 · 当前读数可能不准，建议导出诊断") == 0;
    }
    if (strcmp(tok, "w2-review-btns-fit") == 0) {
        return obj_fits_body(s_ru.btn_ack->obj, s_ru.hb.body) &&
               obj_fits_body(s_ru.btn_exp->obj, s_ru.hb.body);
    }
    if (strcmp(tok, "w2-test-btn-fit") == 0) {
        if (s_test.view == DP_TEST_INTRO) {
            bool ok = obj_fits_body(s_tu.start_btn->obj, s_tu.hb.body);
            if (s_test.has_last_report) {
                ok = ok && obj_fits_body(s_tu.last_row->obj, s_tu.hb.body);
            }
            return ok;
        }
        if (s_test.view == DP_TEST_RUNNING) {
            return obj_fits_body(s_tu.run_cancel->obj, s_tu.hb.body) &&
                   obj_fits_body(s_tu.run_finish->obj, s_tu.hb.body);
        }
        return obj_fits_body(s_tu.rep_again->obj, s_tu.hb.body) &&
               obj_fits_body(s_tu.rep_done->obj, s_tu.hb.body);
    }
    if (strcmp(tok, "w2-exp-btn-fit") == 0) {
        if (s_exp_stage == DP_EXP_CONFIRM) return obj_fits_body(s_eu.c_start->obj, s_eu.hb.body);
        if (s_exp_stage == DP_EXP_RUNNING) return obj_fits_body(s_eu.run_cancel->obj, s_eu.hb.body);
        if (s_exp_stage == DP_EXP_DONE) {
            return obj_fits_body(s_eu.d_again->obj, s_eu.hb.body) &&
                   obj_fits_body(s_eu.d_done->obj, s_eu.hb.body);
        }
        return obj_fits_body(s_eu.p_again->obj, s_eu.hb.body) &&
               obj_fits_body(s_eu.p_done->obj, s_eu.hb.body);
    }
    if (strcmp(tok, "w2-pwr-body-hit-self") == 0) {
        if (s_hu.hb.body == NULL || s_hu.hero == NULL || s_hu.health == NULL || chain_hidden_self(s_hu.hero)) {
            return false;
        }
        lv_obj_update_layout(s_hu.hb.body);
        lv_obj_t *boxes[2] = { s_hu.hero, s_hu.health };
        for (int i = 0; i < 2; ++i) {
            lv_area_t a;
            lv_obj_get_coords(boxes[i], &a);
            lv_point_t pt = { (int32_t)((a.x1 + a.x2) / 2), (int32_t)((a.y1 + a.y2) / 2) };
            if (lv_indev_search_obj(lv_scr_act(), &pt) != s_hu.hb.body) {
                return false;
            }
        }
        return true;
    }
    if (strcmp(tok, "w2-pwr-body-scroll-kept") == 0) {
        return s_hu.hb.body != NULL && lv_obj_get_scroll_y(s_hu.hb.body) == s_mark_pwr_body_scroll_y;
    }
    if (strcmp(tok, "w2-list-scroll-kept") == 0) {
        lv_obj_t *list = desk_widgets_sim_list_obj();
        if (list == NULL) return false;
        const int32_t y = lv_obj_get_scroll_y(list);
        const int32_t m = (int32_t)s_mark_scroll_y;
        return (y > m ? y - m : m - y) <= 1;
    }

    fprintf(stderr, "unknown w2 token %s\n", tok);
    return false;
}

int desk_pwr_sim_test_view(void) { return s_test.view; }
uint8_t desk_pwr_sim_test_dur_min(void) { return s_test.dur_min; }
bool desk_pwr_sim_test_has_last_report(void) { return s_test.has_last_report; }
int desk_pwr_sim_export_stage(void) { return s_exp_stage; }
bool desk_pwr_sim_export_redact(void) { return s_redact_names; }

#endif // !ESP_PLATFORM
