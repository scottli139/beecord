// Beecord 2.16 桌面录音列表实现（desk_list.c）。
#include "desk_list.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"

static lv_obj_t *s_title_sub;   // 标题旁 "N 条"
static lv_obj_t *s_head_meta;   // 页头右 "68% · BLE 关闭"
static lv_obj_t *s_summary;     // "已同步 N · 待同步 M / 新到旧"
static lv_obj_t *s_summary_left;
static lv_obj_t *s_box;         // 滚动区
static lv_obj_t *s_footer;
static lv_obj_t *s_empty;       // 空态容器

typedef struct {
    lv_obj_t *row;
    lv_obj_t *name;
    lv_obj_t *meta;
    lv_obj_t *state;
} list_row_widgets_t;

static list_row_widgets_t s_rows[DESK_LIST_VISIBLE_ROWS];
static const device_snapshot_t *s_view_snapshot;
static uint16_t s_view_count;
static uint16_t s_first_visible = UINT16_MAX;
static uint32_t s_list_signature = UINT32_MAX;
static device_storage_state_t s_list_storage = DEVICE_STORAGE_UNKNOWN;
static uint16_t s_stride = DESK_FILE_ROW_STRIDE;

// ---------- 行 ----------

// lv_obj_clean(s_box) 会销毁全部行对象；必须同步清空缓存指针，避免后续换肤/导航访问悬空对象。
static void list_rows_reset(void)
{
    memset(s_rows, 0, sizeof(s_rows));
}

