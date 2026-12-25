// Beecord 2.16 桌面 UI 任务与页面框架（desk_task.c）。
// 与手表 ui_task 同构：消息队列/按键 → 板级显示与 LVGL 任务 → 触控（失败降级）
// → 桌面外壳/会话屏/模型泵 → REPL 命令注册。2.16 为桌面录音终端：
// 无 tileview/佩戴交互，固定五项底部导航（ux-desktop-2.16.md §3）。
#include "ui_task.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "board.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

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
#include "desk_pwr.h"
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
#include "touch_hold.h"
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

static touch_hold_t s_touch_hold;
static lv_timer_t *s_touch_poll_timer;

typedef struct {
    uint32_t samples;
    uint32_t raw_ok;
    uint32_t raw_ack_err;
    uint32_t raw_other_err;
    uint32_t get_err;
    uint32_t rep_press_edges;
    uint32_t rep_release_edges;
    uint32_t rev_frames;
    uint32_t max_step_px;
    uint32_t refr_frames;
    uint64_t refr_dur_sum_us;
    uint32_t refr_dur_max_us;
    uint32_t refr_gap_n;
    uint64_t refr_gap_sum_us;
    uint32_t refr_gap_max_us;
    uint32_t inv_calls;
    uint64_t inv_pixels;
} touch_win_stats_t;

static touch_win_stats_t s_tw;
static bool s_diag_prev_pressed;
static bool s_diag_have_pt;
static int32_t s_diag_prev_x;
static int32_t s_diag_prev_y;
static int32_t s_diag_prev_dir_y;
static int64_t s_refr_start_us;
static int64_t s_prev_refr_ready_us;

static void touch_diag_note_output(uint8_t out_count, int32_t x, int32_t y)
{
    const bool pressed = out_count > 0u;
    if (pressed && !s_diag_prev_pressed) {
        s_tw.rep_press_edges++;
    } else if (!pressed && s_diag_prev_pressed) {
        s_tw.rep_release_edges++;
    }
    if (pressed && s_diag_prev_pressed && s_diag_have_pt) {
        const int32_t dx = x - s_diag_prev_x;
        const int32_t dy = y - s_diag_prev_y;
        const int32_t adx = dx < 0 ? -dx : dx;
        const int32_t ady = dy < 0 ? -dy : dy;
        const uint32_t step = (uint32_t)(adx + ady);
        if (step > s_tw.max_step_px) {
            s_tw.max_step_px = step;
        }
        if (dy != 0) {
            const int32_t dir = dy > 0 ? 1 : -1;
            if (s_diag_prev_dir_y != 0 && dir != s_diag_prev_dir_y) {
                s_tw.rev_frames++;
            }
            s_diag_prev_dir_y = dir;
        }
    }
    if (!pressed) {
        s_diag_prev_dir_y = 0;
    }
    s_diag_prev_pressed = pressed;
    if (pressed) {
        s_diag_have_pt = true;
        s_diag_prev_x = x;
        s_diag_prev_y = y;
    }
}

