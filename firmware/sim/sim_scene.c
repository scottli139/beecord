// 宿主仿真场景装配实现（sim_scene.c）。
// 场景与 prototype/desktop-2.16.html 的 applyScene 一一对应；文件/时间/进度为
// 排版 mock（与原型一致），状态语义走真实固件页面与假后端。
#include "sim_scene.h"

#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "desk_appearance.h"
#ifdef BEECORD_HAS_HANOI
#include "desk_hanoi.h"
#endif
#ifdef BEECORD_HAS_METRONOME
#include "desk_metronome.h"
#include "metronome_runtime.h"
#include "sys/beep.h"
#include "sys/beep_play.h"
#endif
#include "desk_overlay.h"
#include "desk_theme.h"
#include "desk_rec.h"
#ifdef BEECORD_HAS_MED
#include "desk_med.h"
#include "desk_widgets.h"
#include "screen_pwr.h"
#include "sys/rtc.h"
#include "med_model.h"
#endif
#include "desk_shell.h"
#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#include "desk_settings.h"
#endif
#include "sim_backend.h"
#include "ui_toast.h"

// 原型 rec 场景：12:47（767s）+ 标记 03:12（192s）
#define SCENE_REC_ELAPSED_MS 767000u
static const uint32_t s_scene_marks[] = { 192000u };

// ---------- 桌面 ----------

static void scene_home(void)
{
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_unset(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->time_set_valid = false;
    sim_backend_commit();
    sim_backend_invalidate_rtc(); // RTC 无效：时钟服务报未对时
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_recording(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_h1_paused(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_PAUSED, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_h1_all_synced(void)
{
    device_snapshot_t *s = sim_backend_edit();
    for (uint32_t i = 0; i < s->file_count; i++) {
        s->files[i].synced = true;
    }
    s->pending_count = 0u;
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_low(void)
{
    // 低电 12%：经 PWR 消息路径写入（与实机 power_axp 同一入口）
    sim_backend_set_power(12, false);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_charging(void)
{
    sim_backend_set_power(79, true);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_no_card(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_UNAVAILABLE);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_home_recovered(void)
{
    desk_shell_navigate(DESK_PAGE_HOME);
    ui_toast_show("已恢复未保存录音", true); // 断电恢复重要提示（ux-device §7 同级）
}

// ---------- 录音会话 ----------

static void enter_rec_page(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    desk_rec_show(true);
}

static void scene_rec(void)
{
    enter_rec_page();
}

static void scene_rec_paused(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_PAUSED, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    desk_rec_show(true);
}

static void scene_rec_stop(void)
{
    enter_rec_page();
    desk_overlay_show_stop(SCENE_REC_ELAPSED_MS);
}

static void scene_rec_error(void)
{
    // 写卡失败：会话页转异常态 + 确认浮层；存储进入错误态
    sim_backend_set_rec(BUZZ_REC_STATE_IDLE, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    sim_backend_set_storage(DEVICE_STORAGE_ERROR);
    desk_rec_show(true);
    desk_rec_on_rec_event(BUZZ_REC_EVT_ERROR);
}

// ---------- 录音列表 ----------

static void scene_list(void)
{
    desk_shell_navigate(DESK_PAGE_LIST);
}

static void scene_list_empty(void)
{
    sim_backend_clear_files();
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_LIST);
}

static void scene_list_long(void)
{
    // 32 字符 ID 上限（协议 §5.2）内的最长名；截断防御见 desk_list LONG_DOT
    device_snapshot_t *s = sim_backend_edit();
    snprintf(s->files[0].id, sizeof(s->files[0].id),
             "REC_20261208_143208_PRODUCT.OGG");
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_LIST);
}

static void scene_list_no_card(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_UNAVAILABLE);
    desk_shell_navigate(DESK_PAGE_LIST);
}

// ---------- 同步 ----------

static void sync_base(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->time_set_valid = false; // 原型：未连接时同步页显"本次未对时"
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_SYNC);
}

static void scene_sync_off(void)
{
    sync_base();
}

static void scene_sync_window(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->ble_state = BUZZ_BLE_STATE_DISCOVERABLE;
    s->ble_window_remaining_s = 60;
    sim_backend_commit();
    sync_base();
}

static void scene_sync_connected(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->ble_state = BUZZ_BLE_STATE_CONNECTED;
    s->ble_connected = true;
    s->ble_subscribed = true;
    sim_backend_commit(); // time_set_valid 基线已置（14:30）
    desk_shell_navigate(DESK_PAGE_SYNC);
}

static void scene_sync_download(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->ble_state = BUZZ_BLE_STATE_CONNECTED;
    s->ble_connected = true;
    s->ble_subscribed = true;
    s->transfer_state = DEVICE_TRANSFER_SENDING;
    snprintf(s->transfer_id, sizeof(s->transfer_id), "REC_20261208_141800_A000.OGG");
    s->total_chunks = 100;
    s->sent_chunks = 68; // 原型 68%
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_SYNC);
}

static void scene_sync_wait(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->ble_state = BUZZ_BLE_STATE_CONNECTED;
    s->ble_connected = true;
    s->ble_subscribed = true;
    s->transfer_state = DEVICE_TRANSFER_WAIT_END;
    snprintf(s->transfer_id, sizeof(s->transfer_id), "REC_20261208_141800_A000.OGG");
    s->total_chunks = 100;
    s->sent_chunks = 100;
    sim_backend_commit();
    desk_shell_navigate(DESK_PAGE_SYNC);
}

static void scene_sync_error(void)
{
    device_snapshot_t *s = sim_backend_edit();
    s->ble_state = BUZZ_BLE_STATE_ERROR;
    sim_backend_commit();
    sync_base();
}

// ---------- 设置与系统 ----------

static void scene_settings(void)
{
    desk_shell_navigate(DESK_PAGE_SETTINGS);
}

static void scene_about(void)
{
    desk_shell_navigate(DESK_PAGE_ABOUT);
}

static void scene_settings_no_card(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_UNAVAILABLE);
    desk_shell_navigate(DESK_PAGE_SETTINGS);
}

// ---------- 外观主题 P3 ----------

static void scene_appearance(void)
{
    desk_shell_navigate(DESK_PAGE_APPEARANCE);
}

static void scene_appearance_save_failed(void)
{
    desk_shell_navigate(DESK_PAGE_APPEARANCE);
    sim_backend_set_theme_save_fail(true);
    // 点当前选中卡片：运行态不变，触发保存失败提示（对齐原型 appearance-save-failed）
    desk_appearance_debug_click(desk_theme_current() == DESK_THEME_GRAPHITE ? 1u : 0u);
}

static void scene_storage_format_confirm(void)
{
    desk_shell_navigate(DESK_PAGE_SETTINGS);
    desk_overlay_show_manual_format();
}

static void scene_storage_format_busy(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, NULL, 0);
    desk_shell_navigate(DESK_PAGE_SETTINGS);
    ui_toast_show("录音或同步中，暂不可格式化", true);
}

static void scene_format_confirm(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_FORMAT_CANDIDATE);
    desk_shell_navigate(DESK_PAGE_HOME);
    // 未识别卡确认层由模型泵自动弹出（与实机一致）
}

