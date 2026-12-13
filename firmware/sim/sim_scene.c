// 宿主仿真场景装配实现（sim_scene.c）。
// 场景与 prototype/desktop-2.16.html 的 applyScene 一一对应；文件/时间/进度为
// 排版 mock（与原型一致），状态语义走真实固件页面与假后端。
#include "sim_scene.h"

#include <stdio.h>
#include <string.h>

#include "desk_overlay.h"
#include "desk_rec.h"
#include "desk_shell.h"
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

// ---------- 场景表（run_ms：电平历史 28 轮询=5600ms→6000；脉冲相位 1200 整倍数） ----------

static const sim_scene_t s_scenes[] = {
    { "home", 1200, scene_home },
    { "home-charging", 1200, scene_home_charging },
    { "home-unset", 1200, scene_home_unset },
    { "home-recording", 1200, scene_home_recording },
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

void sim_scene_apply(const sim_scene_t *scene)
{
    sim_backend_reset();
    scene->setup();
}