// 适配层 custom_touch_read 契约：返回 ESP_OK 时按 *count（>0 按下 / 0 释放）处理；
// 非 ESP_OK 会被适配层强制转为释放，因此固定路径恒返回 ESP_OK 并自行决定保持或释放。
static esp_err_t desk_touch_custom_read(esp_lcd_touch_handle_t tp,
                                        esp_lcd_touch_point_data_t *points, uint8_t *count,
                                        uint8_t max_count, void *user_ctx)
{
    (void)user_ctx;
    if (tp == NULL || points == NULL || count == NULL || max_count == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    s_tw.samples++;
    esp_err_t gr = ESP_OK;
    uint8_t n = 0u;
    const esp_err_t rr = esp_lcd_touch_read_data(tp);
    if (rr == ESP_OK) {
        s_tw.raw_ok++;
        gr = esp_lcd_touch_get_data(tp, points, &n, max_count);
        if (gr != ESP_OK) {
            s_tw.get_err++;
        }
    } else if (rr == ESP_ERR_INVALID_RESPONSE) {
        s_tw.raw_ack_err++;
    } else {
        s_tw.raw_other_err++;
    }

    touch_hold_out_t ho;
    const bool ok = (rr == ESP_OK && gr == ESP_OK);
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    touch_hold_step(&s_touch_hold, ok, n,
                    ok && n > 0u ? (int32_t)points[0].x : 0,
                    ok && n > 0u ? (int32_t)points[0].y : 0, now_ms, &ho);
    if (ho.count > 0u) {
        points[0].x = (uint16_t)ho.x;
        points[0].y = (uint16_t)ho.y;
        points[0].track_id = 0u;
        points[0].strength = 0u;
    }
    *count = ho.count;
    touch_diag_note_output(*count, ho.x, ho.y);
    return ESP_OK;
}

static void touch_hold_poll_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_indev != NULL && touch_hold_is_pressed(&s_touch_hold)) {
        (void)esp_lv_adapter_touch_notify_interrupt(s_indev);
    }
}


static void ui_refr_perf_cb(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    const int64_t now = esp_timer_get_time();
    if (code == LV_EVENT_RENDER_START) {
        s_refr_start_us = now;
        if (s_prev_refr_ready_us > 0) {
            const int64_t gap = now - s_prev_refr_ready_us;
            if (gap >= 0 && gap < 100000LL) {
                s_tw.refr_gap_n++;
                s_tw.refr_gap_sum_us += (uint64_t)gap;
                if ((uint32_t)gap > s_tw.refr_gap_max_us) {
                    s_tw.refr_gap_max_us = (uint32_t)gap;
                }
            }
        }
    } else if (code == LV_EVENT_RENDER_READY) {
        const int64_t dt = s_refr_start_us > 0 ? now - s_refr_start_us : 0;
        const uint32_t us = dt > 0 ? (uint32_t)dt : 0u;
        s_tw.refr_frames++;
        s_tw.refr_dur_sum_us += (uint64_t)us;
        if (us > s_tw.refr_dur_max_us) {
            s_tw.refr_dur_max_us = us;
        }
        s_prev_refr_ready_us = now;
    }
}

static void ui_inv_perf_cb(lv_event_t *e)
{
    const lv_area_t *area = lv_event_get_param(e);
    if (area == NULL) {
        return;
    }
    const int32_t w = lv_area_get_width(area);
    const int32_t h = lv_area_get_height(area);
    if (w <= 0 || h <= 0) {
        return;
    }
    s_tw.inv_calls++;
    s_tw.inv_pixels += (uint64_t)((uint32_t)w * (uint32_t)h);
}

static lv_display_t *s_disp;
static lv_timer_t *s_touch_retry_timer;
static int s_touch_retry_left;

static esp_err_t touch_try_init_once(void)
{
    board_display_lock(0);
    if (s_indev != NULL && s_tp != NULL) {
        board_display_unlock();
        return ESP_OK;
    }
    esp_lcd_panel_io_handle_t tp_io = NULL;
    esp_lcd_touch_handle_t tp = NULL;
    esp_err_t ret = board_touch_new(&tp, &tp_io);
    lv_indev_t *indev = NULL;
    if (ret == ESP_OK) {
        const esp_lv_adapter_touch_config_t touch_cfg = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(s_disp, tp);
        indev = esp_lv_adapter_register_touch(&touch_cfg);
        if (indev == NULL) {
            ret = ESP_FAIL;
        }
    }
    if (ret == ESP_OK) {
        s_tp = tp;
        s_indev = indev;
        const esp_lv_adapter_touch_callbacks_t tcb = {
            .custom_touch_read = desk_touch_custom_read,
            .user_ctx = NULL,
        };
        (void)esp_lv_adapter_set_touch_callbacks(s_indev, &tcb);
        lv_timer_t *rt = lv_indev_get_read_timer(s_indev);
        if (rt != NULL) {
            lv_timer_set_period(rt, 16u);
        }
        if (s_touch_poll_timer == NULL) {
            s_touch_poll_timer = lv_timer_create(touch_hold_poll_timer_cb, 20u, NULL);
        }
        screen_pwr_set_indev(s_indev);
        board_display_unlock();
        return ESP_OK;
    }

    s_indev = NULL;
    s_tp = NULL;
    if (tp != NULL) {
        esp_lcd_touch_del(tp);
    }
    if (tp_io != NULL) {
        esp_lcd_panel_io_del(tp_io);
    }
    board_display_unlock();
    ESP_LOGW(TAG, "touch init attempt failed (%s)", esp_err_to_name(ret));
    return ret;
}