static void scene_formatting(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_FORMATTING);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_format_failed(void)
{
    sim_backend_set_storage(DEVICE_STORAGE_FORMAT_FAILED);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_power_warning(void)
{
    desk_shell_navigate(DESK_PAGE_HOME);
    desk_overlay_show_power();
}

static void scene_ota_receive(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_RECEIVING, 1119222);
}

static void scene_ota_verify(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_VERIFYING, 1804656);
}

static void scene_ota_ready(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_READY, 1804656);
}

static void scene_ota_pending(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_PENDING_VERIFY, 1804656);
}

static void scene_ota_rollback(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_ROLLED_BACK, 0);
}


// ---------- 吃药打卡 W1 场景（27 个，对应 prototype/desktop-2.16.html §6.1） ----------
#ifdef BEECORD_HAS_MED

static uint32_t med_epoch_s(int hour, int minute)
{
    const rtc_datetime_t dt = {
        .year = 2026, .month = 12, .day = 8, .hour = (uint8_t)hour,
        .minute = (uint8_t)minute, .second = 0,
    };
    return (uint32_t)(rtc_datetime_to_epoch(&dt) - 480LL * 60LL);
}

static med_snapshot_slot_t *med_slot_init(med_snapshot_t *m, uint8_t i, const char *label,
                                          const char *time, uint8_t days_mask, bool enabled)
{
    med_snapshot_slot_t *sl = &m->slots[i];
    memset(sl, 0, sizeof(*sl));
    snprintf(sl->label, sizeof(sl->label), "%s", label);
    snprintf(sl->local_time, sizeof(sl->local_time), "%s", time);
    sl->days_mask = days_mask;
    sl->enabled = enabled ? 1u : 0u;
    sl->active_today = enabled ? 1u : 0u;
    sl->snooze_at_min = MED_SNAPSHOT_SNOOZE_NONE;
    sl->agg = MED_AGG_UPCOMING;
    sl->flags = enabled ? 0u : MED_SNAP_SLOT_DISABLED;
    return sl;
}

static void med_item_init(med_snapshot_slot_t *sl, uint8_t j, const char *name,
                          const char *dose, uint8_t status, uint32_t updated_s,
                          bool auto_flag)
{
    med_snapshot_item_t *it = &sl->items[j];
    memset(it, 0, sizeof(*it));
    snprintf(it->name, sizeof(it->name), "%s", name);
    snprintf(it->dose, sizeof(it->dose), "%s", dose);
    it->status = status;
    it->updated_at_s = updated_s;
    it->flags = auto_flag ? MED_SNAP_ITEM_AUTO : 0u;
    if (j + 1u > sl->item_count) {
        sl->item_count = (uint8_t)(j + 1u);
    }
}

