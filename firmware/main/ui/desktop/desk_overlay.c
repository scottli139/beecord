// Beecord 2.16 桌面系统浮层实现（desk_overlay.c）。
#include "desk_overlay.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "buzz_cmds.h"
#include "desk_icons.h"
#include "desk_metrics.h"
#include "desk_rec.h"
#include "desk_theme.h"
#include "screen_pwr.h"
#include "theme.h"
#include "ui_format.h"
#include "ui_rec.h"
#include "ui_toast.h"

typedef enum {
    MODE_NONE = 0,
    MODE_STOP,       // 停止确认（UI 驱动）
    MODE_REC_ERROR,  // 录音异常（UI 驱动）
    MODE_MANUAL,     // 手动格式化确认（UI 驱动）
    MODE_CARD,       // 未识别卡格式化确认（模型驱动）
    MODE_FORMATTING, // 格式化执行中（模型驱动）
    MODE_FAILED,     // 格式化失败（模型驱动）
    MODE_POWER,      // 关机警告（UI 驱动，独立全屏层）
} overlay_mode_t;

static lv_obj_t *s_overlay; // 遮罩 + 对话框
static lv_obj_t *s_dialog;
static lv_obj_t *s_power_layer;
static lv_obj_t *s_power_count;
static lv_timer_t *s_power_hide_timer;
static lv_timer_t *s_power_count_timer;
static overlay_mode_t s_mode = MODE_NONE;
static lv_obj_t *s_format_fill;
static bool s_dismissed; // 未识别卡确认被取消后不再自动弹出（同手表语义）
static bool s_manual_committed; // 手动格式化已点确认（区分“等用户确认”与“格式化在途”）
static int s_power_remaining_s;

static void formatting_anim_cb(void *obj, int32_t v);

// ---------- 对话框装配 ----------

static void dialog_reset(void)
{
    if (s_format_fill != NULL) {
        lv_anim_delete(s_format_fill, formatting_anim_cb);
        s_format_fill = NULL;
    }
    lv_obj_clean(s_dialog);
}

