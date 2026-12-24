#include "desk_wcard.h"

#include <string.h>

#include "desk_theme.h"
#include "theme.h"

static const uint32_t s_disk_hex[6] = {
    0x64D2FFu, 0x30D158u, 0xF5A623u, 0xBF5AF2u, 0xFF6B72u, 0x0A84FFu,
};

static const char *nz(const char *s)
{
    return s != NULL ? s : "";
}

static void set_hidden_state(lv_obj_t *o, bool hidden)
{
    if (o != NULL && lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

static void plain_box(lv_obj_t *o)
{
    lv_obj_set_style_bg_opa(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
}

static void badge_colors(uint8_t badge, lv_color_t *bg, lv_color_t *fg)
{
    switch (badge) {
    case WCARD_BADGE_BLUE:
        *bg = D_INFO_BG;
        *fg = D_INFO_TEXT;
        return;
    case WCARD_BADGE_MINT:
        *bg = D_SUCCESS_BG;
        *fg = D_SUCCESS;
        return;
    case WCARD_BADGE_VIOLET:
        *bg = D_BADGE_VIOLET_BG;
        *fg = D_BADGE_VIOLET_TEXT;
        return;
    case WCARD_BADGE_AMBER:
    default:
        *bg = D_AMBER_SOFT;
        *fg = D_NOTICE_TEXT;
        return;
    }
}

uint32_t wcard_visual_width(uint8_t kind, uint8_t bean_count)
{
    switch (kind) {
    case WCARD_VIS_BEANS: {
        uint32_t n = bean_count > WCARD_MAX_BEANS ? WCARD_MAX_BEANS : bean_count;
        return n == 0u ? 0u : n * 8u + (n - 1u) * 8u;
    }
    case WCARD_VIS_MINIBAR:
        return 64u;
    case WCARD_VIS_MINIPEGS:
        return 40u; // 3 列各 8px 间距 8px（x=0,16,32），12px 底座居中于列（左右各外延 2px）
    case WCARD_VIS_BEATS: {
        const uint32_t n = bean_count > WCARD_MAX_BEAT_DOTS ? WCARD_MAX_BEAT_DOTS : bean_count;
        return n == 0u ? 0u : n * 8u + (n - 1u) * 8u;
    }
    default:
        return 0u;
    }
}

void wcard_init(wcard_t *w, lv_obj_t *parent, desk_icon_t fallback_icon)
{
    if (w == NULL || parent == NULL) {
        return;
    }
    memset(w, 0, sizeof(*w));

    w->card = lv_obj_create(parent);
    lv_obj_set_size(w->card, LV_PCT(100), WCARD_HEIGHT);
    lv_obj_set_flex_flow(w->card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(w->card, false);
    lv_obj_set_clickable(w->card, true);

    w->badge_box = lv_obj_create(w->card);
    lv_obj_set_size(w->badge_box, WCARD_BADGE_SIZE, WCARD_BADGE_SIZE);
    lv_obj_set_style_radius(w->badge_box, 14, 0);
    plain_box(w->badge_box);
    lv_obj_set_style_bg_opa(w->badge_box, LV_OPA_COVER, 0);

    w->icon_img = lv_image_create(w->badge_box);
    lv_obj_set_size(w->icon_img, WCARD_ICON_SIZE, WCARD_ICON_SIZE);
    lv_obj_align(w->icon_img, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(w->icon_img, 0, 0);
    lv_obj_set_scrollable(w->icon_img, false);
    lv_obj_set_clickable(w->icon_img, false);
    lv_obj_set_hidden(w->icon_img, true);

    w->fallback_icon = fallback_icon;
    w->icon_linear = desk_icon_create(w->badge_box, fallback_icon, 24, D_TEXT);
    lv_obj_center(w->icon_linear);

    w->body = lv_obj_create(w->card);
    lv_obj_set_size(w->body, 0, LV_PCT(100));
    lv_obj_set_flex_grow(w->body, 1);
    lv_obj_set_flex_flow(w->body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(w->body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    plain_box(w->body);

    w->top_row = lv_obj_create(w->body);
    lv_obj_set_size(w->top_row, LV_PCT(100), 24);
    lv_obj_set_flex_flow(w->top_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->top_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    plain_box(w->top_row);

    w->title = lv_label_create(w->top_row);
    lv_obj_set_style_pad_all(w->title, 0, 0);
    lv_label_set_text(w->title, "");

    w->pill_box = lv_obj_create(w->top_row);
    lv_obj_set_size(w->pill_box, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_radius(w->pill_box, UI_RADIUS_FULL, 0);
    lv_obj_set_flex_flow(w->pill_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->pill_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    plain_box(w->pill_box);
    lv_obj_set_style_bg_opa(w->pill_box, LV_OPA_COVER, 0);

    w->pill_lab = lv_label_create(w->pill_box);
    lv_obj_set_style_pad_all(w->pill_lab, 0, 0);
    lv_label_set_text(w->pill_lab, "");

    w->spacer = lv_obj_create(w->top_row);
    lv_obj_set_size(w->spacer, 1, 1);
    lv_obj_set_flex_grow(w->spacer, 1);
    plain_box(w->spacer);

    w->arrow = lv_label_create(w->top_row);
    lv_obj_set_style_pad_all(w->arrow, 0, 0);
    lv_label_set_text(w->arrow, "›");

    w->main_row = lv_obj_create(w->body);
    lv_obj_set_size(w->main_row, LV_PCT(100), 28);
    lv_obj_set_flex_flow(w->main_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->main_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    plain_box(w->main_row);

    w->state_row = lv_obj_create(w->main_row);
    lv_obj_set_size(w->state_row, 0, 24);
    lv_obj_set_flex_grow(w->state_row, 1);
    lv_obj_set_flex_flow(w->state_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->state_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    plain_box(w->state_row);

    w->big = lv_label_create(w->state_row);
    lv_obj_set_style_pad_all(w->big, 0, 0);
    lv_label_set_long_mode(w->big, LV_LABEL_LONG_CLIP);
    lv_label_set_text(w->big, "");

    w->sub = lv_label_create(w->state_row);
    lv_obj_set_style_pad_all(w->sub, 0, 0);
    lv_label_set_long_mode(w->sub, LV_LABEL_LONG_DOT);
    lv_obj_set_width(w->sub, 0);
    lv_obj_set_flex_grow(w->sub, 1);
    lv_label_set_text(w->sub, "");

    w->visual = lv_obj_create(w->main_row);
    lv_obj_set_size(w->visual, 0, 28);
    plain_box(w->visual);
    lv_obj_set_style_bg_opa(w->visual, 0, 0);

    for (uint8_t i = 0; i < WCARD_MAX_BEANS; i++) {
        w->beans[i] = lv_obj_create(w->visual);
        lv_obj_set_size(w->beans[i], 8, 8);
        lv_obj_set_style_radius(w->beans[i], UI_RADIUS_FULL, 0);
        plain_box(w->beans[i]);
        lv_obj_set_hidden(w->beans[i], true);
    }
    w->bar_track = lv_obj_create(w->visual);
    lv_obj_set_size(w->bar_track, 64, 8);
    lv_obj_set_style_radius(w->bar_track, 4, 0);
    plain_box(w->bar_track);
    lv_obj_set_hidden(w->bar_track, true);

    w->bar_fill = lv_obj_create(w->bar_track);
    lv_obj_set_size(w->bar_fill, 0, 8);
    lv_obj_set_style_radius(w->bar_fill, 4, 0);
    plain_box(w->bar_fill);
    lv_obj_set_style_bg_opa(w->bar_fill, LV_OPA_COVER, 0);

    for (uint8_t p = 0; p < 3u; p++) {
        w->peg_base[p] = lv_obj_create(w->visual);
        lv_obj_set_size(w->peg_base[p], 12, 4);
        lv_obj_set_style_radius(w->peg_base[p], 2, 0);
        plain_box(w->peg_base[p]);
        lv_obj_set_style_bg_opa(w->peg_base[p], LV_OPA_COVER, 0);
        lv_obj_set_hidden(w->peg_base[p], true);
        for (uint8_t i = 0; i < WCARD_MAX_PEG_DISKS; i++) {
            w->peg_bar[p][i] = lv_obj_create(w->visual);
            lv_obj_set_size(w->peg_bar[p][i], 8, 4);
            lv_obj_set_style_radius(w->peg_bar[p][i], 1, 0);
            plain_box(w->peg_bar[p][i]);
            lv_obj_set_style_bg_opa(w->peg_bar[p][i], LV_OPA_COVER, 0);
            lv_obj_set_hidden(w->peg_bar[p][i], true);
        }
    }

    for (uint8_t i = 0; i < WCARD_MAX_BEAT_DOTS; i++) {
        w->beat_dots[i] = lv_obj_create(w->visual);
        lv_obj_set_size(w->beat_dots[i], 8, 8);
        lv_obj_set_style_radius(w->beat_dots[i], UI_RADIUS_FULL, 0);
        plain_box(w->beat_dots[i]);
        lv_obj_set_style_bg_opa(w->beat_dots[i], LV_OPA_COVER, 0);
        lv_obj_set_hidden(w->beat_dots[i], true);
    }

    // desc label 建在所有其他 body 子项之后，作为 body 的第 3 行
    w->desc = lv_label_create(w->body);
    lv_obj_set_width(w->desc, LV_PCT(100));
    lv_obj_set_height(w->desc, 18);
    lv_label_set_long_mode(w->desc, LV_LABEL_LONG_DOT);
    lv_label_set_text(w->desc, "");

    w->badge_valid = false;
    w->vis_valid = false;
}

void wcard_apply_theme(wcard_t *w, const wcard_model_t *m)
{
    if (w == NULL || w->card == NULL || m == NULL) {
        return;
    }
    lv_obj_set_width(w->card, LV_PCT(100));
    lv_obj_set_height(w->card, WCARD_HEIGHT);
    lv_obj_set_style_radius(w->card, 14, 0);
    lv_obj_set_style_pad_all(w->card, 12, 0);
    lv_obj_set_style_pad_row(w->card, 0, 0);
    lv_obj_set_style_pad_column(w->card, 12, 0);
    lv_obj_set_style_bg_color(w->card, D_CARD, 0);
    lv_obj_set_style_bg_color(w->card, D_CARD2, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(w->card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(w->card, D_LINE, 0);
    lv_obj_set_style_border_width(w->card, D_CARD_BORDER ? 1 : 0, 0);
    lv_obj_set_style_translate_y(w->badge_box, 0, 0);
    lv_obj_set_style_translate_y(w->badge_box, 1, LV_STATE_PRESSED);

    lv_obj_set_style_pad_row(w->body, 4, 0);
    lv_obj_set_style_pad_column(w->body, 0, 0);
    lv_obj_set_style_pad_column(w->top_row, 8, 0);
    lv_obj_set_style_pad_column(w->main_row, 8, 0);
    lv_obj_set_style_pad_column(w->state_row, 4, 0);
    lv_obj_set_style_pad_hor(w->pill_box, 8, 0);
    lv_obj_set_style_pad_ver(w->pill_box, 0, 0);

    ui_theme_apply_text(w->title, FONT_DESK_BODY_STRONG, D_TEXT);
    ui_theme_apply_text(w->pill_lab, FONT_BODY_STRONG, D_TEXT2);
    ui_theme_apply_text(w->big, FONT_PAGE_TITLE, D_TEXT);
    ui_theme_apply_text(w->sub, FONT_MED_PLAN, D_TEXT2);
    ui_theme_apply_text(w->arrow, FONT_PAGE_TITLE, D_TEXT2);
    ui_theme_apply_text(w->desc, FONT_MED_PLAN, D_TEXT2);
    if (w->icon_linear != NULL) {
        desk_icon_update(w->icon_linear, w->fallback_icon, 24, D_TEXT);
    }

    w->badge_valid = false;
    w->vis_valid = false;
    wcard_render(w, m);
}

static void apply_badge_theme(wcard_t *w, uint8_t badge, const lv_image_dsc_t *img_src)
{
    lv_color_t bg, fg;
    badge_colors(badge, &bg, &fg);
    if (!w->badge_valid || w->badge_cache != badge) {
        lv_obj_set_style_bg_color(w->badge_box, bg, 0);
        lv_obj_set_style_bg_color(w->pill_box, bg, 0);
        ui_theme_apply_text(w->pill_lab, FONT_BODY_STRONG, fg);
        w->badge_cache = badge;
        w->badge_valid = true;
    }

    const bool use_img = img_src != NULL;
    if (w->img_src_cache != img_src || w->use_img_cache != use_img || !w->vis_valid) {
        if (use_img) {
            lv_image_set_src(w->icon_img, img_src);
        }
        set_hidden_state(w->icon_img, !use_img);
        set_hidden_state(w->icon_linear, use_img);
        w->img_src_cache = img_src;
        w->use_img_cache = use_img;
    }
}

static bool vis_same(const wcard_visual_t *a, const wcard_visual_t *b)
{
    if (a->kind != b->kind) {
        return false;
    }
    switch (a->kind) {
    case WCARD_VIS_BEANS:
        if (a->bean_count != b->bean_count || a->bean_count > WCARD_MAX_BEANS) {
            return false;
        }
        for (uint8_t i = 0; i < a->bean_count; i++) {
            if (a->beans[i] != b->beans[i]) return false;
        }
        return true;
    case WCARD_VIS_MINIBAR:
        return a->bar_pct == b->bar_pct;
    case WCARD_VIS_MINIPEGS:
        for (uint8_t p = 0; p < 3u; p++) {
            if (a->peg_h[p] != b->peg_h[p] || a->peg_h[p] > WCARD_MAX_PEG_DISKS) {
                return false;
            }
            for (uint8_t i = 0; i < a->peg_h[p]; i++) {
                if (a->peg_disks[p][i] != b->peg_disks[p][i]) return false;
            }
        }
        return true;
    case WCARD_VIS_BEATS:
        return a->beat_count == b->beat_count && a->beat_accent == b->beat_accent;
    default:
        return true;
    }
}

static void render_visual(wcard_t *w, const wcard_visual_t *v)
{
    if (!w->vis_valid || !vis_same(&w->vis_cache, v)) {
        const uint8_t kind = v->kind;
        for (uint8_t i = 0; i < WCARD_MAX_BEANS; i++) set_hidden_state(w->beans[i], true);
        set_hidden_state(w->bar_track, true);
        for (uint8_t p = 0; p < 3u; p++) {
            set_hidden_state(w->peg_base[p], true);
            for (uint8_t i = 0; i < WCARD_MAX_PEG_DISKS; i++) {
                set_hidden_state(w->peg_bar[p][i], true);
            }
        }
        for (uint8_t i = 0; i < WCARD_MAX_BEAT_DOTS; i++) {
            set_hidden_state(w->beat_dots[i], true);
        }

        const uint8_t cnt = kind == WCARD_VIS_BEATS ? v->beat_count : v->bean_count;
        const uint32_t vw = wcard_visual_width(kind, cnt);
        if (kind == WCARD_VIS_NONE || vw == 0u) {
            set_hidden_state(w->visual, true);
        } else {
            set_hidden_state(w->visual, false);
            lv_obj_set_width(w->visual, (int32_t)vw);
        }

        if (kind == WCARD_VIS_BEANS) {
            uint8_t n = v->bean_count > WCARD_MAX_BEANS ? WCARD_MAX_BEANS : v->bean_count;
            for (uint8_t i = 0; i < n; i++) {
                lv_obj_t *b = w->beans[i];
                lv_obj_set_pos(b, (int32_t)(i * 16u), 10);
                set_hidden_state(b, false);
                switch (v->beans[i]) {
                case WCARD_BEAN_DONE:
                    lv_obj_set_style_bg_color(b, D_SUCCESS, 0);
                    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_width(b, 0, 0);
                    break;
                case WCARD_BEAN_DUE:
                    lv_obj_set_style_bg_color(b, D_AMBER_SOFT, 0);
                    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_color(b, D_ACCENT, 0);
                    lv_obj_set_style_border_width(b, 2, 0);
                    break;
                case WCARD_BEAN_MISSED:
                    lv_obj_set_style_bg_color(b, D_RECORDING, 0);
                    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_width(b, 0, 0);
                    break;
                case WCARD_BEAN_PAUSED:
                    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
                    lv_obj_set_style_border_color(b, D_CONTROL_BORDER, 0);
                    lv_obj_set_style_border_width(b, 2, 0);
                    break;
                case WCARD_BEAN_IDLE:
                default:
                    lv_obj_set_style_bg_color(b, D_CONTROL_BORDER, 0);
                    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_width(b, 0, 0);
                    break;
                }
            }
        } else if (kind == WCARD_VIS_MINIBAR) {
            set_hidden_state(w->bar_track, false);
            lv_obj_set_pos(w->bar_track, 0, 10);
            lv_obj_set_style_bg_color(w->bar_track, D_CARD2, 0);
            lv_obj_set_style_bg_opa(w->bar_track, LV_OPA_COVER, 0);
            uint8_t pct = v->bar_pct > 100u ? 100u : v->bar_pct;
            uint32_t fill_w = ((uint32_t)pct * 64u) / 100u;
            lv_obj_set_pos(w->bar_fill, 0, 0);
            lv_obj_set_size(w->bar_fill, (int32_t)fill_w, 8);
            lv_obj_set_style_bg_color(w->bar_fill, D_SUCCESS, 0);
            lv_obj_set_hidden(w->bar_fill, pct == 0u);
        } else if (kind == WCARD_VIS_MINIPEGS) {
            for (uint8_t p = 0; p < 3u; p++) {
                lv_obj_set_pos(w->peg_base[p], (int32_t)(p * 16u) - 2, 24);
                lv_obj_set_style_bg_color(w->peg_base[p], D_CONTROL_BORDER, 0);
                set_hidden_state(w->peg_base[p], false);
                uint8_t h = v->peg_h[p] > WCARD_MAX_PEG_DISKS ? WCARD_MAX_PEG_DISKS : v->peg_h[p];
                for (uint8_t i = 0; i < h; i++) {
                    lv_obj_t *bar = w->peg_bar[p][i];
                    uint8_t d = v->peg_disks[p][i];
                    if (d < 1u) d = 1u;
                    if (d > 6u) d = 6u;
                    lv_obj_set_pos(bar, (int32_t)(p * 16u), (int32_t)(20u - (uint32_t)i * 4u));
                    lv_obj_set_style_bg_color(bar, lv_color_hex(s_disk_hex[d - 1u]), 0);
                    set_hidden_state(bar, false);
                }
            }
        } else if (kind == WCARD_VIS_BEATS) {
            const uint8_t n = v->beat_count > WCARD_MAX_BEAT_DOTS
                                  ? WCARD_MAX_BEAT_DOTS
                                  : v->beat_count;
            for (uint8_t i = 0; i < n; i++) {
                lv_obj_t *dot = w->beat_dots[i];
                lv_obj_set_pos(dot, (int32_t)(i * 16u), 10);
                lv_obj_set_style_bg_color(
                    dot, (v->beat_accent != 0u && i == 0u) ? D_ACCENT : D_CONTROL_BORDER,
                    0);
                lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
                set_hidden_state(dot, false);
            }
        }

        w->vis_cache = *v;
        w->vis_valid = true;
    }
}

void wcard_render(wcard_t *w, const wcard_model_t *m)
{
    if (w == NULL || w->card == NULL || m == NULL) {
        return;
    }
    const char *title = nz(m->title);
    const char *pill = nz(m->pill);
    const char *big = nz(m->big);
    const char *sub = nz(m->sub);
    const char *desc = nz(m->desc);

    if (strcmp(lv_label_get_text(w->title), title) != 0) {
        lv_label_set_text(w->title, title);
    }
    if (strcmp(lv_label_get_text(w->pill_lab), pill) != 0) {
        lv_label_set_text(w->pill_lab, pill);
    }
    set_hidden_state(w->pill_box, pill[0] == '\0');
    if (strcmp(lv_label_get_text(w->big), big) != 0) {
        lv_label_set_text(w->big, big);
    }
    if (strcmp(lv_label_get_text(w->sub), sub) != 0) {
        lv_label_set_text(w->sub, sub);
    }
    set_hidden_state(w->sub, sub[0] == '\0');
    if (strcmp(lv_label_get_text(w->desc), desc) != 0) {
        lv_label_set_text(w->desc, desc);
    }

    apply_badge_theme(w, m->badge, m->icon);
    render_visual(w, &m->visual);
}

lv_obj_t *wcard_obj(const wcard_t *w)
{
    return w != NULL ? w->card : NULL;
}

static void card_page_clicked(lv_event_t *e)
{
    desk_page_t page = (desk_page_t)(intptr_t)lv_event_get_user_data(e);
    desk_shell_navigate(page);
}

void wcard_set_target_page(wcard_t *w, desk_page_t target)
{
    if (w == NULL || w->card == NULL) {
        return;
    }
    lv_obj_add_event_cb(w->card, card_page_clicked, LV_EVENT_CLICKED,
                        (void *)(intptr_t)target);
}
