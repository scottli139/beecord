// 熄屏管理器实现（screen_pwr.c，M5.1；2.16 面板低功耗扩展 2026-12-22）。
//
// 通用基础层（全板型）：纯黑覆盖层（AMOLED 黑像素不发光）+ 触摸 indev 停用，LVGL worker 保持运行。
// 低功耗扩展层（仅 2.16，board_display_low_power_supported=true）：
//   熄屏时用 dummy draw 切断 LVGL 到物理 SPI 面板的帧流（LVGL worker 与 msg_pump 照常运行），
//   再按模式让 CO5300 进 Deep Standby（模式 1）或 Display Off（模式 2）；唤醒先恢复面板命令，
//   隐藏黑层后再关 dummy draw 触发全屏重绘。任一步骤失败回滚并熔断退回纯黑层，保证亮屏可用。
#include "screen_pwr.h"

#include <stdio.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"

#include "ota_overlay.h"
#include "theme.h"
#include "ui_task.h"
#include "ui_toast.h"
#ifdef BOARD_UI_FORM_DESK
#include "desktop/desk_overlay.h"
#endif

static const char *TAG = "screen_pwr";

static lv_obj_t *s_black;    // 熄屏黑层（z60：最后创建，位于指示点之上）
static lv_indev_t *s_indev;
static bool s_off;
static bool s_lvgl_off_paused;
static bool s_lp_active;     // 当前熄屏是否已启用底层低功耗路径
static uint8_t s_lp_kind;    // 当前生效的低功耗类型（1=deep standby, 2=display off）
static bool s_lp_fused;      // 出错熔断：本启动内退回纯黑层
static uint8_t s_sleep_mode = 2u;
static uint32_t s_off_timeout_ms = UI_SCREEN_OFF_MS;

static bool enter_low_power_locked(uint8_t kind)
{
    if (board_display_dummy_draw_set(true) != ESP_OK) {
        return false;
    }
    esp_err_t ret = ESP_OK;
    if (kind == 1u) {
        ret = board_display_panel_sleep_set(true);
        if (ret != ESP_OK) {
            (void)board_display_panel_sleep_set(false);
        }
    } else {
        ret = board_display_panel_display_set(false);
        if (ret != ESP_OK) {
            (void)board_display_panel_display_set(true);
        }
    }
    if (ret != ESP_OK) {
        (void)board_display_dummy_draw_set(false);
        ESP_LOGW(TAG, "enter lp kind=%u failed: %s (rolled back dummy draw)", (unsigned)kind,
                 esp_err_to_name(ret));
        return false;
    }
    s_lp_kind = kind;
    s_lp_active = true;
    return true;
}

static void exit_low_power_locked(void)
{
    esp_err_t r1 = ESP_OK;
    if (s_lp_kind == 1u) {
        r1 = board_display_panel_sleep_set(false);
    } else if (s_lp_kind == 2u) {
        r1 = board_display_panel_display_set(true);
    }
    s_lp_active = false;
    // 隐藏黑层后再恢复 LVGL 全屏渲染，使恢复后的首帧即为正常界面
    lv_obj_set_hidden(s_black, true);
    if (s_indev != NULL) {
        lv_indev_enable(s_indev, true);
    }
    const esp_err_t r2 = board_display_dummy_draw_set(false);
    if (r1 != ESP_OK || r2 != ESP_OK) {
        s_lp_fused = true;
        ESP_LOGW(TAG, "exit lp degraded (panel=%s render=%s), fused",
                 esp_err_to_name(r1), esp_err_to_name(r2));
    }
}