static void touch_retry_timer_cb(lv_timer_t *timer)
{
    if (s_touch_retry_left > 0) {
        s_touch_retry_left--;
    }
    const esp_err_t ret = touch_try_init_once();
    if (ret == ESP_OK || s_touch_retry_left <= 0) {
        if (s_touch_retry_timer == timer) {
            s_touch_retry_timer = NULL;
        }
        lv_timer_delete(timer);
    }
}

void ui_debug_touch_stats(bool reset_counters)
{
    touch_win_stats_t tw;
    touch_hold_t hold;
    uint32_t dp_calls = 0u, dp_sum_us = 0u, dp_max_us = 0u, acts = 0u;
    int32_t scroll_y = -1;

    if (!board_display_lock(500)) {
        printf("tstat busy (lvgl lock timeout)\n");
        return;
    }
    if (reset_counters) {
        memset(&s_tw, 0, sizeof(s_tw));
        s_refr_start_us = 0;
        s_prev_refr_ready_us = 0;
        s_touch_hold.calls = 0u;
        s_touch_hold.ok_reads = 0u;
        s_touch_hold.fail_reads = 0u;
        s_touch_hold.hold_frames = 0u;
        s_touch_hold.timeout_releases = 0u;
        s_touch_hold.press_edges = 0u;
        s_touch_hold.release_edges = 0u;
        desk_pwr_perf_stats(NULL, NULL, NULL, true);
        s_diag_prev_pressed = s_touch_hold.pressed;
        s_diag_have_pt = s_touch_hold.pressed;
        s_diag_prev_x = s_touch_hold.x;
        s_diag_prev_y = s_touch_hold.y;
        s_diag_prev_dir_y = 0;
    }
    tw = s_tw;
    hold = s_touch_hold;
    desk_pwr_perf_stats(&dp_calls, &dp_sum_us, &dp_max_us, false);
    acts = desk_pwr_debug_action_calls();
    scroll_y = desk_pwr_debug_scroll_y();
    const int cur_page = (int)desk_shell_current();
    board_display_unlock();

    uint32_t io_calls = 0u, io_attempts = 0u, io_first_fail = 0u, io_retry_ok = 0u, io_final_fail = 0u;
    board_touch_io_stats(&io_calls, &io_attempts, &io_first_fail, &io_retry_ok, &io_final_fail);

    const uint64_t inv_px = tw.inv_pixels;
    const uint32_t inv_n = tw.inv_calls;
    const uint32_t refr_n = tw.refr_frames;
    const uint32_t refr_avg = refr_n > 0u ? (uint32_t)(tw.refr_dur_sum_us / refr_n) : 0u;
    const uint32_t gap_avg = tw.refr_gap_n > 0u ? (uint32_t)(tw.refr_gap_sum_us / tw.refr_gap_n) : 0u;
    const uint32_t dp_avg = dp_calls > 0u ? dp_sum_us / dp_calls : 0u;

    printf("tstat mode=fix page=%d scrOff=%d scrollY=%ld acts=%u "
           "samples=%u rawOk=%u ackErr=%u otherErr=%u getErr=%u "
           "holdF=%u holdTO=%u pEdge=%u rEdge=%u revF=%u maxStep=%u touchInit=%d bodyPtr=%p\n",
           cur_page, screen_pwr_is_off() ? 1 : 0, (long)scroll_y, (unsigned)acts,
           (unsigned)tw.samples, (unsigned)tw.raw_ok, (unsigned)tw.raw_ack_err,
           (unsigned)tw.raw_other_err, (unsigned)tw.get_err,
           (unsigned)hold.hold_frames, (unsigned)hold.timeout_releases,
           (unsigned)tw.rep_press_edges, (unsigned)tw.rep_release_edges,
           (unsigned)tw.rev_frames, (unsigned)tw.max_step_px,
           (s_indev != NULL && s_tp != NULL) ? 1 : 0, desk_pwr_debug_body_obj());
    printf("tstat2 refrN=%u refrAvgUs=%u refrMaxUs=%u gapAvgUs=%u gapMaxUs=%u "
           "invN=%u invPx=%llu dpN=%u dpAvgUs=%u dpMaxUs=%u ioCum=%u/%u/%u/%u ioAtt=%u\n",
           (unsigned)refr_n, (unsigned)refr_avg, (unsigned)tw.refr_dur_max_us,
           (unsigned)gap_avg, (unsigned)tw.refr_gap_max_us,
           (unsigned)inv_n, (unsigned long long)inv_px, (unsigned)dp_calls,
           (unsigned)dp_avg, (unsigned)dp_max_us,
           (unsigned)io_calls, (unsigned)io_first_fail,
           (unsigned)io_retry_ok, (unsigned)io_final_fail, (unsigned)io_attempts);
    if (reset_counters) {
        printf("tstat reset window counters (state kept)\n");
    }
}