static void list_row_create(lv_obj_t *parent, uint8_t slot)
{
    list_row_widgets_t *w = &s_rows[slot];
    w->row = lv_obj_create(parent);
    lv_obj_set_size(w->row, LV_PCT(100), desk_theme_file_row_height());
    lv_obj_set_style_bg_color(w->row, D_CARD, 0);
    lv_obj_set_style_radius(w->row, 12, 0); // 原型 .file-row r12
    lv_obj_set_style_border_width(w->row, 0, 0);
    lv_obj_set_style_pad_hor(w->row, 12, 0);
    lv_obj_set_style_pad_ver(w->row, 9, 0);
    lv_obj_set_style_pad_column(w->row, 10, 0);
    lv_obj_set_flex_flow(w->row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(w->row, false);
    lv_obj_set_clickable(w->row, false); // 首版不可点击（播放/管理在 Beecord Studio）

    lv_obj_t *main = lv_obj_create(w->row);
    lv_obj_set_size(main, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(main, 1);
    lv_obj_set_style_bg_opa(main, 0, 0);
    lv_obj_set_style_border_width(main, 0, 0);
    lv_obj_set_style_pad_all(main, 0, 0);
    lv_obj_set_style_pad_row(main, 6, 0); // 原型 .file-meta margin-top 6
    lv_obj_set_flex_flow(main, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(main, false);

    w->name = lv_label_create(main);
    ui_theme_apply_text(w->name, desk_theme_is_modern() ? FONT_DESK_BODY : FONT_BODY, D_TEXT);
    lv_obj_set_width(w->name, LV_PCT(100));
    lv_label_set_long_mode(w->name, LV_LABEL_LONG_DOT); // 长名单行截断（§4.3）
    w->meta = lv_label_create(main);
    ui_theme_apply_text(w->meta, desk_theme_is_modern() ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_width(w->meta, LV_PCT(100));
    lv_label_set_long_mode(w->meta, LV_LABEL_LONG_DOT);

    w->state = lv_label_create(w->row);
    lv_obj_set_width(w->state, 48); // 原型 .file-state w48 右对齐
    lv_obj_set_style_text_align(w->state, LV_TEXT_ALIGN_RIGHT, 0);
    ui_theme_apply_text(w->state, desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    lv_obj_set_hidden(w->row, true);
}

static void list_visible_update(void)
{
    if (s_box == NULL || s_view_snapshot == NULL) {
        return;
    }
    int32_t scroll_y = lv_obj_get_scroll_y(s_box);
    if (scroll_y < 0) {
        scroll_y = 0;
    }
    uint16_t first = (uint16_t)(scroll_y / desk_theme_file_row_stride());
    if (first >= s_view_count) {
        first = s_view_count > 0u ? s_view_count - 1u : 0u;
    }
    if (first != s_first_visible) {
        s_first_visible = first;
        for (uint16_t slot = 0; slot < DESK_LIST_VISIBLE_ROWS; slot++) {
            const uint16_t index = first + slot;
            list_row_widgets_t *w = &s_rows[slot];
            if (w->row == NULL) {
                continue;
            }
            if (index >= s_view_count) {
                lv_obj_set_hidden(w->row, true);
                continue;
            }
            const device_file_t *file = &s_view_snapshot->files[index];
            lv_label_set_text(w->name, file->id);
            char date[16];
            char dur[16];
            char size[20];
            char meta[64]; // GCC -Wformat-truncation：按源缓冲上限求和留裕量
            ui_format_duration(file->duration_ms, dur, sizeof(dur));
            ui_format_size(file->size, size, sizeof(size));
            // 起录时间可信才显示（§4.3）；UUID 派生名省略日期段
            if (ui_format_file_date(file->id, date, sizeof(date))) {
                snprintf(meta, sizeof(meta), "%s · %s · %s", date, dur, size);
            } else {
                snprintf(meta, sizeof(meta), "%s · %s", dur, size);
            }
            lv_label_set_text(w->meta, meta);
            lv_label_set_text(w->state, file->synced ? "✓ 已同步" : "待同步");
            ui_theme_apply_text(w->state, desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY,
                                file->synced ? D_SUCCESS : D_TEXT2);
            lv_obj_set_pos(w->row, 0, (int32_t)index * desk_theme_file_row_stride());
            lv_obj_set_hidden(w->row, false);
        }
    }
    // 滚动末端边界文案（原型 list-footer 两态）
    const int32_t content_h = (int32_t)s_view_count * desk_theme_file_row_stride();
    const int32_t area_h = lv_obj_get_height(s_box);
    char footer[96];
    if (scroll_y + area_h >= content_h - 4) {
        snprintf(footer, sizeof(footer), "已到末条 · 共 %u 条", (unsigned)s_view_count);
    } else {
        snprintf(footer, sizeof(footer),
                 "纵向滚动查看全部 %u 条 · 播放与管理在 Beecord Studio 进行",
                 (unsigned)s_view_count);
    }
    lv_label_set_text(s_footer, footer);
}

static void list_scrolled(lv_event_t *e)
{
    (void)e;
    if (s_view_count > 0u) {
        list_visible_update();
    }
}

static void list_populate(const device_snapshot_t *snapshot)
{
    s_view_count = 0;
    s_view_snapshot = NULL;
    s_first_visible = UINT16_MAX;
    lv_obj_clean(s_box);
    list_rows_reset();
    lv_obj_set_style_layout(s_box, LV_LAYOUT_NONE, 0);
    lv_obj_scroll_to_y(s_box, 0, LV_ANIM_OFF);

    lv_obj_t *anchor = lv_obj_create(s_box);
    lv_obj_set_size(anchor, LV_PCT(100),
                    (int32_t)snapshot->file_count * desk_theme_file_row_stride() - DESK_FILE_ROW_GAP);
    lv_obj_set_pos(anchor, 0, 0);
    lv_obj_set_style_bg_opa(anchor, 0, 0);
    lv_obj_set_style_border_width(anchor, 0, 0);
    lv_obj_set_style_pad_all(anchor, 0, 0);
    lv_obj_set_scrollable(anchor, false);
    lv_obj_set_clickable(anchor, false);
    for (uint8_t slot = 0; slot < DESK_LIST_VISIBLE_ROWS; slot++) {
        list_row_create(anchor, slot);
    }
    s_view_count = snapshot->file_count;
    s_view_snapshot = snapshot;
    list_visible_update();
}

// ---------- 空态 ----------

static void empty_create(lv_obj_t *parent)
{
    s_empty = lv_obj_create(parent);
    lv_obj_set_size(s_empty, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_empty, 1);
    lv_obj_set_style_bg_opa(s_empty, 0, 0);
    lv_obj_set_style_border_width(s_empty, 0, 0);
    lv_obj_set_style_pad_all(s_empty, 0, 0);
    lv_obj_set_flex_flow(s_empty, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_empty, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_empty, 0, 0);
    lv_obj_set_scrollable(s_empty, false);
    lv_obj_set_hidden(s_empty, true);
}

static void empty_record_clicked(lv_event_t *e)
{
    (void)e;
    (void)ui_rec_request_toggle();
}

static void empty_show(desk_icon_t icon, const char *title, const char *desc,
                       bool with_record_button)
{
    lv_obj_clean(s_empty);
    lv_obj_set_hidden(s_empty, false);
    lv_obj_t *ic = desk_icon_create(s_empty, icon, 38, D_TEXT2);
    lv_obj_set_style_margin_bottom(ic, 14, 0); // 原型 .empty>.icon margin-bottom 14
    lv_obj_t *h = lv_label_create(s_empty);
    ui_theme_apply_text(h, desk_theme_is_modern() ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);
    lv_label_set_text(h, title);
    lv_obj_t *p = lv_label_create(s_empty);
    ui_theme_apply_text(p, desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_width(p, 280); // 原型 .empty p max-width 280
    lv_label_set_long_mode(p, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(p, 5, 0); // 原型 line-height 1.7
    lv_obj_set_style_margin_top(p, 8, 0);
    lv_label_set_text(p, desc);
    if (with_record_button) {
        lv_obj_t *btn = lv_obj_create(s_empty);
        lv_obj_set_size(btn, LV_SIZE_CONTENT, DESK_TOUCH_MIN);
        lv_obj_set_style_bg_color(btn, D_ACTION, 0);
        lv_obj_set_style_radius(btn, 12, 0); // 原型 .primary-small r12
        lv_obj_set_style_border_width(btn, 0, 0);
        lv_obj_set_style_pad_hor(btn, 24, 0);
        lv_obj_set_style_pad_ver(btn, 0, 0);
        lv_obj_set_style_margin_top(btn, 18, 0);
        lv_obj_set_scrollable(btn, false);
        lv_obj_set_clickable(btn, true);
        lv_obj_t *lab = lv_label_create(btn);
        ui_theme_apply_text(lab, desk_theme_is_modern() ? FONT_DESK_BODY_STRONG : FONT_BODY_STRONG,
                            D_ON_ACTION);
        lv_label_set_text(lab, "开始录音");
        lv_obj_center(lab);
        lv_obj_add_event_cb(btn, empty_record_clicked, LV_EVENT_CLICKED, NULL);
    }
}

// ---------- 页面 ----------

void desk_list_create(lv_obj_t *page)
{
    lv_obj_t *meta = desk_page_head_create(page, "录音", &s_title_sub);
    s_head_meta = meta;

    s_summary = lv_obj_create(page);
    lv_obj_set_size(s_summary, LV_PCT(100), desk_theme_list_summary_height());
    lv_obj_set_style_bg_opa(s_summary, 0, 0);
    lv_obj_set_style_border_width(s_summary, 0, 0);
    lv_obj_set_style_pad_all(s_summary, 0, 0);
    lv_obj_set_flex_flow(s_summary, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_summary, 0, 0);
    lv_obj_set_flex_align(s_summary, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_summary, false);
    s_summary_left = lv_label_create(s_summary);
    ui_theme_apply_text(s_summary_left, desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    lv_obj_t *order = lv_label_create(s_summary);
    ui_theme_apply_text(order, desk_theme_is_modern() ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    lv_label_set_text(order, "新到旧");

    s_box = lv_obj_create(page);
    lv_obj_set_size(s_box, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_box, 1);
    lv_obj_set_style_bg_opa(s_box, 0, 0);
    lv_obj_set_style_border_width(s_box, 0, 0);
    lv_obj_set_style_pad_all(s_box, 0, 0);
    lv_obj_set_scroll_dir(s_box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_box, list_scrolled, LV_EVENT_SCROLL, NULL);

    s_footer = lv_label_create(page);
    lv_obj_set_size(s_footer, LV_PCT(100), desk_theme_list_footer_height());
    lv_obj_set_style_pad_top(s_footer, 7, 0); // 原型 .list-footer padding-top 7
    ui_theme_apply_text(s_footer, desk_theme_is_modern() ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    lv_obj_set_style_text_align(s_footer, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_footer, "");

    empty_create(page);
}

static uint32_t list_signature(const device_snapshot_t *snapshot)
{
    uint32_t hash = 2166136261u;
    for (uint16_t i = 0; i < snapshot->file_count; i++) {
        const device_file_t *file = &snapshot->files[i];
        for (size_t j = 0; j < sizeof(file->id); j++) {
            hash = (hash ^ (uint8_t)file->id[j]) * 16777619u;
        }
        hash = (hash ^ file->size) * 16777619u;
        hash = (hash ^ file->duration_ms) * 16777619u;
        hash = (hash ^ (uint32_t)file->synced) * 16777619u;
    }
    hash ^= snapshot->file_count | ((uint32_t)snapshot->pending_count << 16);
    return hash;
}

void desk_list_apply_theme(void)
{
    if (s_box == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    const uint16_t next_stride = desk_theme_file_row_stride();
    int32_t scroll_y = lv_obj_get_scroll_y(s_box);
    if (scroll_y < 0) {
        scroll_y = 0;
    }
    if (s_stride > 0u && next_stride != s_stride) {
        scroll_y = (int32_t)((int64_t)scroll_y * next_stride / s_stride);
    }
    s_stride = next_stride;
    desk_page_head_apply_theme(lv_obj_get_parent(s_head_meta));
    lv_obj_set_height(s_summary, desk_theme_list_summary_height());
    ui_theme_apply_text(s_summary_left, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    lv_obj_t *order = lv_obj_get_child(s_summary, 1);
    if (order != NULL) {
        ui_theme_apply_text(order, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    }
    lv_obj_set_height(s_footer, desk_theme_list_footer_height());
    ui_theme_apply_text(s_footer, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    for (uint8_t i = 0; i < DESK_LIST_VISIBLE_ROWS; i++) {
        list_row_widgets_t *w = &s_rows[i];
        if (w->row == NULL) {
            continue;
        }
        lv_obj_set_height(w->row, desk_theme_file_row_height());
        lv_obj_set_style_bg_color(w->row, D_CARD, 0);
        lv_obj_set_style_border_color(w->row, D_LINE, 0);
        lv_obj_set_style_border_width(w->row, D_CARD_BORDER ? 1 : 0, 0);
        ui_theme_apply_text(w->name, modern ? FONT_DESK_BODY : FONT_BODY, D_TEXT);
        ui_theme_apply_text(w->meta, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
        lv_obj_set_width(w->state, modern ? 54 : 48);
        ui_theme_apply_text(w->state, modern ? FONT_CALLOUT : FONT_TINY, D_TEXT2);
    }
    if (s_rows[0].row != NULL) {
        lv_obj_set_height(lv_obj_get_parent(s_rows[0].row),
                          (int32_t)s_view_count * s_stride - DESK_FILE_ROW_GAP);
    }
    const bool empty_visible = !lv_obj_is_hidden(s_empty);
    if (empty_visible) {
        s_list_signature = UINT32_MAX;
        s_list_storage = DEVICE_STORAGE_UNKNOWN;
        desk_list_render(desk_shell_device_snapshot());
    } else {
        s_first_visible = UINT16_MAX;
        list_visible_update();
    }
    lv_obj_scroll_to_y(s_box, scroll_y, LV_ANIM_OFF);
    s_first_visible = UINT16_MAX;
    list_visible_update();
}

void desk_list_render(const device_snapshot_t *snapshot)
{
    desk_page_head_set_meta(s_head_meta, snapshot);
    char buf[32];
    if (snapshot->storage_state == DEVICE_STORAGE_MOUNTED) {
        snprintf(buf, sizeof(buf), "%u 条", (unsigned)snapshot->file_count);
    } else {
        buf[0] = '\0';
    }
    if (s_title_sub != NULL && strcmp(lv_label_get_text(s_title_sub), buf) != 0) {
        lv_label_set_text(s_title_sub, buf);
    }

    const uint32_t signature = list_signature(snapshot);
    if (signature == s_list_signature && snapshot->storage_state == s_list_storage) {
        return;
    }
    s_list_signature = signature;
    s_list_storage = snapshot->storage_state;

    if (snapshot->storage_state != DEVICE_STORAGE_MOUNTED) {
        s_view_count = 0;
        s_view_snapshot = NULL;
        s_first_visible = UINT16_MAX;
        lv_obj_clean(s_box);
        list_rows_reset();
        lv_obj_set_hidden(s_box, true);
        lv_obj_set_hidden(s_summary, true);
        lv_obj_set_hidden(s_footer, true);
        if (snapshot->storage_state == DEVICE_STORAGE_UNAVAILABLE) {
            empty_show(DESK_ICON_ALERT, "无存储卡",
                       "请插入 FAT32 存储卡并检查设备状态。无卡与空录音库是两种不同状态。",
                       false);
        } else {
            empty_show(DESK_ICON_ALERT, "存储读取失败",
                       "请重新进入本页或重启设备后再试。", false);
        }
        return;
    }
    if (snapshot->file_count == 0u) {
        s_view_count = 0;
        s_view_snapshot = NULL;
        s_first_visible = UINT16_MAX;
        lv_obj_clean(s_box);
        list_rows_reset();
        lv_obj_set_hidden(s_box, true);
        lv_obj_set_hidden(s_summary, true);
        lv_obj_set_hidden(s_footer, true);
        empty_show(DESK_ICON_MIC, "还没有录音",
                   "回到桌面轻点“开始录音”，\n第一段录音会出现在这里。", true);
        return;
    }

    lv_obj_set_hidden(s_empty, true);
    lv_obj_set_hidden(s_box, false);
    lv_obj_set_hidden(s_summary, false);
    lv_obj_set_hidden(s_footer, false);
    char summary[40];
    snprintf(summary, sizeof(summary), "已同步 %u · 待同步 %u",
             (unsigned)(snapshot->file_count - snapshot->pending_count),
             (unsigned)snapshot->pending_count);
    lv_label_set_text(s_summary_left, summary);
    list_populate(snapshot);
}

void desk_list_debug_scroll(int32_t y)
{
    if (s_box == NULL) {
        return;
    }
    lv_obj_scroll_to_y(s_box, y, LV_ANIM_OFF);
    list_visible_update();
}
