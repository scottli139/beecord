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
#include "desk_rec.h"
#include "desk_shell.h"
#include "lvgl.h"
#include "ota_overlay.h"
#include "ui_toast.h"

static DESK_MODEL_EXT_RAM device_snapshot_t s_snapshot;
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
    default:
        break;
    }
}

static void model_timer(lv_timer_t *timer)
{
    (void)timer;
    device_model_snapshot(&s_snapshot);
    desk_shell_render(&s_snapshot);
    desk_overlay_render(&s_snapshot);
    ui_ota_overlay_render();
    desk_rec_render(&s_snapshot);
    handle_notice(&s_snapshot);
}

void desk_model_start(void)
{
    desk_overlay_create();
    ui_ota_overlay_create();
    model_timer(NULL);
    lv_timer_create(model_timer, 100, NULL);
}