static void dialog_icon(const char *symbol, bool amber)
{
    lv_obj_t *circle = lv_obj_create(s_dialog);
    lv_obj_set_size(circle, DESK_DIALOG_ICON, DESK_DIALOG_ICON);
    lv_obj_set_style_radius(circle, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_color(circle, amber ? D_AMBER_SOFT : D_DANGER_BG, 0);
    lv_obj_set_style_border_width(circle, 0, 0);
    lv_obj_set_style_pad_all(circle, 0, 0);
    lv_obj_set_scrollable(circle, false);
    lv_obj_t *icon = desk_symbol_create(circle, symbol, &lv_font_montserrat_20,
                                        amber ? D_ACCENT : D_DANGER_TEXT);
    lv_obj_center(icon);
    lv_obj_set_style_margin_bottom(circle, 12, 0); // 原型 .dialog-icon margin-bottom 12
}

static void dialog_title(const char *text)
{
    lv_obj_t *title = lv_label_create(s_dialog);
    ui_theme_apply_text(title, FONT_PAGE_TITLE, D_TEXT);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(title, text);
}

static void dialog_desc(const char *text)
{
    lv_obj_t *desc = lv_label_create(s_dialog);
    ui_theme_apply_text(desc, desk_theme_is_modern() ? FONT_SUBTITLE : FONT_CALLOUT, D_TEXT2);
    lv_obj_set_width(desc, LV_PCT(100));
    lv_obj_set_style_margin_top(desc, 9, 0); // 原型 .dialog p margin-top 9
    lv_obj_set_style_text_align(desc, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(desc, 6, 0); // 原型 line-height 1.7
    lv_label_set_long_mode(desc, LV_LABEL_LONG_WRAP);
    lv_label_set_text(desc, text);
}

typedef enum {
    BTN_PRIMARY = 0, // 琥珀底墨黑字
    BTN_DANGER,      // 红底白字
    BTN_NORMAL,      // card2 底
} dialog_btn_style_t;

// 按钮行容器（原型 .dialog-actions：grid 2 列 gap 10 margin-top 18；单按钮即 1 列）
static lv_obj_t *dialog_button_row(void)
{
    lv_obj_t *row = lv_obj_create(s_dialog);
    lv_obj_set_size(row, LV_PCT(100), desk_theme_is_modern() ? 52 : DESK_DIALOG_BTN_H);
    lv_obj_set_style_margin_top(row, 18, 0);
    lv_obj_set_style_bg_opa(row, 0, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_scrollable(row, false);
    return row;
}

static lv_obj_t *dialog_button(lv_obj_t *row, const char *text, dialog_btn_style_t style,
                               lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_obj_create(row);
    lv_obj_set_size(btn, 0, desk_theme_is_modern() ? 52 : DESK_DIALOG_BTN_H);
    lv_obj_set_flex_grow(btn, 1);
    lv_obj_set_style_radius(btn, 11, 0); // 原型 .dialog-actions button r11
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    switch (style) {
    case BTN_PRIMARY:
        lv_obj_set_style_bg_color(btn, D_ACTION, 0);
        break;
    case BTN_DANGER:
        lv_obj_set_style_bg_color(btn, D_DANGER_ACTION, 0);
        break;
    default:
        lv_obj_set_style_bg_color(btn, D_CARD2, 0);
        break;
    }
    lv_obj_t *lab = lv_label_create(btn);
    const lv_color_t text_color = style == BTN_PRIMARY
                                      ? D_ON_ACTION
                                      : (style == BTN_DANGER ? D_ON_DANGER : D_TEXT);
    ui_theme_apply_text(lab, desk_theme_is_modern() ? FONT_SUBTITLE : FONT_BODY_STRONG,
                        text_color);
    lv_label_set_text(lab, text);
    lv_obj_center(lab);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    return btn;
}

static void overlay_show(void)
{
    screen_pwr_set_on(true); // 高优先级层可穿透点亮（§3 熄屏层语义）
    lv_obj_set_hidden(s_overlay, false);
    lv_obj_move_foreground(s_overlay);
}

static void overlay_hide(void)
{
    s_mode = MODE_NONE;
    s_manual_committed = false;
    if (s_format_fill != NULL) {
        lv_anim_delete(s_format_fill, formatting_anim_cb);
        s_format_fill = NULL;
    }
    lv_obj_set_hidden(s_overlay, true);
}

// ---------- 各浮层 ----------

static void stop_cancel_clicked(lv_event_t *e)
{
    (void)e;
    overlay_hide();
}

static void stop_confirm_clicked(lv_event_t *e)
{
    (void)e;
    overlay_hide();
    (void)ui_rec_request_toggle(); // 录音中 toggle = 停止并保存
}

void desk_overlay_show_stop(uint32_t elapsed_ms)
{
    s_mode = MODE_STOP;
    dialog_reset();
    dialog_icon(LV_SYMBOL_STOP, false);
    dialog_title("停止并保存？");
    char desc[128];
    char dur[16];
    ui_format_duration(elapsed_ms, dur, sizeof(dur));
    snprintf(desc, sizeof(desc),
             "已录制 %s。可在列表查看，或用 Beecord Studio 同步。", dur);
    dialog_desc(desc);
    lv_obj_t *row = dialog_button_row();
    dialog_button(row, "继续录音", BTN_PRIMARY, stop_cancel_clicked);
    dialog_button(row, "停止并保存", BTN_DANGER, stop_confirm_clicked);
    overlay_show();
}

static void rec_error_close_clicked(lv_event_t *e)
{
    (void)e;
    overlay_hide();
    desk_rec_dismiss_error(); // 查看存储状态：退会话页并去录音列表
}

void desk_overlay_show_rec_error(void)
{
    s_mode = MODE_REC_ERROR;
    dialog_reset();
    dialog_icon(LV_SYMBOL_WARNING, false);
    dialog_title("录音异常停止");
    dialog_desc("存储写入失败，录音已停止。请检查存储卡后重试，并在录音列表中检查已生成的文件。");
    lv_obj_t *row = dialog_button_row();
    dialog_button(row, "查看存储状态", BTN_PRIMARY, rec_error_close_clicked);
    overlay_show();
}

static void manual_cancel_clicked(lv_event_t *e)
{
    (void)e;
    overlay_hide();
    ui_toast_show("已取消，未写入存储卡", false);
}

static void format_confirm_clicked(lv_event_t *e)
{
    (void)e;
    if (s_mode == MODE_MANUAL) {
        s_manual_committed = true; // 手动路径进入“格式化在途”（卡/未识别流程由模型态驱动）
    }
    // 手动（MOUNTED）与未识别卡（CANDIDATE/FAILED）共用确认入口；
    // 状态迁移由模型完成，浮层视图随模型泵切换
    if (buzz_cmds_format_action(BUZZ_FORMAT_CONFIRM) != ESP_OK) {
        ui_toast_show("操作繁忙，请重试", true);
    }
}

void desk_overlay_show_manual_format(void)
{
    s_mode = MODE_MANUAL;
    s_manual_committed = false;
    dialog_reset();
    dialog_icon(LV_SYMBOL_WARNING, false);
    dialog_title("格式化存储卡？");
    dialog_desc("将清除卡上全部录音和其他数据，未同步录音将永久丢失。Mac 上已经保存的副本不会被此操作删除。");
    lv_obj_t *row = dialog_button_row();
    dialog_button(row, "取消", BTN_PRIMARY, manual_cancel_clicked);
    dialog_button(row, "格式化", BTN_DANGER, format_confirm_clicked);
    overlay_show();
}

static void card_cancel_clicked(lv_event_t *e)
{
    (void)e;
    s_dismissed = true;
    if (buzz_cmds_format_action(BUZZ_FORMAT_CANCEL) != ESP_OK) {
        ui_toast_show("操作繁忙，请重试", true);
    }
    overlay_hide();
    ui_toast_show("已取消，未写入存储卡", false);
}

static void show_card_confirm(void)
{
    s_mode = MODE_CARD;
    dialog_reset();
    dialog_icon(LV_SYMBOL_WARNING, false);
    dialog_title("无法识别存储卡");
    dialog_desc("格式化为 FAT32？卡上全部数据将被清除。取消不会写入存储卡。");
    lv_obj_t *row = dialog_button_row();
    dialog_button(row, "取消", BTN_PRIMARY, card_cancel_clicked);
    dialog_button(row, "格式化", BTN_DANGER, format_confirm_clicked);
    overlay_show();
}

static void show_format_failed(void)
{
    s_mode = MODE_FAILED;
    dialog_reset();
    dialog_icon(LV_SYMBOL_WARNING, false);
    dialog_title("格式化失败");
    dialog_desc("卡上数据可能仍不可用。请检查存储卡后显式重试，不会自动循环擦写。");
    lv_obj_t *row = dialog_button_row();
    dialog_button(row, "取消", BTN_PRIMARY, card_cancel_clicked);
    dialog_button(row, "重试", BTN_DANGER, format_confirm_clicked);
    overlay_show();
}

static void formatting_anim_cb(void *obj, int32_t v)
{
    lv_obj_set_x((lv_obj_t *)obj, v);
}

static void show_formatting(void)
{
    s_mode = MODE_FORMATTING;
    dialog_reset();
    dialog_icon(LV_SYMBOL_SETTINGS, true);
    dialog_title("正在格式化…");
    dialog_desc("请勿断电或拔出存储卡。格式化完成前请保持设备开启。");
    // 不确定进度（§5：不提供虚假百分比）：35% 宽滑块单向循环扫过
    lv_obj_t *track = lv_obj_create(s_dialog);
    lv_obj_set_size(track, LV_PCT(100), 5);
    lv_obj_set_style_margin_top(track, 18, 0);
    lv_obj_set_style_bg_color(track, D_CARD2, 0);
    lv_obj_set_style_radius(track, 3, 0);
    lv_obj_set_style_border_width(track, 0, 0);
    lv_obj_set_style_pad_all(track, 0, 0);
    lv_obj_set_scrollable(track, false);
    lv_obj_t *fill = lv_obj_create(track);
    s_format_fill = fill;
    lv_obj_set_size(fill, LV_PCT(35), LV_PCT(100));
    lv_obj_set_style_bg_color(fill, D_ACTION, 0);
    lv_obj_set_style_radius(fill, 3, 0);
    lv_obj_set_style_border_width(fill, 0, 0);
    lv_obj_set_style_pad_all(fill, 0, 0);
    lv_obj_set_pos(fill, -133, 0); // 起始在轨道左外（380×35%≈133）
    lv_obj_set_scrollable(fill, false);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fill);
    lv_anim_set_values(&a, -133, 380);
    lv_anim_set_duration(&a, 1200);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_set_exec_cb(&a, formatting_anim_cb);
    lv_anim_start(&a);
    overlay_show();
}

// ---------- 关机警告层（z80 全屏纯黑，不可交互） ----------

static void power_hide_now(void)
{
    if (s_power_layer != NULL) {
        lv_obj_set_hidden(s_power_layer, true);
    }
    lv_timer_pause(s_power_hide_timer);
    lv_timer_pause(s_power_count_timer);
}

static void power_hide_cb(lv_timer_t *timer)
{
    (void)timer;
    power_hide_now();
}

static void power_count_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_power_remaining_s > 1) {
        s_power_remaining_s--;
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", s_power_remaining_s);
    lv_label_set_text(s_power_count, buf);
}

static void power_layer_create(void)
{
    s_power_layer = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_power_layer, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_color(s_power_layer, D_BG, 0);
    lv_obj_set_style_bg_opa(s_power_layer, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_power_layer, 0, 0);
    lv_obj_set_style_radius(s_power_layer, 0, 0);
    lv_obj_set_style_pad_all(s_power_layer, 0, 0);
    lv_obj_set_scrollable(s_power_layer, false);
    lv_obj_set_clickable(s_power_layer, false);
    lv_obj_set_hidden(s_power_layer, true);

    lv_obj_t *box = lv_obj_create(s_power_layer);
    lv_obj_set_size(box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(box, 0, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 0, 0);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(box, false);

    lv_obj_t *icon = desk_icon_create(box, DESK_ICON_POWER, 32, D_WARNING);
    lv_obj_set_style_margin_bottom(icon, 18, 0); // 原型 .power-overlay .icon margin-bottom 18
    lv_obj_t *title = lv_label_create(box);
    ui_theme_apply_text(title, FONT_PAGE_TITLE, D_TEXT);
    lv_label_set_text(title, "即将关机…");
    s_power_count = lv_label_create(box);
    ui_theme_apply_text(s_power_count, FONT_TIMER, D_TEXT);
    lv_obj_set_style_margin_top(s_power_count, 14, 0); // 原型 .power-count margin-top 14
    lv_label_set_text(s_power_count, "3");
    lv_obj_t *sub = lv_label_create(box);
    ui_theme_apply_text(sub, FONT_CAPTION, D_TEXT2);
    lv_obj_set_style_margin_top(sub, 10, 0);
    lv_label_set_text(sub, "继续按住电源键将关闭设备");

    s_power_hide_timer = lv_timer_create(power_hide_cb, 3500, NULL);
    lv_timer_pause(s_power_hide_timer);
    s_power_count_timer = lv_timer_create(power_count_cb, 900, NULL);
    lv_timer_pause(s_power_count_timer);
}

void desk_overlay_show_power(void)
{
    board_display_lock(0);
    if (s_power_layer == NULL) {
        power_layer_create();
    }
    screen_pwr_set_on(true); // 熄屏也要可见
    s_power_remaining_s = 3;
    lv_label_set_text(s_power_count, "3");
    lv_obj_set_hidden(s_power_layer, false);
    lv_obj_move_foreground(s_power_layer);
    lv_timer_set_period(s_power_hide_timer, 3500);
    lv_timer_reset(s_power_hide_timer);
    lv_timer_resume(s_power_hide_timer);
    lv_timer_reset(s_power_count_timer);
    lv_timer_resume(s_power_count_timer);
    board_display_unlock();
}

void desk_overlay_hide_power(void)
{
    board_display_lock(0);
    power_hide_now();
    board_display_unlock();
}

// ---------- 构建与模型驱动 ----------

void desk_overlay_create(void)
{
    s_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_overlay, DESK_SCREEN_W, DESK_SCREEN_H);
    lv_obj_set_style_bg_color(s_overlay, D_SCRIM, 0);
    lv_obj_set_style_bg_opa(s_overlay, D_SCRIM_OPA, 0); // rgba(0,0,0,.76)
    lv_obj_set_style_border_width(s_overlay, 0, 0);
    lv_obj_set_style_radius(s_overlay, 0, 0);
    lv_obj_set_style_pad_all(s_overlay, 28, 0); // 原型 .overlay padding 28
    lv_obj_set_scrollable(s_overlay, false);
    lv_obj_set_clickable(s_overlay, true); // 屏蔽穿透

    s_dialog = lv_obj_create(s_overlay);
    lv_obj_set_size(s_dialog, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_center(s_dialog);
    lv_obj_set_style_bg_color(s_dialog, D_CARD, 0);
    lv_obj_set_style_radius(s_dialog, 20, 0); // 原型 .dialog r20
    lv_obj_set_style_border_color(s_dialog, D_LINE, 0);
    lv_obj_set_style_border_width(s_dialog, D_CARD_BORDER ? 1 : 0, 0);
    lv_obj_set_style_pad_all(s_dialog, DESK_DIALOG_PAD, 0);
    lv_obj_set_flex_flow(s_dialog, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_dialog, 0, 0);
    lv_obj_set_flex_align(s_dialog, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_dialog, false);
    lv_obj_set_hidden(s_overlay, true);
}

void desk_overlay_apply_theme(void)
{
    if (s_overlay == NULL || s_dialog == NULL) {
        return;
    }
    lv_obj_set_style_bg_color(s_overlay, D_SCRIM, 0);
    lv_obj_set_style_bg_opa(s_overlay, D_SCRIM_OPA, 0);
    lv_obj_set_style_bg_color(s_dialog, D_CARD, 0);
    lv_obj_set_style_border_color(s_dialog, D_LINE, 0);
    lv_obj_set_style_border_width(s_dialog, D_CARD_BORDER ? 1 : 0, 0);
    if (lv_obj_is_hidden(s_overlay)) {
        return;
    }
    const bool committed = s_manual_committed;
    switch (s_mode) {
    case MODE_MANUAL:
        desk_overlay_show_manual_format();
        s_manual_committed = committed;
        break;
    case MODE_CARD:
        show_card_confirm();
        break;
    case MODE_FORMATTING:
        show_formatting();
        break;
    case MODE_FAILED:
        show_format_failed();
        break;
    default:
        break; // 录音会话/关机层在 P1 始终使用经典外观
    }
}

void desk_overlay_render(const device_snapshot_t *snapshot)
{
    const device_storage_state_t state = snapshot->storage_state;
    // 离开格式化候选族后复位"取消不再自动弹"标记（同手表 scr_format 语义）
    if (state == DEVICE_STORAGE_MOUNTED || state == DEVICE_STORAGE_UNAVAILABLE ||
        state == DEVICE_STORAGE_ERROR || state == DEVICE_STORAGE_UNKNOWN) {
        s_dismissed = false;
    }
    switch (s_mode) {
    case MODE_NONE:
        if (state == DEVICE_STORAGE_FORMAT_CANDIDATE ||
            state == DEVICE_STORAGE_FORMAT_CONFIRM) {
            if (!s_dismissed) {
                show_card_confirm();
            }
        } else if (state == DEVICE_STORAGE_FORMATTING) {
            show_formatting();
        } else if (state == DEVICE_STORAGE_FORMAT_FAILED) {
            show_format_failed();
        }
        break;
    case MODE_MANUAL:
        // 手动路径必须收敛全部终态（2026-12-09 复审缺陷）：格式化可能在两个渲染
        // 泵周期间完成（FORMATTING 窗口被错过），泵直接看到终态时仍处 MODE_MANUAL。
        // 以 s_manual_committed 区分“等用户确认”（MOUNTED 为常态，保持）与
        // “格式化在途”（MOUNTED=完成/忙碌拒绝，关闭；FAILED=失败页）。
        if (state == DEVICE_STORAGE_FORMATTING) {
            show_formatting();
        } else if (state == DEVICE_STORAGE_FORMAT_FAILED) {
            show_format_failed();
        } else if (state == DEVICE_STORAGE_MOUNTED) {
            if (s_manual_committed) {
                overlay_hide(); // 完成（toast 由通知弹出）或忙碌拒绝（toast 已示）
            }
        } else if (state == DEVICE_STORAGE_UNAVAILABLE || state == DEVICE_STORAGE_ERROR ||
                   state == DEVICE_STORAGE_UNKNOWN) {
            overlay_hide(); // 卡不可用：确认层使命结束
        }
        break;
    case MODE_CARD:
        if (state == DEVICE_STORAGE_FORMATTING) {
            show_formatting();
        } else if (state == DEVICE_STORAGE_FORMAT_FAILED) {
            show_format_failed();
        } else if (state == DEVICE_STORAGE_MOUNTED ||
                   state == DEVICE_STORAGE_UNAVAILABLE || state == DEVICE_STORAGE_ERROR ||
                   state == DEVICE_STORAGE_UNKNOWN) {
            overlay_hide();
        }
        break;
    case MODE_FORMATTING:
        if (state == DEVICE_STORAGE_FORMAT_FAILED) {
            show_format_failed();
        } else if (state == DEVICE_STORAGE_MOUNTED) {
            overlay_hide(); // 完成 toast 由模型通知统一弹出
        }
        break;
    case MODE_FAILED:
        if (state == DEVICE_STORAGE_FORMATTING) {
            show_formatting(); // 显式重试
        } else if (state == DEVICE_STORAGE_FORMAT_CANDIDATE && s_dismissed) {
            overlay_hide();
        } else if (state == DEVICE_STORAGE_MOUNTED ||
                   state == DEVICE_STORAGE_UNAVAILABLE || state == DEVICE_STORAGE_ERROR ||
                   state == DEVICE_STORAGE_UNKNOWN) {
            overlay_hide();
        }
        break;
    default:
        break; // STOP/REC_ERROR/POWER 为 UI 驱动，模型泵不干预
    }
}

void desk_overlay_debug_format(bool confirm)
{
    if (s_overlay == NULL || lv_obj_is_hidden(s_overlay)) {
        return;
    }
    // 触发当前对话框的右（确认）/左（取消）按钮
    lv_obj_t *row = lv_obj_get_child(s_dialog, -1);
    if (row == NULL || lv_obj_get_child_count(row) == 0u) {
        return;
    }
    lv_obj_t *btn = lv_obj_get_child(row, confirm ? -1 : 0);
    if (btn != NULL) {
        lv_obj_send_event(btn, LV_EVENT_CLICKED, NULL);
    }
}

bool desk_overlay_is_blocking(void)
{
    if (s_overlay != NULL && !lv_obj_is_hidden(s_overlay)) {
        return true;
    }
    if (s_power_layer != NULL && !lv_obj_is_hidden(s_power_layer)) {
        return true;
    }
    return false;
}
