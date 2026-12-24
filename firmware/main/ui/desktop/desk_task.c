// Beecord 2.16 桌面 UI 任务与页面框架（desk_task.c）。
// 与手表 ui_task 同构：消息队列/按键 → 板级显示与 LVGL 任务 → 触控（失败降级）
// → 桌面外壳/会话屏/模型泵 → REPL 命令注册。2.16 为桌面录音终端：
// 无 tileview/佩戴交互，固定五项底部导航（ux-desktop-2.16.md §3）。
#include "ui_task.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "audio/buzz_recorder.h"
#include "buzz_cmds.h"
#include "desk_console.h"
#include "desk_list.h"
#include "desk_metrics.h"
#include "desk_med.h"
#include "med_service.h"
#include "desk_model.h"
#include "desk_overlay.h"
#include "desk_rec.h"
#include "desk_settings.h"
#include "desk_shell.h"
#include "desk_sync.h"
#include "desk_theme.h"
#include "screen_pwr.h"
#ifdef BOARD_AUTO_ROTATION
#include "orient_service.h"
#endif
#include "sys/keyd.h"
#include "sys/keyd_gpio.h"
#include "sys/power.h"
#include "sys/power_axp.h"
#include "theme.h"
#include "ui_rec.h"
#include "ui_snapshot.h"
#include "ui_toast.h"

static const char *TAG = "desk_ui";

#ifdef ESP_PLATFORM
void lv_mem_esp_init(void);
#endif

#define UI_TASK_PRIO 3
#define UI_TASK_STACK 16384
#define UI_MSG_QUEUE_LEN 16

static QueueHandle_t s_msg_q;
static lv_obj_t *s_scr_main;
static bool s_ready;
static esp_lcd_touch_handle_t s_tp;
static lv_indev_t *s_indev;

// ---------- 消息队列 ----------

esp_err_t ui_msg_post(const ui_msg_t *msg)
{
    if (s_msg_q == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xQueueSend(s_msg_q, msg, 0) != pdTRUE) {
        ESP_LOGW(TAG, "ui msg queue full, drop src=%d code=%d", (int)msg->src, (int)msg->code);
        return ESP_ERR_TIMEOUT;
    }
    // 若熄屏 worker 已事件化暂停则立即唤醒处理；未暂停时为纯检查开销
    screen_pwr_kick_lvgl();
    return ESP_OK;
}

// 按键事件分发（LVGL 任务上下文，锁已持有）。
// 2.16 实体键业务（电气已验证）：KEY3 单击=开始/停止、双击=暂停/继续、长按 1.5s=标记；
// PWR 单击由 power_axp 的 PKEY_SHORT_IRQ 投递，仅用于熄/亮屏；
// PWR 双击/长按与 BOOT 日常业务仍未启用。
static void handle_key_msg(const ui_msg_t *msg)
{
    const keyd_key_id_t key = (keyd_key_id_t)msg->code;
    const keyd_event_t ev = (keyd_event_t)msg->value;
    switch (key) {
    case KEYD_KEY_KEY3:
        if (ev == KEYD_EVENT_CLICK) {
            (void)ui_rec_request_toggle();
            lv_display_trigger_activity(lv_display_get_default());
        } else if (ev == KEYD_EVENT_DOUBLE_CLICK) {
            (void)ui_rec_request_pause_toggle();
        } else if (ev == KEYD_EVENT_LONG_PRESS_1_5S) {
            (void)ui_rec_request_mark();
        }
        break;
    case KEYD_KEY_PWR:
        if (ev == KEYD_EVENT_CLICK) {
            screen_pwr_set_on(screen_pwr_is_off());
        } else if (ev == KEYD_EVENT_DOUBLE_CLICK) {
            if (desk_rec_is_active()) {
                desk_rec_show(false); // 回桌面不停止录音
            }
            desk_shell_navigate(DESK_PAGE_HOME);
            lv_display_trigger_activity(lv_display_get_default());
        } else if (ev == KEYD_EVENT_LONG_PRESS_4_5S) {
            // 先记预期关机标记再落盘（均由电源任务内部 RAM 栈写 NVS）；松手取消会清除标记
            power_axp_request_expected_poweroff(true);
            power_axp_request_power_flush();
            desk_overlay_show_power();
        } else if (ev == KEYD_EVENT_WARN_CANCEL) {
            power_axp_request_expected_poweroff(false);
            desk_overlay_hide_power();
        }
        break;
    case KEYD_KEY_BOOT:
    default:
        break; // BOOT 保留给下载/恢复（§9.3）
    }
}

// 低电确认（与手表同语义）：未充电 <10% 且有活动会话 → 显式停止 + 重要 toast
static void handle_low_battery(void)
{
    if (buzz_recorder_state() == BUZZ_REC_STATE_IDLE) {
        ESP_LOGW(TAG, "低电确认但无活动会话，忽略");
        return;
    }
    ui_toast_show("电量过低，已自动保存", true);
    const esp_err_t ret = ui_rec_request_stop_low_battery();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "低电停止请求下发失败: %s（不静默）", esp_err_to_name(ret));
        ui_toast_show("停止失败", true);
    }
}