void ui_debug_touch_probe(int duration_ms)
{
    if (duration_ms < 200) duration_ms = 200;
    if (duration_ms > 15000) duration_ms = 15000;
    if (s_indev == NULL) {
        printf("tprobe touch indev unavailable\n");
        return;
    }
    const int64_t t0 = esp_timer_get_time();
    const int64_t budget_us = (int64_t)duration_ms * 1000LL;
    while (esp_timer_get_time() - t0 < budget_us) {
        (void)esp_lv_adapter_touch_notify_interrupt(s_indev);
        usleep(5000u);
    }
    usleep(80000u);
    const uint32_t elapsed_ms = (uint32_t)((esp_timer_get_time() - t0) / 1000LL);
    printf("tprobe done durationMs=%u\n", (unsigned)elapsed_ms);
    ui_debug_touch_stats(false);
}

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

    s_disp = disp;
    touch_hold_init(&s_touch_hold);
    esp_err_t touch_ret = ESP_FAIL;
    for (int attempt = 0; attempt < 3; ++attempt) {
        touch_ret = touch_try_init_once();
        if (touch_ret == ESP_OK) {
            break;
        }
        if (attempt < 2) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    if (touch_ret != ESP_OK) {
        ESP_LOGW(TAG, "touch init failed after boot retries (%s), schedule background retry",
                 esp_err_to_name(touch_ret));
        board_display_lock(0);
        s_touch_retry_left = 30;
        if (s_touch_retry_timer == NULL) {
            s_touch_retry_timer = lv_timer_create(touch_retry_timer_cb, 2000, NULL);
        }
        board_display_unlock();
    }

    ESP_RETURN_ON_ERROR(board_display_brightness_init(), TAG, "brightness init failed");

    board_display_lock(0);
    lv_display_add_event_cb(disp, ui_refr_perf_cb, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(disp, ui_refr_perf_cb, LV_EVENT_RENDER_READY, NULL);
    lv_display_add_event_cb(disp, ui_inv_perf_cb, LV_EVENT_INVALIDATE_AREA, NULL);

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
