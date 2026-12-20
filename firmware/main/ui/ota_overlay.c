#include "ota_overlay.h"

#include <stdio.h>

#include "buzz_fw.h"
#include "screen_pwr.h"
#include "sys/settings.h"
#include "theme.h"
#ifdef BOARD_UI_FORM_DESK
#include "desk_theme.h"
#endif

static lv_obj_t *s_root;
static lv_obj_t *s_card;
static lv_obj_t *s_title;
static lv_obj_t *s_desc;
static lv_obj_t *s_percent;
static lv_obj_t *s_bar;
static lv_obj_t *s_dismiss;
static lv_obj_t *s_dismiss_label;
static fw_update_state_t s_last_state = FW_UPDATE_STATE_UNSUPPORTED;
static uint32_t s_last_offset = UINT32_MAX;
static bool s_awake;

static void dismiss_cb(lv_event_t *event)
{
    (void)event;
    (void)fw_update_abort(buzz_fw_context());
}

static void set_hidden_state(bool hidden)
{
    if (s_root != NULL) {
        lv_obj_set_hidden(s_root, hidden);
    }
    if (s_awake == hidden) {
        if (hidden) {
            screen_pwr_set_timeout_ms((uint32_t)settings_get_u8(SETTINGS_SCREEN_OFF_S) * 1000u);
        } else {
            screen_pwr_set_timeout_ms(0);
            screen_pwr_set_on(true);
        }
        s_awake = !hidden;
    }
}

void ui_ota_overlay_create(void)
{
    s_root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_root, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_style_bg_color(s_root, UI_COLOR_SCRIM, 0);
    lv_obj_set_style_bg_opa(s_root, UI_OPA_SCRIM, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_style_radius(s_root, 0, 0);
    lv_obj_set_scrollable(s_root, false);
    lv_obj_set_clickable(s_root, true);

    s_card = lv_obj_create(s_root);
    lv_obj_set_width(s_card, LV_PCT(88));
    lv_obj_set_height(s_card, LV_SIZE_CONTENT);
    lv_obj_center(s_card);
    lv_obj_set_style_bg_color(s_card, UI_COLOR_CARD, 0);
    lv_obj_set_style_border_color(s_card, UI_COLOR_CARD2, 0);
    lv_obj_set_style_border_width(s_card, 1, 0);
    lv_obj_set_style_radius(s_card, UI_RADIUS_XL, 0);
    lv_obj_set_style_pad_all(s_card, UI_SPACE_5, 0);
    lv_obj_set_style_pad_row(s_card, UI_SPACE_3, 0);
    lv_obj_set_flex_flow(s_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_card, false);

    s_title = lv_label_create(s_card);
    ui_theme_apply_text(s_title, FONT_PAGE_TITLE, UI_COLOR_TEXT_PRIMARY);
    lv_obj_set_width(s_title, LV_PCT(100));
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);

    s_desc = lv_label_create(s_card);
    ui_theme_apply_text(s_desc, FONT_BODY, UI_COLOR_TEXT_SECONDARY);
    lv_obj_set_width(s_desc, LV_PCT(100));
    lv_obj_set_style_text_align(s_desc, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_desc, 6, 0);
    lv_label_set_long_mode(s_desc, LV_LABEL_LONG_WRAP);

    s_percent = lv_label_create(s_card);
    ui_theme_apply_text(s_percent, FONT_PAGE_TITLE, UI_COLOR_BRAND);
    lv_obj_set_style_text_align(s_percent, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_percent, LV_PCT(100));

    s_bar = lv_bar_create(s_card);
    lv_obj_set_width(s_bar, LV_PCT(100));
    lv_obj_set_height(s_bar, 8);
    lv_obj_set_style_bg_color(s_bar, UI_COLOR_CARD2, 0);
    lv_obj_set_style_bg_color(s_bar, UI_COLOR_BRAND, LV_PART_INDICATOR);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);

    s_dismiss = lv_obj_create(s_card);
    lv_obj_set_size(s_dismiss, LV_PCT(100), 48);
    lv_obj_set_style_bg_color(s_dismiss, UI_COLOR_CARD2, 0);
    lv_obj_set_style_radius(s_dismiss, UI_RADIUS_MD, 0);
    lv_obj_set_style_border_width(s_dismiss, 0, 0);
    lv_obj_set_style_pad_all(s_dismiss, 0, 0);
    lv_obj_set_clickable(s_dismiss, true);
    lv_obj_add_event_cb(s_dismiss, dismiss_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(s_dismiss);
    s_dismiss_label = label;
    ui_theme_apply_text(label, FONT_BODY_STRONG, UI_COLOR_TEXT_PRIMARY);
    lv_label_set_text(label, "知道了");
    lv_obj_center(label);

    lv_obj_set_hidden(s_root, true);
#ifdef BOARD_UI_FORM_DESK
    ui_ota_overlay_apply_theme();
#endif
}