static void msg_pump(lv_timer_t *timer)
{
    (void)timer;
    ui_msg_t msg;
    while (xQueueReceive(s_msg_q, &msg, 0) == pdTRUE) {
        switch (msg.src) {
        case UI_MSG_SRC_DEBUG:
            if (msg.code == 1) {
                ui_snapshot_execute_from_ui_task();
            } else if (msg.code == 2) {
                desk_list_debug_scroll(msg.value);
            } else if (msg.code == 3) {
                desk_settings_debug_click((uint16_t)msg.value);
            } else if (msg.code == 4) {
                desk_overlay_debug_format(msg.value != 0);
            } else if (msg.code == 5) {
                desk_sync_debug_click();
            } else if (msg.code == 6) {
                // 用药动作调试/操作流：value = kind(1 take/2 skip/3 snooze/4 item take/5 item skip)
                // + slot<<8 + item<<16
                const uint32_t v = (uint32_t)msg.value;
                const uint8_t op = (uint8_t)(v & 0xFFu);
                const uint8_t slot = (uint8_t)((v >> 8) & 0xFFu);
                const uint8_t item = (uint8_t)((v >> 16) & 0xFFu);
                med_action_t act;
                memset(&act, 0, sizeof(act));
                act.slot_index = slot;
                act.item_index = MED_ACTION_ITEM_ALL;
                if (op == 1u) {
                    act.kind = (uint8_t)MED_ACTION_TAKEN;
                } else if (op == 2u) {
                    act.kind = (uint8_t)MED_ACTION_SKIPPED;
                } else if (op == 3u) {
                    act.kind = (uint8_t)MED_ACTION_SNOOZE;
                } else if (op == 4u) {
                    act.kind = (uint8_t)MED_ACTION_TAKEN;
                    act.item_index = item;
                } else if (op == 5u) {
                    act.kind = (uint8_t)MED_ACTION_SKIPPED;
                    act.item_index = item;
                }
                if (op >= 1u && op <= 5u) {
                    (void)med_service_post_action(&act);
                }
            } else if (msg.code == 7) {
                (void)desk_theme_set((desk_theme_id_t)msg.value); // P1 仿真/调试换肤
            } else {
                printf("ui msg: DEBUG code=%d value=%d\n", (int)msg.code, (int)msg.value);
            }
            break;
        case UI_MSG_SRC_KEY:
            handle_key_msg(&msg);
            break;
        case UI_MSG_SRC_REC: {
            const buzz_rec_evt_t evt = (buzz_rec_evt_t)msg.code;
            desk_rec_on_rec_event(evt);
            if (evt == BUZZ_REC_EVT_STOPPED) {
                ui_toast_show("已保存", false);
            }
            if (evt == BUZZ_REC_EVT_STOPPED || evt == BUZZ_REC_EVT_ERROR ||
                evt == BUZZ_REC_EVT_AUTO_STOPPED) {
                (void)buzz_cmds_request_refresh();
            }
            break;
        }
        case UI_MSG_SRC_PWR: {
            const uint8_t pct = (uint8_t)(msg.code & 0xFF);
            const bool charging = (msg.value & 0x1) != 0;
            const uint8_t events = (uint8_t)((msg.value >> 1) & 0xFF);
            desk_shell_set_power(pct, charging);
            if ((events & POWER_EVT_LOW_ON) != 0u) {
                handle_low_battery();
            }
            break;
        }
        default:
            ESP_LOGD(TAG, "msg src=%d code=%d value=%d pending", (int)msg.src,
                     (int)msg.code, (int)msg.value);
            break;
        }
    }
    // 排空末尾：若熄屏且允许 LVGL 暂停且队列仍空，由 worker 自暂停（内部 gate 互斥与谓词复查）
    screen_pwr_on_msg_pump_drained(s_msg_q);
}

// ---------- 导航（ui_task.h 公共 API 的桌面实现） ----------

void ui_nav_to_home(void)
{
    if (!s_ready) {
        return;
    }
    board_display_lock(0);
    if (desk_rec_is_active()) {
        desk_rec_show(false);
    }
    desk_shell_navigate(DESK_PAGE_HOME);
    board_display_unlock();
}

bool ui_is_main_screen_active(void)
{
    if (!s_ready) {
        return false;
    }
    return lv_screen_active() == s_scr_main;
}

bool ui_is_ready(void)
{
    return s_ready;
}

// ---------- 初始化 ----------

