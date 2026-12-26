// Beecord 2.16 桌面外壳实现（desk_shell.c）。
#include "desk_shell.h"

#include <stdio.h>
#include <string.h>

#include "desk_appearance.h"
#ifdef BEECORD_HAS_HANOI
#include "desk_hanoi.h"
#endif
#ifdef BEECORD_HAS_METRONOME
#include "desk_metronome.h"
#include "metronome_runtime.h"
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#endif
#include "desk_home.h"
#include "desk_icons.h"
#include "desk_list.h"
#include "desk_med.h"
#include "desk_metrics.h"
#include "desk_overlay.h"
#include "desk_rec.h"
#include "desk_settings.h"
#include "desk_sync.h"
#include "desk_theme.h"
#include "desk_widgets.h"
#include "ota_overlay.h"
#include "theme.h"
#include "ui_toast.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define DESK_SHELL_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define DESK_SHELL_EXT_RAM
#endif

static DESK_SHELL_EXT_RAM device_snapshot_t s_ui_device_snapshot;
#ifdef BEECORD_HAS_MED
static DESK_SHELL_EXT_RAM med_snapshot_t s_ui_med_snapshot;
#endif

static lv_obj_t *s_screen;
static lv_obj_t *s_container;
static lv_obj_t *s_pages[DESK_PAGE_COUNT];
static lv_obj_t *s_nav;
static lv_obj_t *s_nav_items[5]; // 桌面/录音/小组件/同步/设置
static lv_obj_t *s_nav_icons[5];
static lv_obj_t *s_nav_labels[5];
static uint8_t s_nav_icon_on[5] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
static uint8_t s_nav_style_sig[5] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
static uint8_t s_nav_icon_theme = 0xFFu;
static desk_page_t s_current = DESK_PAGE_HOME;
static uint8_t s_power_pct = 0xFFu;
static bool s_power_charging;

// ---------- 底部导航 ----------

typedef struct {
    desk_page_t page;
    desk_icon_t icon; // 五个导航统一用同风格 24×24 / 2px 线框图标（原型 SVG）
    const char *label;
} nav_def_t;

#define DESK_NAV_COUNT 5u
static const nav_def_t s_nav_defs[DESK_NAV_COUNT] = {
    { DESK_PAGE_HOME, DESK_ICON_NAV_HOME, "桌面" },
    { DESK_PAGE_LIST, DESK_ICON_NAV_LIST, "录音" },
    { DESK_PAGE_WIDGETS, DESK_ICON_WIDGETS, "小组件" },
    { DESK_PAGE_SYNC, DESK_ICON_NAV_SYNC, "同步" },
    { DESK_PAGE_SETTINGS, DESK_ICON_NAV_SETTINGS, "设置" },
};

static void nav_clicked(lv_event_t *e)
{
    const uint8_t index = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    if (index < DESK_NAV_COUNT) {
        desk_shell_navigate(s_nav_defs[index].page);
    }
}