#ifdef BOARD_UI_FORM_DESK
void ui_ota_overlay_apply_theme(void)
{
    if (s_root == NULL) {
        return;
    }
    const bool modern = desk_theme_is_modern();
    lv_obj_set_style_bg_color(s_root, D_SCRIM, 0);
    lv_obj_set_style_bg_opa(s_root, D_SCRIM_OPA, 0);
    lv_obj_set_style_bg_color(s_card, D_CARD, 0);
    lv_obj_set_style_border_color(s_card, D_LINE, 0);
    ui_theme_apply_text(s_title, FONT_PAGE_TITLE, D_TEXT);
    ui_theme_apply_text(s_desc, modern ? FONT_SUBTITLE : FONT_BODY, D_TEXT2);
    ui_theme_apply_text(s_percent, FONT_PAGE_TITLE, D_ACTION);
    lv_obj_set_style_bg_color(s_bar, D_CARD2, 0);
    lv_obj_set_style_bg_color(s_bar, D_ACTION, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_dismiss, D_CARD2, 0);
    ui_theme_apply_text(s_dismiss_label, modern ? FONT_SUBTITLE : FONT_BODY_STRONG, D_TEXT);
}
#endif

void ui_ota_overlay_render(void)
{
    if (s_root == NULL) {
        return;
    }
    fw_update_t *fw = buzz_fw_context();
    const fw_update_state_t state = fw_update_state(fw);
    const bool visible = fw_update_busy(fw) || state == FW_UPDATE_STATE_ERROR ||
                         state == FW_UPDATE_STATE_ROLLED_BACK;
    if (!visible) {
        set_hidden_state(true);
        s_last_state = state;
        return;
    }
    set_hidden_state(false);
    const uint32_t offset = fw_update_next_offset(fw);
    const uint32_t size = fw != NULL ? fw->image.size : 0;
    const bool transferring = state == FW_UPDATE_STATE_RECEIVING || state == FW_UPDATE_STATE_PAUSED;
    if (state != s_last_state) {
        const char *title = "固件更新";
        const char *desc = "请保持连接和设备供电";
        switch (state) {
        case FW_UPDATE_STATE_RECEIVING:
            title = "正在接收固件";
            desc = "正在写入非活动槽\n录音与设置不会被清除";
            break;
        case FW_UPDATE_STATE_PAUSED:
            title = "连接已中断";
            desc = "等待 Studio 重新连接\n已确认的进度仍然保留";
            break;
        case FW_UPDATE_STATE_VERIFYING:
            title = "正在校验固件";
            desc = "检查完整性、板型和发布签名\n尚未切换启动槽";
            break;
        case FW_UPDATE_STATE_READY:
            title = "固件已就绪";
            desc = "校验通过，等待从 Studio 重启\n不会自行重启";
            break;
        case FW_UPDATE_STATE_PENDING_VERIFY:
            title = "首启健康检查";
            desc = "确认存储、RTC、电源和界面正常\n未通过将恢复旧版本";
            break;
        case FW_UPDATE_STATE_ROLLED_BACK:
            title = "已恢复旧版本";
            desc = "新固件未通过健康检查\n录音与设置未删除";
            break;
        case FW_UPDATE_STATE_ERROR:
            title = "更新失败";
            desc = fw_update_error_name(fw_update_last_error(fw));
            break;
        default:
            break;
        }
        lv_label_set_text(s_title, title);
        lv_label_set_text(s_desc, desc);
        lv_obj_set_hidden(s_dismiss, state != FW_UPDATE_STATE_ERROR &&
                                   state != FW_UPDATE_STATE_ROLLED_BACK);
        lv_obj_set_hidden(s_bar, !transferring);
        lv_obj_set_hidden(s_percent, !transferring);
        s_last_state = state;
        s_last_offset = UINT32_MAX;
    }
    if (transferring && offset != s_last_offset) {
        const uint32_t percent = size > 0 ? offset * 100u / size : 0;
        char text[16];
        snprintf(text, sizeof(text), "%lu%%", (unsigned long)percent);
        lv_label_set_text(s_percent, text);
        lv_bar_set_value(s_bar, (int32_t)percent, LV_ANIM_OFF);
        s_last_offset = offset;
    }
}

bool ui_ota_overlay_is_visible(void)
{
    return s_root != NULL && !lv_obj_is_hidden(s_root);
}
