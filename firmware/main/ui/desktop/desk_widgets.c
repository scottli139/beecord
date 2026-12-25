// Beecord 2.16 小组件页：通用五槽贴纸 Feature Card 列表。
// 生产按宏放 W1、节拍器、W2 电源卡（BEECORD_HAS_PWR_WIDGET）与汉诺塔入口卡（工具在前、娱乐在后），W3 不出现。
// 列表 1～2 张不滚动（页脚钉底），≥3 张纵向滚动（页脚内收列表末尾、N 项副标题、第 3 卡露出）。
#include "desk_widgets.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define DWIDGET_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define DWIDGET_EXT_RAM
#endif

#ifdef BEECORD_HAS_HANOI
#include "desk_hanoi.h"
#endif
#ifdef BEECORD_HAS_METRONOME
#include "desk_metronome.h"
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#endif
#include "desk_med.h"
#include "desk_theme.h"
#include "desk_wcard.h"
#include "med_model.h"
#include "theme.h"
#include "widget_icons.h"

#define WLIST_POOL 4u
#define FOOT_W1_ONLY "录音优先 · 录音中提醒仅显示，不播放提示音"
#define FOOT_GAME "录音优先 · 游戏静音 · 提醒规则不变"
#define FOOT_SCROLL "录音优先 · 向下滚动查看更多 · 提醒规则不变"

static DWIDGET_EXT_RAM wcard_t s_cards[WLIST_POOL];
static DWIDGET_EXT_RAM wcard_model_t s_models[WLIST_POOL];
static DWIDGET_EXT_RAM char s_state[WLIST_POOL][64];
static DWIDGET_EXT_RAM char s_meta[WLIST_POOL][96];
static DWIDGET_EXT_RAM char s_desc[WLIST_POOL][192];
static DWIDGET_EXT_RAM char s_pill[WLIST_POOL][8];
static desk_page_t s_slot_target[WLIST_POOL];
static bool s_slot_themed[WLIST_POOL];

static lv_obj_t *s_head;
static lv_obj_t *s_sub;
static lv_obj_t *s_head_meta;
static lv_obj_t *s_list;
static lv_obj_t *s_foot_outer;
static lv_obj_t *s_foot_inner;
static uint32_t s_hash;
static bool s_hash_valid;
static uint8_t s_cards_n;
static int s_last_meta_pct = -1;
static int s_last_meta_ble = -1;
static bool s_created;

#ifndef ESP_PLATFORM
static uint8_t s_sim_mock_tools;
#endif