esp_err_t ui_init(void)
{
#ifdef ESP_PLATFORM
    lv_mem_esp_init();
#endif
    ESP_RETURN_ON_FALSE(!s_ready, ESP_ERR_INVALID_STATE, TAG, "ui already init");

    s_msg_q = xQueueCreate(UI_MSG_QUEUE_LEN, sizeof(ui_msg_t));
    ESP_RETURN_ON_FALSE(s_msg_q != NULL, ESP_ERR_NO_MEM, TAG, "msg queue create failed");
    ESP_RETURN_ON_ERROR(keyd_gpio_init(), TAG, "keyd gpio init failed");

    lv_display_t *disp = NULL;
    ESP_RETURN_ON_ERROR(board_display_init(UI_TASK_PRIO, UI_TASK_STACK, &disp), TAG,
                        "display init failed");

    esp_lcd_panel_io_handle_t tp_io = NULL;
    esp_lcd_touch_handle_t tp = NULL;
    esp_err_t touch_ret = board_touch_new(&tp, &tp_io);
    if (touch_ret == ESP_OK) {
        const esp_lv_adapter_touch_config_t touch_cfg =
            ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, tp);
        s_indev = esp_lv_adapter_register_touch(&touch_cfg);
        if (s_indev == NULL) {
            touch_ret = ESP_FAIL;
        }
    }
    if (touch_ret != ESP_OK) {
        ESP_LOGW(TAG, "touch init failed (%s), continue without touch",
                 esp_err_to_name(touch_ret));
        if (tp != NULL) {
            esp_lcd_touch_del(tp);
        }
        if (tp_io != NULL) {
            esp_lcd_panel_io_del(tp_io);
        }
    } else {
        s_tp = tp;
    }

    ESP_RETURN_ON_ERROR(board_display_brightness_init(), TAG, "brightness init failed");

    board_display_lock(0);

    s_scr_main = lv_obj_create(NULL);
    ui_theme_apply_screen(s_scr_main);
    desk_shell_create(s_scr_main);
    desk_rec_create(); // 独立录音会话屏
    ui_toast_init();   // toast（挂 layer_top，跨页面）

    // 熄屏黑层挂 layer_top：覆盖主屏与会话屏（z60 语义；浮层在其上可穿透点亮）
    const esp_err_t pwr_ret = screen_pwr_init(lv_layer_top(), s_indev);
    if (pwr_ret != ESP_OK) {
        board_display_unlock();
        ESP_LOGE(TAG, "screen pwr init failed (%s)", esp_err_to_name(pwr_ret));
        return pwr_ret;
    }

    lv_screen_load(s_scr_main);
    board_display_brightness_set(100);
    desk_model_start(); // 系统浮层 + 100ms 渲染泵
    ESP_LOGI(TAG, "UI model up, internal free=%u bytes",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

    board_display_unlock();

    ESP_RETURN_ON_ERROR(ui_rec_init(), TAG, "ui_rec init failed");

    lv_timer_create(msg_pump, 50, NULL);

    ESP_RETURN_ON_ERROR(desk_console_register(), TAG, "console register failed");

#ifdef BOARD_AUTO_ROTATION
    // 屏幕方向自动翻转服务：内部失败仅告警，不影响桌面 UI 主流程
    {
        const esp_err_t orient_ret = orient_service_start();
        if (orient_ret != ESP_OK) {
            ESP_LOGW(TAG, "orient service start failed (%s)", esp_err_to_name(orient_ret));
        }
    }
#endif

    s_ready = true;
    ESP_LOGI(TAG, "UI up (desktop, LVGL task prio %d, 5-page nav)", UI_TASK_PRIO);

    char recovered[80];
    if (ui_rec_take_recovered(recovered, sizeof(recovered))) {
        ui_toast_show("已恢复未保存录音", true); // 重要级：开机未亮屏须唤醒
    }
    return ESP_OK;
}

// 触摸调试（`ui touch`）：与 LVGL indev 同一条 esp_lcd_touch 读取路径
void ui_debug_touch_dump(void)
{
    if (s_tp == NULL) {
        printf("touch not init\n");
        return;
    }
    const esp_err_t r1 = esp_lcd_touch_read_data(s_tp);
    printf("touch indev: esp_lv_adapter IRQ\n");
    esp_lcd_touch_point_data_t td[2] = { 0 };
    uint8_t cnt = 0;
    const esp_err_t r2 = esp_lcd_touch_get_data(s_tp, td, &cnt, 2);
    printf("read=%s cnt=%u", esp_err_to_name(r1), cnt);
    for (int i = 0; i < cnt && i < 2; i++) {
        printf("  #%d x=%u y=%u id=%u str=%u", i, td[i].x, td[i].y, td[i].track_id,
               td[i].strength);
    }
    printf(" (get=%s)", esp_err_to_name(r2));

    if (board_display_lock(500)) {
        lv_indev_t *indev = lv_indev_get_next(NULL);
        if (indev != NULL) {
            lv_point_t p = { 0, 0 };
            lv_indev_get_point(indev, &p);
            printf(" | lvgl state=%d pt=(%ld,%ld)", (int)lv_indev_get_state(indev),
                   (long)p.x, (long)p.y);
        } else {
            printf(" | lvgl: no indev");
        }
        board_display_unlock();
    }
    printf("\n");
}
