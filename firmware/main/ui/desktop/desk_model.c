// Beecord 2.16 桌面模型泵实现（desk_model.c）。
#include "desk_model.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define DESK_MODEL_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define DESK_MODEL_EXT_RAM
#endif

#include "device_model.h"
#include "desk_overlay.h"
#include "desk_med.h"
#include "desk_rec.h"
#include "desk_widgets.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "lvgl.h"
#include "ota_overlay.h"
#include "ui_toast.h"

static DESK_MODEL_EXT_RAM device_snapshot_t s_snapshot;
#ifdef BEECORD_HAS_MED
static DESK_MODEL_EXT_RAM med_snapshot_t s_med_snapshot;
#endif
static uint32_t s_notice_seq;

static void handle_notice(const device_snapshot_t *snapshot)
{
    if (snapshot->notice_seq == s_notice_seq) {
        return;
    }
    s_notice_seq = snapshot->notice_seq;
    switch (snapshot->notice) {
    case DEVICE_NOTICE_SETTING_SAVE_FAILED:
        ui_toast_show("已生效，保存失败", true);
        break;
    case DEVICE_NOTICE_FORMAT_DONE:
        ui_toast_show("格式化完成", false);
        break;
    case DEVICE_NOTICE_FORMAT_SAVE_FAILED:
        ui_toast_show("格式化完成，同步状态保存失败", true);
        break;
    case DEVICE_NOTICE_FORMAT_FAILED:
        ui_toast_show("格式化失败，请重试", true);
        break;
    case DEVICE_NOTICE_BUSY:
        ui_toast_show("录音或同步中，暂不可格式化", true); // 桌面文案（§4.5）
        break;
    case DEVICE_NOTICE_BLE_BUSY:
        ui_toast_show("同步中，完成后才能关闭", true);
        break;
    case DEVICE_NOTICE_THEME_SAVE_OK:
        ui_toast_show(desk_theme_current() == DESK_THEME_GRAPHITE ? "已应用 石墨"
                                                                   : "已应用 暖瓷",
                      false);
        break;
    case DEVICE_NOTICE_THEME_SAVE_FAILED:
        ui_toast_show("已应用，保存失败，重启后可能恢复", true);
        break;
    default:
        break;
    }
}

static void model_timer(lv_timer_t *timer)
{
    (void)timer;
    device_model_snapshot(&s_snapshot);
#ifdef BEECORD_HAS_MED
    // 用药提醒独立子通道（W1 T2.5/P3）：100 ms 按值拷贝到 PSRAM 后驱动三处渲染
    device_model_med_snapshot(&s_med_snapshot);
    desk_widgets_render(&s_med_snapshot);
    desk_med_render(&s_med_snapshot);
    desk_med_overlay_render(&s_med_snapshot, &s_snapshot);
#endif
    desk_shell_render(&s_snapshot);
    desk_overlay_render(&s_snapshot);
    ui_ota_overlay_render();
    desk_rec_render(&s_snapshot);
    handle_notice(&s_snapshot);
}

void desk_model_start(void)
{
#ifdef BEECORD_HAS_MED
    // 提醒层必须先于系统浮层/OTA 浮层创建，保证 z 序更低
    desk_med_overlay_create();
#endif
    desk_overlay_create();
    ui_ota_overlay_create();
    model_timer(NULL);
    lv_timer_create(model_timer, 100, NULL);
}
