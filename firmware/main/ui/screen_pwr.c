// 熄屏管理器实现（screen_pwr.c，M5.1；2.16 面板低功耗扩展 2026-12-22）。
//
// 通用基础层（全板型）：纯黑覆盖层（AMOLED 黑像素不发光）+ 触摸 indev 停用，LVGL worker 保持运行。
// 低功耗扩展层（仅 2.16，board_display_low_power_supported=true）：
//   熄屏时用 dummy draw 切断 LVGL 到物理 SPI 面板的帧流（LVGL worker 与 msg_pump 照常运行），
//   再按模式让 CO5300 进 Deep Standby（模式 1）或 Display Off（模式 2）；唤醒先恢复面板命令，
//   隐藏黑层后再关 dummy draw 触发全屏重绘。任一步骤失败回滚并熔断退回纯黑层，保证亮屏可用。
#include "screen_pwr.h"

#include <stdatomic.h>
#include <stdio.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "lpm_policy.h"
#include "ota_overlay.h"
#include "theme.h"
#include "ui_task.h"
#include "ui_toast.h"
#ifdef BOARD_UI_FORM_DESK
#include "desktop/desk_overlay.h"
#endif
#ifdef BOARD_AUTO_ROTATION
#include "orient_service.h"
#endif
#ifdef BEECORD_HAS_METRONOME
#include "metronome_runtime.h"
#endif

static const char *TAG = "screen_pwr";

static lv_obj_t *s_black;    // 熄屏黑层（z60：最后创建，位于指示点之上）
static lv_indev_t *s_indev;
static volatile bool s_off;
static volatile bool s_lvgl_off_paused;
static volatile bool s_lpm_lvgl_pause_allowed;
static SemaphoreHandle_t s_lvgl_gate;
static uint32_t s_lvgl_pause_cnt;
static uint32_t s_lvgl_resume_cnt;
static uint32_t s_lvgl_pause_skip_cnt;
static uint32_t s_lvgl_kick_cnt;
static int64_t s_lvgl_resume_ts_us;
static bool s_lvgl_resume_pending;
static uint32_t s_lvgl_last_wake_us;
static uint32_t s_lvgl_pump_tail_calls;
static uint32_t s_lvgl_early_allow_off_cnt;
static uint32_t s_lvgl_gate_timeout_cnt;

#define LVLP_TRACE_CAP 32u
typedef struct {
    uint32_t seq;
    uint32_t t_ms;
    uint32_t aux;
    uint8_t type;
} lvlp_trace_entry_t;
static lvlp_trace_entry_t s_lvlp_trace[LVLP_TRACE_CAP];
static uint32_t s_lvlp_trace_seq;

// seqlock 槽：按 resume 序号取模存最近 8 次唤醒的间隔，写方在 gate 内写值后发布序号，读方无需拿锁。
static volatile uint32_t s_wake_slot_key[8];
static volatile uint32_t s_wake_slot_us[8];

bool screen_pwr_get_wake_latency_us(uint32_t resume_seq, uint32_t *out_us)
{
    if (resume_seq == 0u || out_us == NULL) {
        return false;
    }
    const uint32_t slot = resume_seq % 8u;
    for (int attempt = 0; attempt < 3; attempt++) {
        const uint32_t k1 = s_wake_slot_key[slot];
        if (k1 != resume_seq) {
            return false;
        }
        const uint32_t us = s_wake_slot_us[slot];
        if (s_wake_slot_key[slot] == k1) {
            *out_us = us;
            return true;
        }
    }
    return false;
}

static void lvlp_trace_add(uint8_t type, uint32_t aux)
{
    const uint32_t n = __atomic_fetch_add(&s_lvlp_trace_seq, 1u, __ATOMIC_RELAXED);
    lvlp_trace_entry_t *e = &s_lvlp_trace[n % LVLP_TRACE_CAP];
    e->t_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    e->type = type;
    e->aux = aux;
    e->seq = n + 1u;
}