static void nav_update(void)
{
    desk_page_t active = s_current;
    if (s_current == DESK_PAGE_ABOUT || s_current == DESK_PAGE_APPEARANCE) {
        active = DESK_PAGE_SETTINGS;
    }
#ifdef BEECORD_HAS_PWR_WIDGET
    else if (s_current == DESK_PAGE_PWR_EXPORT) {
        active = desk_pwr_export_from_settings() ? DESK_PAGE_SETTINGS : DESK_PAGE_WIDGETS;
    }
#endif
    else if (s_current == DESK_PAGE_MED
#ifdef BEECORD_HAS_HANOI
               || s_current == DESK_PAGE_HANOI
#endif
#ifdef BEECORD_HAS_METRONOME
               || s_current == DESK_PAGE_METRONOME
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
               || s_current == DESK_PAGE_PWR
               || s_current == DESK_PAGE_PWR_REVIEW
               || s_current == DESK_PAGE_PWR_TEST
#endif
    ) {
        active = DESK_PAGE_WIDGETS;
    }
    const uint8_t theme = (uint8_t)desk_theme_effective();
    for (uint8_t i = 0; i < DESK_NAV_COUNT; i++) {
        const bool on = s_nav_defs[i].page == active;
        lv_obj_t *item = s_nav_items[i];
        if (item == NULL) {
            continue;
        }
        const uint8_t on_flag = on ? 1u : 0u;
        const lv_color_t color = on ? D_ACCENT : D_TEXT2;
        const uint8_t sig = (uint8_t)(on_flag | (uint8_t)(theme << 1));
        if (s_nav_style_sig[i] != sig) {
            s_nav_style_sig[i] = sig;
            lv_obj_set_style_bg_color(item, on ? D_NAV_ACTIVE : D_NAV_BG, 0);
            lv_obj_set_style_bg_opa(item, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            if (s_nav_labels[i] != NULL) {
                ui_theme_apply_text(s_nav_labels[i],
                                    desk_theme_is_modern() ? FONT_CALLOUT : FONT_CAPTION, color);
            }
        }
        if (s_nav_icons[i] == NULL || s_nav_icon_on[i] != on_flag ||
            s_nav_icon_theme != theme) {
            if (s_nav_icons[i] == NULL) {
                s_nav_icons[i] = desk_icon_create(item, s_nav_defs[i].icon,
                                                  desk_theme_is_modern() ? 22 : DESK_NAV_ICON,
                                                  color);
            } else {
                desk_icon_update(s_nav_icons[i], s_nav_defs[i].icon,
                                 desk_theme_is_modern() ? 22 : DESK_NAV_ICON, color);
            }
            s_nav_icon_on[i] = on_flag;
            if (s_nav_icons[i] != NULL) {
                lv_obj_move_to_index(s_nav_icons[i], 0);
            }
        }
    }
    s_nav_icon_theme = theme;
}

static void nav_create(lv_obj_t *screen)
{
    s_nav = lv_obj_create(screen);
    lv_obj_set_size(s_nav, DESK_SCREEN_W - 2 * DESK_NAV_SIDE, desk_theme_nav_height());
    lv_obj_align(s_nav, LV_ALIGN_BOTTOM_MID, 0, -DESK_NAV_BOTTOM);
    lv_obj_set_style_bg_color(s_nav, D_NAV_BG, 0);
    lv_obj_set_style_border_color(s_nav, D_NAV_BORDER, 0);
    lv_obj_set_style_border_width(s_nav, 1, 0);
    lv_obj_set_style_radius(s_nav, 19, 0); // 原型 .nav r19（§6 组件规格）
    lv_obj_set_style_pad_all(s_nav, DESK_NAV_PAD, 0);
    lv_obj_set_style_pad_column(s_nav, 0, 0);
    lv_obj_set_flex_flow(s_nav, LV_FLEX_FLOW_ROW);
    lv_obj_set_scrollable(s_nav, false);

    for (uint8_t i = 0; i < DESK_NAV_COUNT; i++) {
        lv_obj_t *item = lv_obj_create(s_nav);
        lv_obj_set_size(item, 0, LV_PCT(100));
        lv_obj_set_flex_grow(item, 1);
        lv_obj_set_style_radius(item, 14, 0); // 原型 .nav button r14
        lv_obj_set_style_border_width(item, 0, 0);
        lv_obj_set_style_pad_all(item, 0, 0);
        lv_obj_set_style_pad_row(item, 3, 0); // 原型 gap 3
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollable(item, false);
        lv_obj_set_clickable(item, true);
        lv_obj_add_event_cb(item, nav_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        s_nav_icons[i] = desk_icon_create(item, s_nav_defs[i].icon,
                                          desk_theme_is_modern() ? 22 : DESK_NAV_ICON, D_TEXT2);
        s_nav_icon_on[i] = 0u;
        lv_obj_t *label = lv_label_create(item);
        lv_label_set_text(label, s_nav_defs[i].label);
        ui_theme_apply_text(label, desk_theme_is_modern() ? FONT_CALLOUT : FONT_CAPTION, D_TEXT2);
        s_nav_labels[i] = label;
        s_nav_items[i] = item;
    }
    nav_update();
}

// ---------- 页面容器 ----------

static lv_obj_t *page_obj_create(lv_obj_t *parent)
{
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_opa(page, 0, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_pad_hor(page, DESK_SAFE_HOR, 0);
    lv_obj_set_style_pad_top(page, DESK_SAFE_TOP, 0);
    lv_obj_set_style_pad_bottom(page, desk_theme_content_pad_bottom(), 0);
    lv_obj_set_style_pad_row(page, 0, 0);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(page, false);
    lv_obj_set_hidden(page, true);
    return page;
}

void desk_shell_create(lv_obj_t *screen)
{
    s_screen = screen;
    lv_obj_t *container = lv_obj_create(screen);
    s_container = container;
    lv_obj_set_size(container, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_opa(container, 0, 0);
    lv_obj_set_style_border_width(container, 0, 0);
    lv_obj_set_style_pad_all(container, 0, 0);
    lv_obj_set_scrollable(container, false);

    s_pages[DESK_PAGE_HOME] = page_obj_create(container);
    desk_home_create(s_pages[DESK_PAGE_HOME]);
    s_pages[DESK_PAGE_LIST] = page_obj_create(container);
    desk_list_create(s_pages[DESK_PAGE_LIST]);
    s_pages[DESK_PAGE_WIDGETS] = page_obj_create(container);
    desk_widgets_create(s_pages[DESK_PAGE_WIDGETS]);
    s_pages[DESK_PAGE_MED] = page_obj_create(container);
    desk_med_page_create(s_pages[DESK_PAGE_MED]);
    s_pages[DESK_PAGE_SYNC] = page_obj_create(container);
    desk_sync_create(s_pages[DESK_PAGE_SYNC]);
    s_pages[DESK_PAGE_SETTINGS] = page_obj_create(container);
    desk_settings_create(s_pages[DESK_PAGE_SETTINGS]);
    s_pages[DESK_PAGE_ABOUT] = page_obj_create(container);
    desk_about_create(s_pages[DESK_PAGE_ABOUT]);
    s_pages[DESK_PAGE_APPEARANCE] = page_obj_create(container);
    desk_appearance_create(s_pages[DESK_PAGE_APPEARANCE]);
#ifdef BEECORD_HAS_HANOI
    s_pages[DESK_PAGE_HANOI] = page_obj_create(container);
    desk_hanoi_create(s_pages[DESK_PAGE_HANOI]);
#endif
#ifdef BEECORD_HAS_METRONOME
    s_pages[DESK_PAGE_METRONOME] = page_obj_create(container);
    desk_metronome_create(s_pages[DESK_PAGE_METRONOME]);
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    s_pages[DESK_PAGE_PWR] = page_obj_create(container);
    s_pages[DESK_PAGE_PWR_REVIEW] = page_obj_create(container);
    s_pages[DESK_PAGE_PWR_TEST] = page_obj_create(container);
    s_pages[DESK_PAGE_PWR_EXPORT] = page_obj_create(container);
    desk_pwr_create_pages(s_pages[DESK_PAGE_PWR], s_pages[DESK_PAGE_PWR_REVIEW],
                          s_pages[DESK_PAGE_PWR_TEST], s_pages[DESK_PAGE_PWR_EXPORT]);
#endif

    nav_create(screen); // 导航最后创建，z 序在页面之上
    desk_shell_refresh_theme(); // 启动时一次性全量补齐各页初始主题样式（含页脚字体/边距）
    desk_shell_navigate(DESK_PAGE_HOME);
}

void desk_shell_refresh_theme(void)
{
    if (s_screen == NULL) {
        return;
    }
    desk_theme_sync_page();
    lv_obj_set_style_bg_color(s_screen, D_BG, 0);
    lv_obj_set_style_bg_color(s_container, D_BG, 0);
    for (uint8_t i = 0; i < (uint8_t)DESK_PAGE_COUNT; i++) {
        if (s_pages[i] != NULL) {
            lv_obj_set_style_pad_bottom(s_pages[i], desk_theme_content_pad_bottom(), 0);
        }
    }
    if (s_nav != NULL) {
        lv_obj_set_height(s_nav, desk_theme_nav_height());
        lv_obj_align(s_nav, LV_ALIGN_BOTTOM_MID, 0, -DESK_NAV_BOTTOM);
        lv_obj_set_style_bg_color(s_nav, D_NAV_BG, 0);
        lv_obj_set_style_border_color(s_nav, D_NAV_BORDER, 0);
        nav_update();
    }
    desk_home_apply_theme();
    desk_settings_apply_theme();
    desk_about_apply_theme();
    desk_appearance_apply_theme();
    desk_list_apply_theme();
    desk_sync_apply_theme();
    desk_widgets_apply_theme();
    desk_med_apply_theme();
#ifdef BEECORD_HAS_HANOI
    desk_hanoi_apply_theme();
#endif
#ifdef BEECORD_HAS_METRONOME
    desk_metronome_apply_theme();
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    desk_pwr_apply_theme();
#endif
    desk_rec_apply_theme();
    desk_overlay_apply_theme();
    ui_ota_overlay_apply_theme();
    ui_toast_apply_desk_theme();
    lv_obj_invalidate(s_screen);
}

static void page_apply_theme_for(desk_page_t page)
{
    switch (page) {
    case DESK_PAGE_HOME: desk_home_apply_theme(); break;
    case DESK_PAGE_LIST: desk_list_apply_theme(); break;
    case DESK_PAGE_WIDGETS: desk_widgets_apply_theme(); break;
    case DESK_PAGE_MED: desk_med_apply_theme(); break;
    case DESK_PAGE_SYNC: desk_sync_apply_theme(); break;
    case DESK_PAGE_SETTINGS: desk_settings_apply_theme(); break;
    case DESK_PAGE_ABOUT: desk_about_apply_theme(); break;
    case DESK_PAGE_APPEARANCE: desk_appearance_apply_theme(); break;
#ifdef BEECORD_HAS_HANOI
    case DESK_PAGE_HANOI: desk_hanoi_apply_theme(); break;
#endif
#ifdef BEECORD_HAS_METRONOME
    case DESK_PAGE_METRONOME: desk_metronome_apply_theme(); break;
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    case DESK_PAGE_PWR:
    case DESK_PAGE_PWR_REVIEW:
    case DESK_PAGE_PWR_TEST:
    case DESK_PAGE_PWR_EXPORT:
        desk_pwr_apply_theme();
        break;
#endif
    default: break;
    }
}

static void render_secondary_now(desk_page_t page, const device_snapshot_t *snapshot);

void desk_shell_navigate(desk_page_t page)
{
    if (page >= DESK_PAGE_COUNT || s_pages[page] == NULL) {
        return;
    }
#ifdef BEECORD_HAS_METRONOME
    if (s_current == DESK_PAGE_METRONOME && page != DESK_PAGE_METRONOME) {
        // 任何导航路径（底部导航/返回/卡片/PWR 双击回桌面）离开详情页立即停且不自动恢复。
        metronome_app_leave_page();
    }
#endif
    s_current = page;
    for (uint8_t i = 0; i < (uint8_t)DESK_PAGE_COUNT; i++) {
        lv_obj_set_hidden(s_pages[i], i != (uint8_t)page);
    }
    // 切页只对目标页应用主题/重建视图并刷新导航高亮，避免对全部隐藏页与全局浮层
    // 做无差别样式重设引发整树 layout dirty 和大帧阻塞触摸采样；换肤仍走全量刷新。
    desk_theme_sync_page();
    nav_update();
    page_apply_theme_for(page);

    render_secondary_now(page, desk_shell_device_snapshot());
}

desk_page_t desk_shell_current(void)
{
    return s_current;
}

const device_snapshot_t *desk_shell_device_snapshot(void)
{
    device_model_snapshot(&s_ui_device_snapshot);
    return &s_ui_device_snapshot;
}

#ifdef BEECORD_HAS_MED
const med_snapshot_t *desk_shell_med_snapshot(void)
{
    device_model_med_snapshot(&s_ui_med_snapshot);
    return &s_ui_med_snapshot;
}
#endif

void desk_shell_set_power(uint8_t pct, bool charging)
{
    s_power_pct = pct;
    s_power_charging = charging;
    desk_home_set_power(pct, charging);
}

uint8_t desk_shell_power_pct(void)
{
    return s_power_pct;
}

bool desk_shell_power_charging(void)
{
    return s_power_charging;
}

static void render_secondary_now(desk_page_t page, const device_snapshot_t *snapshot)
{
    if (snapshot == NULL) {
        return;
    }
    switch (page) {
    case DESK_PAGE_HOME: desk_home_render(snapshot); break;
    case DESK_PAGE_LIST: desk_list_render(snapshot); break;
    case DESK_PAGE_SYNC: desk_sync_render(snapshot); break;
    case DESK_PAGE_SETTINGS: desk_settings_render(snapshot); break;
    case DESK_PAGE_ABOUT: desk_about_render(snapshot); break;
    default: break;
    }
}

void desk_shell_render(const device_snapshot_t *snapshot)
{
#ifdef BEECORD_HAS_HANOI
    desk_hanoi_render();
#endif
#ifdef BEECORD_HAS_METRONOME
    desk_metronome_render();
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    desk_pwr_render();
#endif
    render_secondary_now(s_current, snapshot);
}

// ---------- 共享助手 ----------

void desk_page_head_apply_theme(lv_obj_t *head)
{
    if (head == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_height(head, desk_theme_page_head_height());
    lv_obj_t *left = lv_obj_get_child(head, 0);
    if (left != NULL) {
        lv_obj_t *title = lv_obj_get_child(left, 0);
        if (title != NULL) {
            ui_theme_apply_text(title, modern ? FONT_PAGE_TITLE : FONT_TITLE, D_TEXT);
        }
        lv_obj_t *subtitle = lv_obj_get_child(left, 1);
        if (subtitle != NULL) {
            ui_theme_apply_text(subtitle, modern ? FONT_BODY : FONT_CALLOUT, D_TEXT2);
        }
    }
    lv_obj_t *meta = lv_obj_get_child(head, 1);
    if (meta != NULL) {
        ui_theme_apply_text(meta, modern ? FONT_CALLOUT : FONT_CAPTION, D_TEXT2);
    }
}

lv_obj_t *desk_page_head_create(lv_obj_t *page, const char *title, lv_obj_t **subtitle_out)
{
    lv_obj_t *head = lv_obj_create(page);
    lv_obj_set_size(head, LV_PCT(100), DESK_PAGE_HEAD_H);
    lv_obj_set_style_bg_opa(head, 0, 0);
    lv_obj_set_style_border_width(head, 0, 0);
    lv_obj_set_style_pad_all(head, 0, 0);
    lv_obj_set_style_pad_left(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_right(head, DESK_PAGE_HEAD_INSET_X, 0);
    lv_obj_set_style_pad_top(head, DESK_PAGE_HEAD_INSET_Y, 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(head, 0, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scrollable(head, false);

    lv_obj_t *left = lv_obj_create(head);
    lv_obj_set_size(left, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_style_bg_opa(left, 0, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_style_pad_column(left, 8, 0); // 原型 .page-subtitle margin-left 8
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_END); // 副标题贴标题基线（flex 无 baseline，底对齐近似）
    lv_obj_set_scrollable(left, false);

    lv_obj_t *title_lab = lv_label_create(left);
    lv_label_set_text(title_lab, title);
    ui_theme_apply_text(title_lab, FONT_TITLE, UI_COLOR_TEXT_PRIMARY);
    if (subtitle_out != NULL) {
        lv_obj_t *subtitle = lv_label_create(left);
        ui_theme_apply_text(subtitle, FONT_CALLOUT, UI_COLOR_TEXT_SECONDARY);
        lv_label_set_text(subtitle, "");
        *subtitle_out = subtitle;
    }

    lv_obj_t *meta = lv_label_create(head);
    ui_theme_apply_text(meta, FONT_CAPTION, UI_COLOR_TEXT_SECONDARY);
    lv_obj_set_style_margin_top(meta, 5, 0); // 原型 .page-meta padding-top 5
    lv_label_set_text(meta, "");
    return meta;
}

bool desk_ble_is_on(const device_snapshot_t *snapshot)
{
    return snapshot->ble_state != BUZZ_BLE_STATE_OFF &&
           snapshot->ble_state != BUZZ_BLE_STATE_ERROR;
}

const char *desk_ble_status_text(const device_snapshot_t *snapshot)
{
    switch (snapshot->ble_state) {
    case BUZZ_BLE_STATE_CONNECTED:
        return "BLE 已连接";
    case BUZZ_BLE_STATE_DISCOVERABLE:
        return "BLE 可连接";
    default:
        return "BLE";
    }
}

void desk_page_head_set_meta(lv_obj_t *meta, const device_snapshot_t *snapshot)
{
    char buf[24];
    if (desk_shell_power_pct() == 0xFFu) {
        snprintf(buf, sizeof(buf), "--%% · BLE %s",
                 desk_ble_is_on(snapshot) ? "开启" : "关闭");
    } else {
        snprintf(buf, sizeof(buf), "%u%% · BLE %s", (unsigned)desk_shell_power_pct(),
                 desk_ble_is_on(snapshot) ? "开启" : "关闭");
    }
    if (meta != NULL && strcmp(lv_label_get_text(meta), buf) != 0) {
        lv_label_set_text(meta, buf);
    }
}

#ifndef ESP_PLATFORM
int desk_shell_sim_nav_active_index(void)
{
    for (uint8_t i = 0; i < DESK_NAV_COUNT; i++) {
        if (s_nav_items[i] != NULL && !lv_obj_is_hidden(s_nav_items[i]) &&
            lv_obj_get_style_bg_opa(s_nav_items[i], LV_PART_MAIN) == LV_OPA_COVER) {
            return (int)i;
        }
    }
    return -1;
}

lv_obj_t *desk_shell_sim_nav_item_obj(uint8_t index)
{
    return index < DESK_NAV_COUNT ? s_nav_items[index] : NULL;
}
#endif