bool screen_pwr_set_on(bool on)
{
    if (s_black == NULL) {
        return false;
    }
    board_display_lock(0);
    if (on == !s_off) {
        if (on) {
            lv_display_trigger_activity(lv_display_get_default());
        }
        board_display_unlock();
        return s_off;
    }
    if (on) {
        const bool was_lp = s_lp_active;
        if (was_lp) {
            exit_low_power_locked();
        } else {
            lv_obj_set_hidden(s_black, true);
            if (s_indev != NULL) {
                lv_indev_enable(s_indev, true);
            }
        }
        lv_display_trigger_activity(lv_display_get_default());
        s_off = false;
        ESP_LOGI(TAG, "%s", was_lp ? "screen on (low power wake)" : "screen on");
    } else {
        lv_obj_set_hidden(s_black, false);
        // 桌面端 layer_top 上的提醒/系统/OTA 浮层晚于黑层创建；熄屏时必须把黑层
        // 提到最前，否则浮层仍显示在“已熄屏（触控停用）”的屏幕上造成按钮无响应。
        lv_obj_move_foreground(s_black);
        if (s_indev != NULL) {
            lv_indev_enable(s_indev, false);
        }
        s_off = true;
        s_lp_active = false;
        if (board_display_low_power_supported() && !s_lp_fused && s_sleep_mode != 0u) {
            if (enter_low_power_locked(s_sleep_mode)) {
                ESP_LOGI(TAG, "screen off (lp mode %u)", (unsigned)s_sleep_mode);
            } else {
                s_lp_fused = true;
                ESP_LOGW(TAG, "low power enter failed, fused to black overlay");
            }
        }
        if (!s_lp_active) {
            ESP_LOGI(TAG, "screen off");
        }
    }
    board_display_unlock();
    return s_off;
}

bool screen_pwr_is_off(void)
{
    return s_off;
}

bool screen_pwr_is_lvgl_off_paused(void)
{
    return s_lvgl_off_paused;
}

bool screen_pwr_is_overlay_active(void)
{
    board_display_lock(0);
    bool active = ui_toast_is_visible() || ui_ota_overlay_is_visible();
#ifdef BOARD_UI_FORM_DESK
    active = active || desk_overlay_is_blocking();
#endif
    board_display_unlock();
    return active;
}

bool screen_pwr_set_sleep_mode(uint8_t mode)
{
    if (mode > 2u) {
        return false;
    }
    if (mode != 0u && (!board_display_low_power_supported() || s_lp_fused)) {
        return false;
    }
    if (s_off) {
        (void)screen_pwr_set_on(true);
    }
    s_sleep_mode = mode;
    ESP_LOGI(TAG, "sleep mode set to %u", (unsigned)s_sleep_mode);
    return true;
}

uint8_t screen_pwr_get_sleep_mode(void)
{
    return s_sleep_mode;
}

bool screen_pwr_low_power_fused(void)
{
    return s_lp_fused;
}

static void off_monitor(lv_timer_t *timer)
{
    (void)timer;
    if (s_off || s_black == NULL) {
        return;
    }
    if (s_off_timeout_ms == 0u) {
        return;
    }
    uint32_t idle = lv_display_get_inactive_time(lv_display_get_default());
    if (idle >= s_off_timeout_ms) {
        screen_pwr_set_on(false);
    }
}

esp_err_t screen_pwr_init(lv_obj_t *screen, lv_indev_t *indev)
{
    ESP_RETURN_ON_FALSE(screen != NULL, ESP_ERR_INVALID_ARG, TAG, "screen null");

    s_black = lv_obj_create(screen);
    lv_obj_set_size(s_black, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_style_bg_color(s_black, UI_COLOR_BG, 0);
    lv_obj_set_style_bg_opa(s_black, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_black, 0, 0);
    lv_obj_set_style_pad_all(s_black, 0, 0);
    lv_obj_set_style_radius(s_black, 0, 0);
    lv_obj_set_scrollable(s_black, false);
    lv_obj_set_clickable(s_black, false);
    lv_obj_set_hidden(s_black, true);
    s_indev = indev;

    lv_timer_create(off_monitor, 500, NULL);

    ESP_LOGI(TAG, "screen pwr manager up (off timeout %lu ms, low power supported=%d)",
             (unsigned long)s_off_timeout_ms, (int)board_display_low_power_supported());
    return ESP_OK;
}

void screen_pwr_set_timeout_ms(uint32_t ms)
{
    s_off_timeout_ms = ms;
}