void screen_pwr_dump_lvgl_lp_trace(void)
{
    const uint32_t total = __atomic_load_n(&s_lvlp_trace_seq, __ATOMIC_RELAXED);
    const uint32_t start = total > LVLP_TRACE_CAP ? total - LVLP_TRACE_CAP : 0u;
    uint32_t prev_t = 0u;
    static const char *const names[] = {
        "?", "PAUSE", "RESUME", "ALLOW_0", "ALLOW_1", "ALLOW_0_KICK", "KICK_TIMEOUT", "ALLOW_SKIP",
    };
    for (uint32_t n = start; n < total; n++) {
        // 线性查找对应 seq（写并发下最多丢一条新事件，只读诊断可接受）
        bool found = false;
        lvlp_trace_entry_t e;
        for (uint32_t k = 0; k < LVLP_TRACE_CAP; k++) {
            if (s_lvlp_trace[k].seq == n + 1u) {
                e = s_lvlp_trace[k];
                found = true;
                break;
            }
        }
        if (!found) {
            continue;
        }
        const uint32_t dt = prev_t != 0u && e.t_ms >= prev_t ? e.t_ms - prev_t : 0u;
        printf("  seq=%lu t=%lums dt=%lums %-11s aux=%lu\n",
               (unsigned long)e.seq, (unsigned long)e.t_ms, (unsigned long)dt,
               (e.type < sizeof(names) / sizeof(names[0])) ? names[e.type] : "?",
               (unsigned long)e.aux);
        prev_t = e.t_ms;
    }
}
uint32_t screen_pwr_copy_lvgl_lp_trace(screen_lvgl_lp_trace_item_t *out, uint32_t max_items)
{
    if (out == NULL || max_items == 0u) {
        return 0u;
    }
    const uint32_t total = __atomic_load_n(&s_lvlp_trace_seq, __ATOMIC_RELAXED);
    const uint32_t start = total > LVLP_TRACE_CAP ? total - LVLP_TRACE_CAP : 0u;
    uint32_t n_out = 0u;
    for (uint32_t n = start; n < total && n_out < max_items; n++) {
        for (uint32_t k = 0; k < LVLP_TRACE_CAP; k++) {
            if (s_lvlp_trace[k].seq == n + 1u) {
                out[n_out].seq = s_lvlp_trace[k].seq;
                out[n_out].t_ms = s_lvlp_trace[k].t_ms;
                out[n_out].aux = s_lvlp_trace[k].aux;
                out[n_out].type = s_lvlp_trace[k].type;
                n_out++;
                break;
            }
        }
    }
    return n_out;
}

static bool s_lp_active;     // 当前熄屏是否已启用底层低功耗路径
static uint8_t s_lp_kind;    // 当前生效的低功耗类型（1=deep standby, 2=display off）
static bool s_lp_fused;      // 出错熔断：本启动内退回纯黑层
static uint8_t s_sleep_mode = 2u;
static uint32_t s_off_timeout_ms = UI_SCREEN_OFF_MS;
static atomic_uint s_keep_awake_holds = ATOMIC_VAR_INIT(0u);
static uint32_t s_hold_idle_base_ms; // 仅 off_monitor（LVGL 定时器上下文）读写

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
#ifdef BEECORD_HAS_METRONOME
    if (!on) {
        // 方案 A 手动/自动熄屏均先停节拍器（幂等，已在熄屏态调用也无副作用），
        // 在拿 LVGL 锁之前完成有界停流，避免熄屏黑层/低功耗面板切换与流任务相互等待。
        metronome_app_on_screen_turning_off();
    }
