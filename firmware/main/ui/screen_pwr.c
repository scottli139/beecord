// 熄屏管理器实现（screen_pwr.c，M5.1）。
//
// D6：2.06 已验证的熄屏路径为纯黑覆盖层 + 触摸 indev 停用；不重建帧缓冲。
// 亮度命令因 SPI flush 并发问题暂未接入。2.16 需独立验证，不继承 2.06 的功耗结论。
#include "screen_pwr.h"

#include <stdio.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"

#include "theme.h"
#include "ui_task.h"

static const char *TAG = "screen_pwr";

static lv_obj_t *s_black;    // 熄屏黑层（z60：最后创建，位于指示点之上）
static lv_indev_t *s_indev;
static bool s_off;
static uint32_t s_off_timeout_ms = UI_SCREEN_OFF_MS; // M5.4：可经 settings 配置

// 熄屏当前由纯黑覆盖 + 触摸停用完成，亮度命令保持断开。
// 内部自获取 LVGL 锁：lv_indev_enable/对象操作是 LVGL API；且亮度命令走 SPI 面板 io，
// 必须与 LVGL flush 互斥——否则 tx_param(同步) 与 tx_color(DMA) 并发会丢完成回调，
// LVGL 卡死在 wait_for_flushing（taskLVGL 看门狗实锤，M5.1 实机定位）。
// 锁为递归互斥，LVGL 任务上下文（定时器）调用安全。
bool screen_pwr_set_on(bool on)
{
    if (s_black == NULL) {
        return false;
    }
    board_display_lock(0);
    if (on == !s_off) {
        // 已是目标态：on 路径也要重置无操作计时——否则周期性"保持常亮"调用
        // （REPL 调试/未来下载防熄屏）无法推迟自动熄屏（M5.1 实锤的逻辑缺口）
        if (on) {
            lv_display_trigger_activity(lv_display_get_default());
        }
        board_display_unlock();
        return s_off;
    }
    if (on) {
        lv_obj_set_hidden(s_black, true);
        if (s_indev != NULL) {
            lv_indev_enable(s_indev, true);
        }
        lv_display_trigger_activity(lv_display_get_default());
        s_off = false;
        ESP_LOGI(TAG, "screen on");
    } else {
        lv_obj_set_hidden(s_black, false);
        // 桌面端 layer_top 上的提醒/系统/OTA 浮层晚于黑层创建；熄屏时必须把黑层
        // 提到最前，否则浮层仍显示在“已熄屏（触控停用）”的屏幕上造成按钮无响应。
        // 浮层显示时仍通过 screen_pwr_set_on(true) 穿透点亮并隐藏黑层。
        lv_obj_move_foreground(s_black);
        if (s_indev != NULL) {
            lv_indev_enable(s_indev, false);
        }
        s_off = true;
        ESP_LOGI(TAG, "screen off");
    }
    // 亮度命令（SH8601 亮度 = SPI 同步轮询 tx_param）与 LVGL flush（异步 DMA
    // tx_color）交替会打挂 SPI 完成中断——实机实锤：之后 LVGL 永久卡死
    // wait_for_flushing。M5.1 熄屏先只用纯黑覆盖层（AMOLED 黑像素不发光，
    // 功耗与亮度 0 等效）；亮度命令留待 M5.2 按"渲染帧内发送"或官方修复后再接。
    // bsp_display_backlight_on/off 调用点保留在此注释旁以便恢复。
    board_display_unlock();
    return s_off;
}

bool screen_pwr_is_off(void)
{
    return s_off;
}

// 无操作监视：LVGL indev inactive time 达阈值即熄屏
static void off_monitor(lv_timer_t *timer)
{
    (void)timer;
    if (s_off || s_black == NULL) {
        return;
    }
    if (s_off_timeout_ms == 0u) {
        return; // 0=永不熄屏（设置项）
    }
    uint32_t idle = lv_display_get_inactive_time(lv_display_get_default());
    if (idle >= s_off_timeout_ms) {
        screen_pwr_set_on(false);
    }
}

esp_err_t screen_pwr_init(lv_obj_t *screen, lv_indev_t *indev)
{
    ESP_RETURN_ON_FALSE(screen != NULL, ESP_ERR_INVALID_ARG, TAG, "screen null");

    // 熄屏层：全屏纯黑无内容、触控关闭由 indev 停用保证（DESIGN_SYSTEM §3 z60）
    s_black = lv_obj_create(screen);
    lv_obj_set_size(s_black, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_style_bg_color(s_black, UI_COLOR_BG, 0);
    lv_obj_set_style_bg_opa(s_black, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_black, 0, 0);
    lv_obj_set_style_pad_all(s_black, 0, 0);
    lv_obj_set_style_radius(s_black, 0, 0);
    lv_obj_set_scrollable(s_black, false);
    lv_obj_set_clickable(s_black, false);
    lv_obj_set_hidden(s_black, true); // 显示时置顶覆盖 layer_top 浮层（见 set_on(false)）
    s_indev = indev;

    // M5.2：BOOT 唤醒轮询已由 sys/keyd_gpio（keyd 状态机）接管并投递 UI 队列。
    // 本模块只留无操作熄屏监视（LVGL timer 上下文）。

    lv_timer_create(off_monitor, 500, NULL);

    ESP_LOGI(TAG, "screen pwr manager up (off timeout %d ms)", UI_SCREEN_OFF_MS);
    return ESP_OK;
}

void screen_pwr_set_timeout_ms(uint32_t ms)
{
    s_off_timeout_ms = ms;
}