static uint32_t fnv1a_bytes(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void set_hidden_if(lv_obj_t *o, bool hidden)
{
    if (o != NULL && lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

static void card_slot_clicked(lv_event_t *e)
{
    const uint8_t k = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    if (k < WLIST_POOL && k < s_cards_n) {
        desk_shell_navigate(s_slot_target[k]);
    }
}

static uint8_t bean_for_slot(const med_snapshot_slot_t *s, bool time_ok)
{
    if (!time_ok) {
        return WCARD_BEAN_PAUSED;
    }
    switch (s->agg) {
    case MED_AGG_TAKEN:
    case MED_AGG_SKIPPED:
        return WCARD_BEAN_DONE;
    case MED_AGG_PARTIAL:
        return (s->item_count > 0u && s->final_count >= s->item_count) ? WCARD_BEAN_DONE
                                                                     : WCARD_BEAN_DUE;
    case MED_AGG_MISSED:
    case MED_AGG_MISSED_MIXED:
        return WCARD_BEAN_MISSED;
    case MED_AGG_PENDING:
    case MED_AGG_SNOOZED:
        return WCARD_BEAN_DUE;
    case MED_AGG_UPCOMING:
    case MED_AGG_NONE:
    default:
        return WCARD_BEAN_IDLE;
    }
}

static void build_med_visual(const med_snapshot_t *snap, uint8_t handled, uint8_t visible,
                             bool time_ok, wcard_visual_t *v)
{
    memset(v, 0, sizeof(*v));
    if (visible == 0u) {
        v->kind = WCARD_VIS_NONE;
        return;
    }
    if (visible > WCARD_MAX_BEANS) {
        v->kind = WCARD_VIS_MINIBAR;
        const uint32_t pct = time_ok
                                 ? ((uint32_t)handled * 100u + (uint32_t)(visible / 2u)) /
                                       (uint32_t)visible
                                 : 0u;
        v->bar_pct = pct > 100u ? 100u : (uint8_t)pct;
        return;
    }
    v->kind = WCARD_VIS_BEANS;
    uint8_t n = 0;
    for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS && n < WCARD_MAX_BEANS; i++) {
        const med_snapshot_slot_t *s = &snap->slots[i];
        if (!desk_med_slot_visible(s)) {
            continue;
        }
        v->beans[n++] = bean_for_slot(s, time_ok);
    }
    v->bean_count = n;
}

static uint8_t build_med_card(const med_snapshot_t *snap, uint8_t *out_cards_n)
{
    const uint8_t k = *out_cards_n;
    char *state = s_state[k];
    char *meta = s_meta[k];
    char *desc = s_desc[k];
    state[0] = meta[0] = desc[0] = '\0';

    uint8_t visible = 0;
    uint8_t missed = 0;
    const uint8_t handled = desk_med_handled_slots(snap, &visible, &missed);
    const bool time_ok = desk_med_time_ok(snap) != false;
    bool all_done = false;

    if (snap->has_plan == 0u || snap->slot_count == 0u) {
        strcpy(state, "还没有用药计划");
        strcpy(meta, "请在 Studio 中设置");
        strcpy(desc, "连接 Studio 后会自动同步计划");
    } else if (visible == 0u) {
        char nx[80];
        strcpy(state, "今日没有安排");
        strcpy(meta, "今天不提醒");
        if (desk_med_next_occurrence(snap, nx, sizeof(nx))) {
            snprintf(desc, 192u, "下一次：%s", nx);
        } else {
            strcpy(desc, "暂无后续安排");
        }
    } else {
        const med_snapshot_slot_t *cur = NULL;
        const int ps = desk_med_prompt_slot(snap);
        if (ps >= 0 && (uint8_t)ps < snap->slot_count &&
            desk_med_slot_visible(&snap->slots[ps])) {
            cur = &snap->slots[ps];
        }
        // 与原型 medDueSlot 一致：跨天宽限优先、仅未全终态的到点时段，取第一个命中
        for (uint8_t pass = 0; cur == NULL && pass < 2u; pass++) {
            for (uint8_t i = 0; i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
                const med_snapshot_slot_t *s = &snap->slots[i];
                if (!desk_med_slot_visible(s) || s->active_today == 0u ||
                    s->final_count >= s->item_count) {
                    continue;
                }
                const bool cross = (s->flags & MED_SNAP_SLOT_CROSS_DAY) != 0u;
                if ((pass == 0u) != cross) {
                    continue;
                }
                if (s->agg == MED_AGG_PENDING || s->agg == MED_AGG_PARTIAL ||
                    s->agg == MED_AGG_SNOOZED) {
                    cur = s;
                    break;
                }
            }
        }
        for (uint8_t i = 0; cur == NULL && i < snap->slot_count && i < MED_SNAPSHOT_SLOTS; i++) {
            const med_snapshot_slot_t *s = &snap->slots[i];
            if (desk_med_slot_visible(s) && s->agg == MED_AGG_UPCOMING) {
                cur = s;
                break;
            }
        }
        if (cur == NULL) {
            strcpy(state, "今日已处理");
            snprintf(meta, 96u, "%u/%u 时段", (unsigned)handled, (unsigned)visible);
            all_done = missed == 0u;
            if (missed > 0u) {
                snprintf(desc, 192u, "含 %u 项错过", (unsigned)missed);
            } else {
                strcpy(desc, "明天继续按计划提醒");
            }
        } else {
            if (cur->agg == MED_AGG_SNOOZED) {
                strcpy(state, "已稍后 10 分钟");
            } else {
                snprintf(state, 64u, "下一项 %s", cur->local_time);
            }
            snprintf(meta, 96u, "%s · %u 项", cur->label, (unsigned)cur->item_count);
            size_t used = (size_t)snprintf(desc, 192u, "今日已处理 %u/%u 时段",
                                           (unsigned)handled, (unsigned)visible);
            if (missed > 0u && used < 192u) {
                used += (size_t)snprintf(desc + used, 192u - used, " · 含 %u 项错过",
                                         (unsigned)missed);
            }
            if (snap->pending_sync_count > 0u && used < 192u) {
                (void)snprintf(desc + used, 192u - used, " · %" PRIu32 " 条待同步",
                               snap->pending_sync_count);
            }
        }
    }
    if (!time_ok) {
        strcpy(state, snap->time_suspect != 0u ? "时间异常" : "时间未确认");
        strcpy(meta, "提醒已暂停");
        strcpy(desc, "连接 Studio 重新对时后恢复计划");
        all_done = false;
    }
    snprintf(s_pill[k], 8u, "%s", time_ok ? "今日" : "暂停");

    wcard_model_t *m = &s_models[k];
    memset(m, 0, sizeof(*m));
    m->badge = WCARD_BADGE_AMBER;
    m->icon = all_done ? &wicon_st_med_done_40 : &wicon_st_med_40;
    m->title = "吃药打卡";
    m->pill = s_pill[k];
    m->big = state;
    m->sub = meta;
    m->desc = desc;
    build_med_visual(snap, handled, visible, time_ok, &m->visual);
    s_slot_target[k] = DESK_PAGE_MED;
    (*out_cards_n)++;
    return k;
}

#ifndef ESP_PLATFORM
static void build_mock_tool_card(uint8_t mock_idx, uint8_t slot, uint8_t *out_cards_n)
{
    const uint8_t k = slot;
    wcard_model_t *m = &s_models[k];
    memset(m, 0, sizeof(*m));
    s_state[k][0] = s_meta[k][0] = s_desc[k][0] = s_pill[k][0] = '\0';

    m->icon = NULL; // 使用 wcard_init 预建的线性图标占位，不带 W2/W3 贴纸进固件
    if (mock_idx == 0u) {
        m->badge = WCARD_BADGE_BLUE;
        m->title = "同步";
        snprintf(s_state[k], 64u, "--");
        snprintf(s_desc[k], 192u, "BLE");
        s_slot_target[k] = DESK_PAGE_SYNC;
    } else if (mock_idx == 1u) {
        m->badge = WCARD_BADGE_MINT;
        m->title = "存储";
        snprintf(s_state[k], 64u, "38%%");
        snprintf(s_desc[k], 192u, "--");
        m->visual.kind = WCARD_VIS_MINIBAR;
        m->visual.bar_pct = 38u;
        s_slot_target[k] = DESK_PAGE_LIST;
    } else {
        m->badge = WCARD_BADGE_BLUE;
        m->title = "设置";
        snprintf(s_state[k], 64u, "--");
        snprintf(s_desc[k], 192u, "--");
        s_slot_target[k] = DESK_PAGE_SETTINGS;
    }
    m->pill = s_pill[k];
    m->big = s_state[k];
    m->sub = NULL;
    m->desc = s_desc[k];
    (*out_cards_n)++;
}
#endif

#ifdef BEECORD_HAS_HANOI
static void build_hanoi_card(uint8_t *out_cards_n)
{
    const uint8_t k = *out_cards_n;
    if (k >= WLIST_POOL) {
        return;
    }
    wcard_model_t *m = &s_models[k];
    desk_hanoi_fill_wcard_model(m, s_state[k], sizeof(s_state[k]),
                                s_meta[k], sizeof(s_meta[k]),
                                s_pill[k], sizeof(s_pill[k]),
                                s_desc[k], sizeof(s_desc[k]));
    s_slot_target[k] = DESK_PAGE_HANOI;
    (*out_cards_n)++;
}
#endif

#ifdef BEECORD_HAS_METRONOME
static void build_metronome_card(uint8_t *out_cards_n)
{
    const uint8_t k = *out_cards_n;
    if (k >= WLIST_POOL) {
        return;
    }
    wcard_model_t *m = &s_models[k];
    desk_metronome_fill_wcard_model(m, s_state[k], sizeof(s_state[k]),
                                    s_meta[k], sizeof(s_meta[k]),
                                    s_pill[k], sizeof(s_pill[k]),
                                    s_desc[k], sizeof(s_desc[k]));
    s_slot_target[k] = DESK_PAGE_METRONOME;
    (*out_cards_n)++;
}
#endif

#ifdef BEECORD_HAS_PWR_WIDGET
static void build_power_card(uint8_t *out_cards_n)
{
    const uint8_t k = *out_cards_n;
    if (k >= WLIST_POOL) {
        return;
    }
    wcard_model_t *m = &s_models[k];
    desk_pwr_fill_wcard_model(m, s_state[k], sizeof(s_state[k]),
                              s_meta[k], sizeof(s_meta[k]),
                              s_pill[k], sizeof(s_pill[k]),
                              s_desc[k], sizeof(s_desc[k]));
    s_slot_target[k] = desk_pwr_card_target_page();
    (*out_cards_n)++;
}
#endif

static void apply_list_layout(uint8_t n)
{
    if (n == s_cards_n) {
        return;
    }
    s_cards_n = n;
    const bool scroll = n >= 3u;
    lv_obj_set_style_pad_row(s_list, scroll ? 8 : 12, 0);
    lv_obj_set_scroll_dir(s_list, scroll ? LV_DIR_VER : LV_DIR_NONE);
    lv_obj_set_scrollable(s_list, scroll);
    // 滚动条恒 OFF：与原型静态图一致不画右侧灰条；纵向滚动与手势惯性不受影响。
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);

    set_hidden_if(s_foot_outer, scroll);
    set_hidden_if(s_foot_inner, !scroll);
    for (uint8_t k = 0; k < WLIST_POOL; k++) {
        set_hidden_if(wcard_obj(&s_cards[k]), k >= n);
    }

    if (scroll) {
        char b[12];
        snprintf(b, sizeof(b), "%u 项", (unsigned)n);
        if (strcmp(lv_label_get_text(s_sub), b) != 0) {
            lv_label_set_text(s_sub, b);
        }
        set_hidden_if(s_sub, false);
        lv_obj_scroll_to_y(s_list, 0, LV_ANIM_OFF);
    } else {
        set_hidden_if(s_sub, true);
        lv_obj_scroll_to_y(s_list, 0, LV_ANIM_OFF);
    }
}

static void rebuild(const med_snapshot_t *snap, bool force_theme)
{
    uint8_t n = 0;
    build_med_card(snap, &n);
#ifdef BEECORD_HAS_HANOI
    const uint8_t mock_limit = (uint8_t)(WLIST_POOL - 1u); // 末尾给汉诺塔预留 1 槽
#else
    const uint8_t mock_limit = (uint8_t)WLIST_POOL;
#endif
#ifndef ESP_PLATFORM
    // 显式 mock 工具卡场景（wlist-sim-3/4cards）专测通用列表槽位机制，不插入生产节拍器卡。
    if (s_sim_mock_tools > 0u) {
        for (uint8_t m = 0; m < s_sim_mock_tools && n < mock_limit; m++) {
            build_mock_tool_card(m, n, &n);
        }
    } else
#endif
    {
#ifdef BEECORD_HAS_METRONOME
        build_metronome_card(&n);
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
        build_power_card(&n);
#endif
    }
#ifdef BEECORD_HAS_HANOI
    build_hanoi_card(&n);
#endif

    const bool two_game = (n == 2u && s_slot_target[1] == DESK_PAGE_HANOI);
    const char *foot = n >= 3u ? FOOT_SCROLL
                     : (two_game ? FOOT_GAME : FOOT_W1_ONLY);
    if (strcmp(lv_label_get_text(s_foot_outer), foot) != 0) {
        lv_label_set_text(s_foot_outer, foot);
    }
    if (strcmp(lv_label_get_text(s_foot_inner), foot) != 0) {
        lv_label_set_text(s_foot_inner, foot);
    }

    apply_list_layout(n);
    for (uint8_t k = 0; k < n; k++) {
        if (force_theme || !s_slot_themed[k]) {
            wcard_apply_theme(&s_cards[k], &s_models[k]);
            s_slot_themed[k] = true;
        } else {
            wcard_render(&s_cards[k], &s_models[k]);
        }
    }
}

void desk_widgets_create(lv_obj_t *page)
{
    s_head_meta = desk_page_head_create(page, "小组件", &s_sub);
    s_head = lv_obj_get_parent(s_head_meta);
    if (s_sub != NULL) {
        lv_obj_set_hidden(s_sub, true);
    }

    s_list = lv_obj_create(page);
    lv_obj_set_size(s_list, LV_PCT(100), 0);
    lv_obj_set_flex_grow(s_list, 1);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(s_list, 0, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 0, 0);
    lv_obj_set_style_pad_row(s_list, 12, 0);

    for (uint8_t k = 0; k < WLIST_POOL; k++) {
        wcard_init(&s_cards[k], s_list, DESK_ICON_NAV_SYNC);
        lv_obj_add_event_cb(wcard_obj(&s_cards[k]), card_slot_clicked, LV_EVENT_CLICKED,
                            (void *)(intptr_t)k);
        s_slot_target[k] = DESK_PAGE_MED;
        s_slot_themed[k] = false;
        lv_obj_set_hidden(wcard_obj(&s_cards[k]), true);
    }

    s_foot_outer = lv_label_create(page);
    lv_obj_set_width(s_foot_outer, LV_PCT(100));
    lv_obj_set_style_text_align(s_foot_outer, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_foot_outer, FOOT_W1_ONLY);

    // 列表内末尾页脚：在所有 4 个预建卡槽之后创建，恒为最后一个子对象；仅 ≥3 卡时显示。
    s_foot_inner = lv_label_create(s_list);
    lv_obj_set_width(s_foot_inner, LV_PCT(100));
    lv_obj_set_height(s_foot_inner, 20);
    lv_obj_set_style_margin_bottom(s_foot_inner, 4, 0);
    lv_obj_set_style_text_align(s_foot_inner, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_foot_inner, FOOT_SCROLL);
    lv_obj_set_hidden(s_foot_inner, true);

    s_hash = 0u;
    s_hash_valid = false;
    s_cards_n = 0xFFu;
    s_last_meta_pct = -1;
    s_last_meta_ble = -1;
    s_created = true;
}

void desk_widgets_apply_theme(void)
{
    if (!s_created) {
        return;
    }
    desk_page_head_apply_theme(s_head);
    const bool modern = desk_theme_is_modern();
    lv_obj_set_style_pad_top(s_foot_outer, modern ? 10 : 12, 0);
    ui_theme_apply_text(s_foot_outer, modern ? FONT_BODY : FONT_CAPTION, D_TEXT2);
    ui_theme_apply_text(s_foot_inner, FONT_BODY, D_TEXT2);
    for (uint8_t k = 0; k < WLIST_POOL; k++) {
        s_slot_themed[k] = false;
    }
    s_hash_valid = false;
    const med_snapshot_t *snap = desk_shell_med_snapshot();
    rebuild(snap, true);
    s_hash = fnv1a_bytes(((const uint8_t *)snap) + 4u, sizeof(*snap) - 4u);
#ifdef BEECORD_HAS_HANOI
    s_hash ^= desk_hanoi_card_sig() * 2654435761u;
#endif
#ifdef BEECORD_HAS_METRONOME
    s_hash ^= desk_metronome_card_sig() * 2246822519u;
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    s_hash ^= desk_pwr_card_sig() * 3266489917u;
#endif
#ifndef ESP_PLATFORM
    s_hash ^= (uint32_t)s_sim_mock_tools * 2654435761u;
#endif
    s_hash_valid = true;
}

void desk_widgets_render(const med_snapshot_t *snap)
{
    if (!s_created || snap == NULL) {
        return;
    }
    const int pct = desk_shell_power_pct();
    const int ble_on = desk_ble_is_on(desk_shell_device_snapshot()) ? 1 : 0;
    if (pct != s_last_meta_pct || ble_on != s_last_meta_ble) {
        desk_page_head_set_meta(s_head_meta, desk_shell_device_snapshot());
        s_last_meta_pct = pct;
        s_last_meta_ble = ble_on;
    }

    uint32_t h = fnv1a_bytes(((const uint8_t *)snap) + 4u, sizeof(*snap) - 4u);
#ifdef BEECORD_HAS_HANOI
    h ^= desk_hanoi_card_sig() * 2654435761u;
#endif
#ifdef BEECORD_HAS_METRONOME
    h ^= desk_metronome_card_sig() * 2246822519u;
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    h ^= desk_pwr_card_sig() * 3266489917u;
#endif
#ifndef ESP_PLATFORM
    h ^= (uint32_t)s_sim_mock_tools * 2654435761u;
#endif
    if (s_hash_valid && h == s_hash) {
        return;
    }
    s_hash = h;
    s_hash_valid = true;
    rebuild(snap, false);
}

#ifndef ESP_PLATFORM
void desk_widgets_sim_set_mock_tools(uint8_t count)
{
    if (count > 2u) {
        count = 2u;
    }
    s_sim_mock_tools = count;
    s_hash_valid = false;
    for (uint8_t k = 0; k < WLIST_POOL; k++) {
        s_slot_themed[k] = false;
    }
}

uint8_t desk_widgets_sim_card_count(void)
{
    return s_cards_n == 0xFFu ? 0u : s_cards_n;
}

lv_obj_t *desk_widgets_sim_card_obj(uint8_t slot)
{
    if (slot >= WLIST_POOL || slot >= s_cards_n) {
        return NULL;
    }
    return wcard_obj(&s_cards[slot]);
}

lv_obj_t *desk_widgets_sim_list_obj(void)
{
    return s_list;
}

uint8_t desk_widgets_sim_foot_inner_visible(void)
{
    return (s_foot_inner != NULL && !lv_obj_is_hidden(s_foot_inner)) ? 1u : 0u;
}

int desk_widgets_sim_hanoi_slot(void)
{
    for (uint8_t k = 0u; k < WLIST_POOL && k < s_cards_n; k++) {
        if (s_slot_target[k] == DESK_PAGE_HANOI) {
            return (int)k;
        }
    }
    return -1;
}

int desk_widgets_sim_metronome_slot(void)
{
    for (uint8_t k = 0u; k < WLIST_POOL && k < s_cards_n; k++) {
        if (s_slot_target[k] == DESK_PAGE_METRONOME) {
            return (int)k;
        }
    }
    return -1;
}

int desk_widgets_sim_pwr_slot(void)
{
    for (uint8_t k = 0u; k < WLIST_POOL && k < s_cards_n; k++) {
        if (s_models[k].icon == &wicon_st_power_40) {
            return (int)k;
        }
    }
    return -1;
}

lv_obj_t *desk_widgets_sim_card_pill_label(uint8_t slot)
{
    return slot < WLIST_POOL ? s_cards[slot].pill_lab : NULL;
}

lv_obj_t *desk_widgets_sim_card_big_label(uint8_t slot)
{
    return slot < WLIST_POOL ? s_cards[slot].big : NULL;
}

lv_obj_t *desk_widgets_sim_card_desc_label(uint8_t slot)
{
    return slot < WLIST_POOL ? s_cards[slot].desc : NULL;
}

lv_obj_t *desk_widgets_sim_card_visual_obj(uint8_t slot)
{
    return slot < WLIST_POOL ? s_cards[slot].visual : NULL;
}
#endif