// 原型 freshMed()：4 个时段（早餐后 2 项、午餐后 1 项、晚餐后 1 项、睡前 1 项停用）
static med_snapshot_t *med_scene_base(void)
{
    med_snapshot_t *m = sim_backend_med_edit();
    memset(m, 0, sizeof(*m));
    m->store_epoch = 1u;
    m->plan_version = 3u;
    snprintf(m->plan_digest, sizeof(m->plan_digest), "e3aaa135");
    m->has_plan = 1u;
    m->slot_count = 4u;
    m->time_valid = 1u;
    m->time_suspect = 0u;
    snprintf(m->local_date, sizeof(m->local_date), "2026-12-08");
    snprintf(m->local_time, sizeof(m->local_time), "14:32");
    m->weekday = 1u; // 周二（0=周一）
    m->utc_offset_min = 480;
    m->prompt_slot = -1;
    m->buffered_count = 0u;
    m->today_count = 0u;

    med_snapshot_slot_t *s0 = med_slot_init(m, 0, "早餐后", "08:00", 127, true);
    med_item_init(s0, 0, "维生素 D3", "1 粒", MED_SNAPSHOT_STATUS_NONE, 0, false);
    med_item_init(s0, 1, "鱼油", "1 粒", MED_SNAPSHOT_STATUS_NONE, 0, false);
    s0->agg = MED_AGG_PENDING;

    med_snapshot_slot_t *s1 = med_slot_init(m, 1, "午餐后", "12:30", 31, true);
    med_item_init(s1, 0, "维生素 B12", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    s1->agg = MED_AGG_UPCOMING;

    med_snapshot_slot_t *s2 = med_slot_init(m, 2, "晚餐后", "18:30", 127, true);
    med_item_init(s2, 0, "钙片", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    s2->agg = MED_AGG_UPCOMING;

    med_snapshot_slot_t *s3 = med_slot_init(m, 3, "睡前", "23:40", 127, false);
    med_item_init(s3, 0, "镁", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    return m;
}

static void med_scene_finish(med_snapshot_t *m)
{
    (void)m;
    sim_backend_med_commit();
}

static void med_scene_slot_taken(med_snapshot_slot_t *sl, uint8_t agg, int hour, int minute,
                                 bool auto_flag)
{
    const uint32_t ts = med_epoch_s(hour, minute);
    for (uint8_t i = 0; i < sl->item_count; i++) {
        sl->items[i].status = agg == MED_AGG_MISSED ? MED_STATUS_MISSED
                              : agg == MED_AGG_SKIPPED ? MED_STATUS_SKIPPED
                                                       : MED_STATUS_TAKEN;
        sl->items[i].updated_at_s = ts;
        sl->items[i].flags = auto_flag ? MED_SNAP_ITEM_AUTO : 0u;
    }
    sl->final_count = sl->item_count;
    sl->agg = agg;
}

static void scene_widgets_med(void)
{
    med_scene_finish(med_scene_base());
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_due(void)
{
    med_scene_finish(med_scene_base());
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_partial(void)
{
    med_snapshot_t *m = med_scene_base();
    med_snapshot_slot_t *s0 = &m->slots[0];
    s0->items[0].status = MED_STATUS_TAKEN;
    s0->items[0].updated_at_s = med_epoch_s(8, 5);
    s0->final_count = 1u;
    s0->agg = MED_AGG_PARTIAL;
    m->pending_sync_count = 1u;
    m->today_count = 1u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_missed(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_MISSED, 9, 5, true);
    med_scene_slot_taken(&m->slots[1], MED_AGG_TAKEN, 12, 40, false);
    med_scene_slot_taken(&m->slots[2], MED_AGG_TAKEN, 18, 35, false);
    m->today_count = 3u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_done(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    med_scene_slot_taken(&m->slots[1], MED_AGG_TAKEN, 12, 40, false);
    med_scene_slot_taken(&m->slots[2], MED_AGG_TAKEN, 18, 35, false);
    m->today_count = 4u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_6slots(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    med_scene_slot_taken(&m->slots[1], MED_AGG_SKIPPED, 12, 40, false);
    med_slot_init(m, 3, "睡前", "21:00", 127, true);
    med_item_init(&m->slots[3], 0, "镁", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    med_slot_init(m, 4, "睡前", "22:00", 127, true);
    med_item_init(&m->slots[4], 0, "镁", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    med_slot_init(m, 5, "睡前", "23:40", 127, true);
    med_item_init(&m->slots[5], 0, "镁", "1 片", MED_SNAPSHOT_STATUS_NONE, 0, false);
    m->slot_count = 6u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wcard_med_paused_time(void)
{
    med_scene_finish(med_scene_base());
    sim_backend_set_med_time(false, false);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wlist_sim_3cards(void)
{
    // [W1, mock0(同步), 汉诺塔] 共 3 卡，验证第 3 卡（娱乐卡）露出与滚动点击
    med_scene_finish(med_scene_base());
    desk_widgets_sim_set_mock_tools(1u);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_wlist_sim_4cards(void)
{
    // [W1, mock0(同步), mock1(存储), 汉诺塔] 共 4 卡，验证滚动到底与第 4 卡点击
    med_scene_finish(med_scene_base());
    desk_widgets_sim_set_mock_tools(2u);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_med_today(void)
{
    med_scene_finish(med_scene_base());
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_multi_item(void)
{
    med_snapshot_t *m = med_scene_base();
    med_snapshot_slot_t *s0 = &m->slots[0];
    s0->items[0].status = MED_STATUS_TAKEN;
    s0->items[0].updated_at_s = med_epoch_s(8, 5);
    s0->final_count = 1u;
    s0->agg = MED_AGG_PARTIAL;
    m->pending_sync_count = 1u;
    m->today_count = 1u;
    med_scene_finish(m);
    desk_med_debug_view(DESK_MED_VIEW_ITEMS, 0, 0, 0);
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_snoozed(void)
{
    med_snapshot_t *m = med_scene_base();
    m->slots[0].snoozed = 1u;
    m->slots[0].prompt_count = 2u;
    m->slots[0].snooze_at_min = 8u * 60u + 10u;
    m->slots[0].agg = MED_AGG_SNOOZED;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_snooze_limit(void)
{
    med_snapshot_t *m = med_scene_base();
    m->slots[0].snoozed = 1u;
    m->slots[0].prompt_count = 4u;
    m->slots[0].snooze_at_min = 8u * 60u + 10u;
    m->slots[0].agg = MED_AGG_SNOOZED;
    m->slots[0].flags |= MED_SNAP_SLOT_SNOOZE_LIMIT;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_reprompt(void)
{
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 3u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_med_missed(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_MISSED, 9, 0, true);
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_backfill(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_MISSED, 9, 0, true);
    med_scene_finish(m);
    desk_med_debug_view(DESK_MED_VIEW_AMEND, 0, 0, 1);
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_amend(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    m->pending_sync_count = 2u;
    med_scene_finish(m);
    desk_med_debug_view(DESK_MED_VIEW_AMEND, 0, 0, 0);
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_reminder_idle(void)
{
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_med_reminder_recording(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    med_snapshot_t *m = med_scene_base();
    m->recording = 1u;
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_rec_show(true);
}

static void scene_med_reminder_paused(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_PAUSED, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    med_snapshot_t *m = med_scene_base();
    m->recording = 1u;
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_rec_show(true);
}

static void scene_med_reminder_blocked(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, s_scene_marks, 1);
    med_snapshot_t *m = med_scene_base();
    m->recording = 1u;
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_rec_show(true);
    desk_overlay_show_stop(SCENE_REC_ELAPSED_MS);
}

static void scene_med_reminder_blocked_power(void)
{
    sim_backend_set_power(9, false);
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_HOME);
    desk_overlay_show_power();
}

static void scene_med_reminder_screen_off(void)
{
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_HOME);
    screen_pwr_set_on(false);
}

static void scene_med_multi_due(void)
{
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->prompt_extra_count = 1u;
    m->slots[0].prompt_count = 1u;
    m->slots[1].agg = MED_AGG_PENDING;
    m->slots[1].active_today = 1u;
    med_scene_finish(m);
    desk_shell_navigate(DESK_PAGE_HOME);
}

static void scene_med_midnight(void)
{
    med_snapshot_t *m = med_scene_base();
    med_snapshot_slot_t *s = &m->slots[3];
    s->enabled = 1u;
    s->active_today = 1u;
    s->flags = MED_SNAP_SLOT_CROSS_DAY;
    snprintf(s->date_label, sizeof(s->date_label), "12-07");
    s->agg = MED_AGG_PENDING;
    s->prompt_count = 2u;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_unset(void)
{
    med_snapshot_t *m = med_scene_base();
    m->time_valid = 0u;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_time_suspect(void)
{
    med_snapshot_t *m = med_scene_base();
    m->time_suspect = 1u;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_empty(void)
{
    med_snapshot_t *m = sim_backend_med_edit();
    memset(m, 0, sizeof(*m));
    m->store_epoch = 1u;
    m->has_plan = 0u;
    m->time_valid = 1u;
    snprintf(m->local_date, sizeof(m->local_date), "2026-12-08");
    snprintf(m->local_time, sizeof(m->local_time), "14:32");
    m->weekday = 1u;
    m->utc_offset_min = 480;
    m->prompt_slot = -1;
    snprintf(m->plan_digest, sizeof(m->plan_digest), "00000000");
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_no_schedule(void)
{
    med_snapshot_t *m = med_scene_base();
    for (uint8_t i = 0; i < m->slot_count; i++) {
        m->slots[i].days_mask &= (uint8_t)~0x02u; // 去掉周二
        m->slots[i].active_today = 0u;
        m->slots[i].agg = MED_AGG_UPCOMING;
    }
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_disabled_slot(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    med_scene_slot_taken(&m->slots[3], MED_AGG_TAKEN, 7, 10, false);
    m->slots[3].active_today = 0u;
    m->pending_sync_count = 2u;
    med_scene_finish(m);
    desk_med_debug_view(DESK_MED_VIEW_MAIN, 3, 0, 0);
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_plan_updated(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    m->flags |= MED_SNAP_FLAG_PLAN_UPDATED;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_disconnected(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    m->pending_sync_count = 2u;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_unsaved(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    m->recording = 1u;
    m->unsaved_count = 2u;
    m->pending_sync_count = 2u;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_synced(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    med_scene_slot_taken(&m->slots[1], MED_AGG_SKIPPED, 12, 40, false);
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

static void scene_med_time_changed(void)
{
    med_snapshot_t *m = med_scene_base();
    med_scene_slot_taken(&m->slots[0], MED_AGG_TAKEN, 8, 5, false);
    med_scene_slot_taken(&m->slots[1], MED_AGG_MISSED, 13, 35, true);
    m->flags |= MED_SNAP_FLAG_TIME_CHANGED;
    med_scene_finish(m);
    desk_med_debug_reset();
    desk_shell_navigate(DESK_PAGE_MED);
}

#endif // BEECORD_HAS_MED

// ---------- 场景表（run_ms：电平历史 28 轮询=5600ms→6000；脉冲相位 1200 整倍数） ----------

#ifdef BEECORD_HAS_HANOI
static void scene_widgets_hanoi(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_hanoi_sim_preset(4u, 0u);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_widgets_hanoi_progress(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_hanoi_sim_preset(4u, 12u);
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_hanoi(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 0u);
}

static void scene_hanoi_selected(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 1u);
    desk_hanoi_sim_set_ui(0, 0u, false);
}

static void scene_hanoi_invalid(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 3u);
    desk_hanoi_sim_set_ui(0, 1u, false);
}

static void scene_hanoi_mid(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(5u, 12u);
}

static void scene_hanoi_six(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(6u, 0u);
    desk_hanoi_sim_set_ui(0, 0u, false);
}

static void scene_hanoi_won(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 15u);
}

static void scene_hanoi_won_normal(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset_near_win(false);
    desk_hanoi_sim_tap_peg(1u);
    desk_hanoi_sim_tap_peg(2u);
    desk_hanoi_apply_theme();
    desk_hanoi_sim_set_ui(-1, 0u, false);
}

static void scene_hanoi_near_win(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset_near_win(true);
}

static void scene_hanoi_screen_off(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 6u);
    (void)screen_pwr_set_on(false);
}

static void scene_hanoi_recording(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, 252000u, s_scene_marks, 1);
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 5u);
}

static void scene_hanoi_med_reminder(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, 252000u, s_scene_marks, 1);
#ifdef BEECORD_HAS_MED
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    m->recording = 1u;
    med_scene_finish(m);
#endif
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 7u);
    desk_hanoi_sim_set_ui(0, 0u, false);
}

static void scene_hanoi_power_overlay(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 5u);
    desk_hanoi_sim_set_ui(2, 0u, false);
    desk_overlay_show_power();
}

static void scene_hanoi_restart_confirm(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 5u);
    desk_hanoi_sim_reset_action();
}

static void scene_hanoi_empty_notice(void)
{
    desk_shell_navigate(DESK_PAGE_HANOI);
    desk_hanoi_sim_preset(4u, 0u);
    desk_hanoi_sim_tap_peg(1u);
}
#endif


#ifdef BEECORD_HAS_METRONOME
static void metro_go_page(void)
{
    desk_shell_navigate(DESK_PAGE_METRONOME);
}

static void scene_metro(void)
{
    metro_go_page();
}

static void scene_metro_run_accent(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.0f, true);
}

static void scene_metro_run_beat(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 1.0f, true);
}

static void scene_metro_swing_mid(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.58f, true);
}

static void scene_metro_bpm_edit(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(137, 4, 1, 1);
}

static void scene_metro_bpm_min(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(40, 4, 1, 1);
}

static void scene_metro_bpm_max(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(208, 4, 1, 1);
}

static void scene_metro_meter_6(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(120, 6, 1, 1);
}

static void scene_metro_bell_off(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(120, 4, 0, 1);
}

static void scene_metro_beep_off(void)
{
    beep_set_enabled(false);
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.0f, true);
}

static void scene_metro_recording(void)
{
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, SCENE_REC_ELAPSED_MS, s_scene_marks, 1u);
    metro_go_page();
}

static void scene_metro_interrupted_rec(void)
{
    metro_go_page();
    desk_metronome_sim_set_params(128, 4, 1, 1);
    desk_metronome_sim_set_running(true, 0.0f, false);
    sim_backend_set_rec(BUZZ_REC_STATE_RECORDING, 10000u, NULL, 0u);
    (void)buzz_recorder_stop();
    metronome_app_sim_pump((uint64_t)lv_tick_get() * 1000ULL);
    desk_metronome_render();
}

static void scene_metro_med_reminder(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.0f, false);
#ifdef BEECORD_HAS_MED
    med_snapshot_t *m = med_scene_base();
    m->prompt_active = 1u;
    m->prompt_slot = 0;
    m->slots[0].prompt_count = 1u;
    med_scene_finish(m);
#endif
    beep_play(BEEP_EVT_MEDICATION);
}

static void scene_metro_power_overlay(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.0f, false);
    desk_overlay_show_power();
}

static void scene_metro_screen_off(void)
{
    metro_go_page();
    desk_metronome_sim_set_running(true, 0.0f, false);
    (void)screen_pwr_set_on(false);
}

static void scene_metro_audio_error(void)
{
    metro_go_page();
    metronome_app_sim_inject_open_fail_once();
    desk_metronome_sim_set_running(true, 0.0f, false);
}

static void scene_widgets_metronome(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_shell_navigate(DESK_PAGE_WIDGETS);
}

static void scene_widgets_metronome_scrolled(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_shell_navigate(DESK_PAGE_WIDGETS);
    lv_obj_update_layout(desk_widgets_sim_list_obj());
    lv_obj_scroll_to_y(desk_widgets_sim_list_obj(), 100000, LV_ANIM_OFF);
    lv_obj_update_layout(desk_widgets_sim_list_obj());
}
#endif

#ifdef BEECORD_HAS_PWR_WIDGET
static void scene_pwr_widgets(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_pwr_sim_apply_scene("pwr-widgets");
}

static void scene_pwr_widgets_charging(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_pwr_sim_apply_scene("pwr-widgets-charging");
}

static void scene_pwr_widgets_usb_full(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_pwr_sim_apply_scene("pwr-widgets-usb-full");
}

static void scene_pwr_widgets_low(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_pwr_sim_apply_scene("pwr-widgets-low");
}

static void scene_pwr_widgets_incident(void)
{
#ifdef BEECORD_HAS_MED
    med_scene_finish(med_scene_base());
#endif
    desk_pwr_sim_apply_scene("pwr-widgets-incident");
}

static void scene_pwr_home(void)
{
    desk_pwr_sim_apply_scene("pwr-home");
}

static void scene_pwr_home_scrolled(void)
{
    desk_pwr_sim_apply_scene("pwr-home-scrolled");
}

static void scene_pwr_charging(void)
{
    desk_pwr_sim_apply_scene("pwr-charging");
}

static void scene_pwr_usb_full(void)
{
    desk_pwr_sim_apply_scene("pwr-usb-full");
}

static void scene_pwr_low(void)
{
    desk_pwr_sim_apply_scene("pwr-low");
}

static void scene_pwr_unknown(void)
{
    desk_pwr_sim_apply_scene("pwr-unknown");
}

static void scene_pwr_health_recovered(void)
{
    desk_pwr_sim_apply_scene("pwr-health-recovered");
}

static void scene_pwr_health_bus_recovered(void)
{
    desk_pwr_sim_apply_scene("pwr-health-bus-recovered");
}

static void scene_pwr_health_fail(void)
{
    desk_pwr_sim_apply_scene("pwr-health-fail");
}

static void scene_pwr_review_loss(void)
{
    desk_pwr_sim_apply_scene("pwr-review-loss");
}

static void scene_pwr_review_lowvolt(void)
{
    desk_pwr_sim_apply_scene("pwr-review-lowvolt");
}

static void scene_pwr_review_panic(void)
{
    desk_pwr_sim_apply_scene("pwr-review-panic");
}

static void scene_pwr_review_usb(void)
{
    desk_pwr_sim_apply_scene("pwr-review-usb");
}

static void scene_pwr_test_intro(void)
{
    desk_pwr_sim_apply_scene("pwr-test-intro");
}

static void scene_pwr_test_need_unplug(void)
{
    desk_pwr_sim_apply_scene("pwr-test-need-unplug");
}

static void scene_pwr_test_rec_block(void)
{
    desk_pwr_sim_apply_scene("pwr-test-rec-block");
}

static void scene_pwr_test_running(void)
{
    desk_pwr_sim_apply_scene("pwr-test-running");
}

static void scene_pwr_test_done(void)
{
    desk_pwr_sim_apply_scene("pwr-test-done");
}

static void scene_pwr_test_done_lit(void)
{
    desk_pwr_sim_apply_scene("pwr-test-done-lit");
}

static void scene_pwr_test_stop_med(void)
{
    desk_pwr_sim_apply_scene("pwr-test-stop-med");
}

static void scene_pwr_test_stop_usb(void)
{
    desk_pwr_sim_apply_scene("pwr-test-stop-usb");
}

static void scene_pwr_settings_entry(void)
{
    desk_pwr_sim_apply_scene("pwr-settings-entry");
    lv_obj_t *row = desk_settings_sim_diag_row_obj();
    lv_obj_t *list = row != NULL ? lv_obj_get_parent(row) : NULL;
    if (list != NULL) {
        lv_obj_update_layout(list);
        lv_obj_scroll_to_y(list, 100000, LV_ANIM_OFF);
        lv_obj_update_layout(list);
    }
}

static void scene_pwr_export_confirm(void)
{
    desk_pwr_sim_apply_scene("pwr-export-confirm");
}

static void scene_pwr_export_nocard(void)
{
    desk_pwr_sim_apply_scene("pwr-export-nocard");
}

static void scene_pwr_export_rec(void)
{
    desk_pwr_sim_apply_scene("pwr-export-rec");
}

static void scene_pwr_export_running(void)
{
    desk_pwr_sim_apply_scene("pwr-export-running");
}

static void scene_pwr_export_done(void)
{
    desk_pwr_sim_apply_scene("pwr-export-done");
}

static void scene_pwr_export_partial(void)
{
    desk_pwr_sim_apply_scene("pwr-export-partial");
}
#endif

static const sim_scene_t s_scenes[] = {
    { "home", 1200, scene_home },
    { "home-charging", 1200, scene_home_charging },
    { "home-unset", 1200, scene_home_unset },
    { "home-recording", 1200, scene_home_recording },
    { "home-h1-paused", 1200, scene_home_h1_paused },
    { "home-h1-all-synced", 1200, scene_home_h1_all_synced },
    { "home-low", 1200, scene_home_low },
    { "home-no-card", 1200, scene_home_no_card },
    { "home-recovered", 1200, scene_home_recovered },
    { "rec", 6000, scene_rec },
    { "rec-paused", 1200, scene_rec_paused },
    { "rec-stop", 6000, scene_rec_stop },
    { "rec-error", 1200, scene_rec_error },
    { "list", 1200, scene_list },
    { "list-empty", 1200, scene_list_empty },
    { "list-long", 1200, scene_list_long },
    { "list-no-card", 1200, scene_list_no_card },
    { "sync-off", 1200, scene_sync_off },
    { "sync-window", 1200, scene_sync_window },
    { "sync-connected", 1200, scene_sync_connected },
    { "sync-download", 1200, scene_sync_download },
    { "sync-wait", 1200, scene_sync_wait },
    { "sync-error", 1200, scene_sync_error },
    { "settings", 1200, scene_settings },
    { "about", 1200, scene_about },
    { "appearance", 1200, scene_appearance },
    { "appearance-save-failed", 1200, scene_appearance_save_failed },
    { "settings-no-card", 1200, scene_settings_no_card },
    { "storage-format-confirm", 1200, scene_storage_format_confirm },
    { "storage-format-busy", 1200, scene_storage_format_busy },
    { "format-confirm", 1200, scene_format_confirm },
    { "formatting", 600, scene_formatting },
    { "format-failed", 1200, scene_format_failed },
    { "power-warning", 800, scene_power_warning },
    { "ota-receive", 1200, scene_ota_receive },
    { "ota-verify", 1200, scene_ota_verify },
    { "ota-ready", 1200, scene_ota_ready },
    { "ota-pending", 1200, scene_ota_pending },
    { "ota-rollback", 1200, scene_ota_rollback },
#ifdef BEECORD_HAS_MED
    { "widgets-med", 1200, scene_widgets_med },
    { "wcard-med-due", 1200, scene_wcard_med_due },
    { "wcard-med-partial", 1200, scene_wcard_med_partial },
    { "wcard-med-missed", 1200, scene_wcard_med_missed },
    { "wcard-med-done", 1200, scene_wcard_med_done },
    { "wcard-med-6slots", 1200, scene_wcard_med_6slots },
    { "wcard-med-paused-time", 1200, scene_wcard_med_paused_time },
    { "wlist-sim-3cards", 1200, scene_wlist_sim_3cards },
    { "wlist-sim-4cards", 1200, scene_wlist_sim_4cards },
    { "med-today", 1200, scene_med_today },
    { "med-multi-item", 1200, scene_med_multi_item },
    { "med-snoozed", 1200, scene_med_snoozed },
    { "med-snooze-limit", 1200, scene_med_snooze_limit },
    { "med-reprompt", 1200, scene_med_reprompt },
    { "med-missed", 1200, scene_med_missed },
    { "med-backfill", 1200, scene_med_backfill },
    { "med-amend", 1200, scene_med_amend },
    { "med-reminder-idle", 1200, scene_med_reminder_idle },
    { "med-reminder-recording", 1200, scene_med_reminder_recording },
    { "med-reminder-paused", 1200, scene_med_reminder_paused },
    { "med-reminder-blocked", 1200, scene_med_reminder_blocked },
    { "med-reminder-blocked-power", 1200, scene_med_reminder_blocked_power },
    { "med-reminder-screen-off", 1200, scene_med_reminder_screen_off },
    { "med-multi-due", 1200, scene_med_multi_due },
    { "med-midnight", 1200, scene_med_midnight },
    { "med-unset", 1200, scene_med_unset },
    { "med-time-suspect", 1200, scene_med_time_suspect },
    { "med-empty", 1200, scene_med_empty },
    { "med-no-schedule", 1200, scene_med_no_schedule },
    { "med-disabled-slot", 1200, scene_med_disabled_slot },
    { "med-plan-updated", 1200, scene_med_plan_updated },
    { "med-disconnected", 1200, scene_med_disconnected },
    { "med-unsaved", 1200, scene_med_unsaved },
    { "med-synced", 1200, scene_med_synced },
    { "med-time-changed", 1200, scene_med_time_changed },
#endif
#ifdef BEECORD_HAS_HANOI
    { "widgets-hanoi", 1200, scene_widgets_hanoi },
    { "widgets-hanoi-progress", 1200, scene_widgets_hanoi_progress },
    { "hanoi", 1200, scene_hanoi },
    { "hanoi-selected", 1200, scene_hanoi_selected },
    { "hanoi-invalid", 1200, scene_hanoi_invalid },
    { "hanoi-mid", 1200, scene_hanoi_mid },
    { "hanoi-six", 1200, scene_hanoi_six },
    { "hanoi-won", 1200, scene_hanoi_won },
    { "hanoi-won-normal", 1200, scene_hanoi_won_normal },
    { "hanoi-near-win", 1200, scene_hanoi_near_win },
    { "hanoi-screen-off", 1200, scene_hanoi_screen_off },
    { "hanoi-recording", 1200, scene_hanoi_recording },
    { "hanoi-med-reminder", 1200, scene_hanoi_med_reminder },
    { "hanoi-power-overlay", 1200, scene_hanoi_power_overlay },
    { "hanoi-restart-confirm", 1200, scene_hanoi_restart_confirm },
    { "hanoi-empty-notice", 1200, scene_hanoi_empty_notice },
#endif
#ifdef BEECORD_HAS_METRONOME
    { "metro", 1200, scene_metro },
    { "metro-run-accent", 1200, scene_metro_run_accent },
    { "metro-run-beat", 1200, scene_metro_run_beat },
    { "metro-swing-mid", 1200, scene_metro_swing_mid },
    { "metro-bpm-edit", 1200, scene_metro_bpm_edit },
    { "metro-bpm-min", 1200, scene_metro_bpm_min },
    { "metro-bpm-max", 1200, scene_metro_bpm_max },
    { "metro-meter-6", 1200, scene_metro_meter_6 },
    { "metro-bell-off", 1200, scene_metro_bell_off },
    { "metro-beep-off", 1200, scene_metro_beep_off },
    { "metro-recording", 1200, scene_metro_recording },
    { "metro-interrupted-rec", 1200, scene_metro_interrupted_rec },
    { "metro-med-reminder", 1200, scene_metro_med_reminder },
    { "metro-power-overlay", 1200, scene_metro_power_overlay },
    { "metro-screen-off", 1200, scene_metro_screen_off },
    { "metro-audio-error", 1200, scene_metro_audio_error },
    { "widgets-metronome", 1200, scene_widgets_metronome },
    { "widgets-metronome-scrolled", 1200, scene_widgets_metronome_scrolled },
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    { "pwr-widgets", 1200, scene_pwr_widgets },
    { "pwr-widgets-charging", 1200, scene_pwr_widgets_charging },
    { "pwr-widgets-usb-full", 1200, scene_pwr_widgets_usb_full },
    { "pwr-widgets-low", 1200, scene_pwr_widgets_low },
    { "pwr-widgets-incident", 1200, scene_pwr_widgets_incident },
    { "pwr-home", 1200, scene_pwr_home },
    { "pwr-home-scrolled", 1200, scene_pwr_home_scrolled },
    { "pwr-charging", 1200, scene_pwr_charging },
    { "pwr-usb-full", 1200, scene_pwr_usb_full },
    { "pwr-low", 1200, scene_pwr_low },
    { "pwr-unknown", 1200, scene_pwr_unknown },
    { "pwr-health-recovered", 1200, scene_pwr_health_recovered },
    { "pwr-health-bus-recovered", 1200, scene_pwr_health_bus_recovered },
    { "pwr-health-fail", 1200, scene_pwr_health_fail },
    { "pwr-review-loss", 1200, scene_pwr_review_loss },
    { "pwr-review-lowvolt", 1200, scene_pwr_review_lowvolt },
    { "pwr-review-panic", 1200, scene_pwr_review_panic },
    { "pwr-review-usb", 1200, scene_pwr_review_usb },
    { "pwr-test-intro", 1200, scene_pwr_test_intro },
    { "pwr-test-need-unplug", 1200, scene_pwr_test_need_unplug },
    { "pwr-test-rec-block", 1200, scene_pwr_test_rec_block },
    { "pwr-test-running", 1200, scene_pwr_test_running },
    { "pwr-test-done", 1200, scene_pwr_test_done },
    { "pwr-test-done-lit", 1200, scene_pwr_test_done_lit },
    { "pwr-test-stop-med", 1200, scene_pwr_test_stop_med },
    { "pwr-test-stop-usb", 1200, scene_pwr_test_stop_usb },
    { "pwr-settings-entry", 1200, scene_pwr_settings_entry },
    { "pwr-export-confirm", 1200, scene_pwr_export_confirm },
    { "pwr-export-nocard", 1200, scene_pwr_export_nocard },
    { "pwr-export-rec", 1200, scene_pwr_export_rec },
    { "pwr-export-running", 1200, scene_pwr_export_running },
    { "pwr-export-done", 1200, scene_pwr_export_done },
    { "pwr-export-partial", 1200, scene_pwr_export_partial },
#endif
};

uint32_t sim_scene_count(void)
{
    return (uint32_t)(sizeof(s_scenes) / sizeof(s_scenes[0]));
}

const sim_scene_t *sim_scene_at(uint32_t index)
{
    return index < sim_scene_count() ? &s_scenes[index] : NULL;
}

const sim_scene_t *sim_scene_find(const char *name)
{
    for (uint32_t i = 0; i < sim_scene_count(); i++) {
        if (strcmp(s_scenes[i].name, name) == 0) {
            return &s_scenes[i];
        }
    }
    return NULL;
}

#ifdef BEECORD_HAS_MED
void sim_med_trigger_reminder(bool on)
{
    if (on) {
        med_snapshot_t *m = med_scene_base();
        m->prompt_active = 1u;
        m->prompt_slot = 0;
        m->slots[0].prompt_count = 1u;
        med_scene_finish(m);
    } else {
        sim_backend_set_med_prompt(0, false);
    }
}
#endif

void sim_scene_apply(const sim_scene_t *scene)
{
    sim_backend_reset();
#ifdef BEECORD_HAS_MED
    desk_widgets_sim_set_mock_tools(0u);
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    desk_pwr_sim_reset_for_scene();
#endif
    scene->setup();
}