#endif
    board_display_lock(0);
    if (on == !s_off) {
        if (on) {
            lv_display_trigger_activity(lv_display_get_default());
        }
        board_display_unlock();
        if (on) {
            screen_pwr_kick_lvgl();
        }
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
#ifdef BOARD_AUTO_ROTATION
        // 已持 LVGL 锁：在恢复帧流/首帧渲染前按当前姿态同步 MADCTL 与触摸映射
        orient_service_on_screen_wake();
#endif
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
    if (on) {
        // s_off 已置 false 后再 kick，保证任何并发暂停者都能被 gate 互斥正确唤醒恢复
        screen_pwr_kick_lvgl();
    }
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

void screen_pwr_kick_lvgl(void)
{
    SemaphoreHandle_t gate = s_lvgl_gate;
    if (gate == NULL) {
        return;
    }
    if (xSemaphoreTake(gate, pdMS_TO_TICKS(20)) == pdTRUE) {
        s_lvgl_kick_cnt++;
        if (s_lvgl_off_paused && board_display_lvgl_resume_worker()) {
            s_lvgl_off_paused = false;
            s_lvgl_resume_cnt++;
            s_lvgl_resume_ts_us = esp_timer_get_time();
            s_lvgl_resume_pending = true;
            lvlp_trace_add(2u, s_lvgl_resume_cnt);
        }
        (void)xSemaphoreGive(gate);
        return;
    }
    s_lvgl_gate_timeout_cnt++;
    lvlp_trace_add(6u, s_lvgl_gate_timeout_cnt);
    // gate 超时兜底：直接 resume（适配器 resume 幂等），宁可多唤醒一次绝不丢唤醒
    (void)board_display_lvgl_resume_worker();
}

void screen_pwr_set_lvgl_pause_allowed(bool allow)
{
    if (!board_display_lvgl_pause_supported()) {
        allow = false;
    }
    const bool prev = s_lpm_lvgl_pause_allowed;
    s_lpm_lvgl_pause_allowed = allow;
    if (prev != allow) {
        lvlp_trace_add(allow ? 4u : 3u, (uint32_t)s_off);
        if (!allow && s_lvgl_off_paused) {
            lvlp_trace_add(5u, 1u);
            screen_pwr_kick_lvgl();
        }
    }
}

void screen_pwr_on_msg_pump_drained(void *msg_queue)
{
    s_lvgl_pump_tail_calls++;
    SemaphoreHandle_t gate = s_lvgl_gate;
    if (gate == NULL || !s_lpm_lvgl_pause_allowed || s_lvgl_off_paused || !s_off) {
        if (gate != NULL && !s_lpm_lvgl_pause_allowed && !s_lvgl_off_paused && s_off) {
            s_lvgl_early_allow_off_cnt++; // 屏幕仍熄、尚未暂停但允许位为 false 而跳过
        }
        return;
    }
    // 在拿 gate 前读取浮层状态（内部持 LVGL 锁），gate 内绝不拿 LVGL 锁，锁域严格不相交
    const bool ovly = screen_pwr_is_overlay_active();
    if (xSemaphoreTake(gate, 0) != pdTRUE) {
        return; // kicker 正在处理，本轮跳过
    }
    if (s_lvgl_resume_pending) {
        const uint32_t us = (uint32_t)(esp_timer_get_time() - s_lvgl_resume_ts_us);
        const uint32_t rseq = s_lvgl_resume_cnt;
        s_lvgl_last_wake_us = us;
        s_lvgl_resume_pending = false;
        const uint32_t slot = rseq % 8u;
        s_wake_slot_key[slot] = 0u;
        s_wake_slot_us[slot] = us;
        s_wake_slot_key[slot] = rseq;
    }
    const bool q_empty = msg_queue != NULL && uxQueueMessagesWaiting((QueueHandle_t)msg_queue) == 0u;
    if (lpm_policy_should_pause_lvgl(s_lpm_lvgl_pause_allowed, s_off, q_empty, ovly, s_lvgl_off_paused)) {
        if (board_display_lvgl_pause_from_worker()) {
            s_lvgl_off_paused = true;
            s_lvgl_pause_cnt++;
            lvlp_trace_add(1u, (uint32_t)s_lvgl_pause_cnt);
        } else {
            s_lvgl_pause_skip_cnt++;
        }
    } else {
        s_lvgl_pause_skip_cnt++;
    }
    (void)xSemaphoreGive(gate);
}

void screen_pwr_get_lvgl_lp_diag(screen_lvgl_lp_diag_t *out)
{
    if (out == NULL) {
        return;
    }
    SemaphoreHandle_t gate = s_lvgl_gate;
    const bool locked = (gate != NULL) && xSemaphoreTake(gate, pdMS_TO_TICKS(20)) == pdTRUE;
    out->allowed = s_lpm_lvgl_pause_allowed;
    out->paused = s_lvgl_off_paused;
    out->pauseCnt = s_lvgl_pause_cnt;
    out->resumeCnt = s_lvgl_resume_cnt;
    out->pauseSkipCnt = s_lvgl_pause_skip_cnt;
    out->kickCnt = s_lvgl_kick_cnt;
    out->lastWakeUs = s_lvgl_last_wake_us;
    out->pumpTailCalls = s_lvgl_pump_tail_calls;
    out->earlyAllowOffCnt = s_lvgl_early_allow_off_cnt;
    out->gateTimeoutCnt = s_lvgl_gate_timeout_cnt;
    if (locked) {
        (void)xSemaphoreGive(gate);
    }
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
    const uint32_t idle_now = lv_display_get_inactive_time(lv_display_get_default());
    const uint32_t holds = atomic_load_explicit(&s_keep_awake_holds, memory_order_relaxed);
    if (holds != 0u) {
        s_hold_idle_base_ms = idle_now;
        return;
    }
    if (s_off_timeout_ms == 0u) {
        s_hold_idle_base_ms = idle_now;
        return;
    }
    const uint32_t idle = idle_now >= s_hold_idle_base_ms ? idle_now - s_hold_idle_base_ms
                                                        : idle_now;
    if (idle >= s_off_timeout_ms) {
        screen_pwr_set_on(false);
    }
}

void screen_pwr_set_keep_awake_hold(uint32_t mask, bool hold)
{
    if (hold) {
        atomic_fetch_or_explicit(&s_keep_awake_holds, (unsigned int)mask,
                                 memory_order_relaxed);
    } else {
        atomic_fetch_and_explicit(&s_keep_awake_holds, (unsigned int)~mask,
                                  memory_order_relaxed);
    }
}

uint32_t screen_pwr_get_keep_awake_holds(void)
{
    return (uint32_t)atomic_load_explicit(&s_keep_awake_holds, memory_order_relaxed);
}

void screen_pwr_set_indev(lv_indev_t *indev)
{
    board_display_lock(0);
    s_indev = indev;
    if (s_indev != NULL && s_black != NULL) {
        lv_indev_enable(s_indev, !s_off);
    }
    board_display_unlock();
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
    if (s_lvgl_gate == NULL) {
        s_lvgl_gate = xSemaphoreCreateMutex();
    }

    lv_timer_create(off_monitor, 500, NULL);

    ESP_LOGI(TAG, "screen pwr manager up (off timeout %lu ms, low power supported=%d)",
             (unsigned long)s_off_timeout_ms, (int)board_display_low_power_supported());
    return ESP_OK;
}

void screen_pwr_set_timeout_ms(uint32_t ms)
{
    s_off_timeout_ms = ms;
}
