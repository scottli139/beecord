// 宿主仿真假后端实现（sim_backend.c）。
// 状态机语义镜像真实服务层：BLE 按需开关/窗口倒计时、设置循环、格式化状态机
// （复用真实 device_format_transition）、录音会话事件、传输进度；协议与文件
// 系统不参与（不复制业务协议到模拟器）。
#include "sim_backend.h"

#include <stdio.h>
#include <string.h>

#include "buzz_ble.h"
#include "buzz_cmds.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "lvgl.h"
#include "screen_pwr.h"
#include "ota/buzz_fw.h"
#include "sys/beep_play.h"
#include "sys/settings.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "ui_task.h"
#include "ui_toast.h"
#ifdef BOARD_UI_FORM_DESK
#include "desk_shell.h"
#endif
#ifdef BEECORD_HAS_MED
#include "med_service.h"
#endif
#ifdef BEECORD_HAS_METRONOME
#include "metronome_runtime.h"
#endif

static const char *TAG = "sim_backend";

#define SIM_STORAGE_TOTAL (16ull * 1024ull * 1024ull * 1024ull)
#define SIM_STORAGE_FREE_PCT 38u
#define SIM_BLE_WINDOW_S 60u
#define SIM_FORMAT_MS 1500u
#define SIM_TRANSFER_STEP_MS 240u
#define SIM_TRANSFER_CONFIRM_MS 900u

static device_snapshot_t s_snap;
static fw_update_t s_fw;
static bool s_frozen = true;
#ifdef BEECORD_HAS_MED
static med_snapshot_t s_med;
#endif

// ---------- 假 RTC ----------
static rtc_datetime_t s_rtc;
static bool s_rtc_valid;
static uint32_t s_rtc_tick; // 交互模式：基准 lv_tick

// ---------- 假录音机 ----------
typedef struct {
    buzz_rec_state_t state;
    uint32_t elapsed_ms; // 冻结值/基准值
    uint32_t base_tick;  // RECORDING 时有效
    uint32_t marks[64];
    uint32_t mark_count;
    uint32_t level_call; // level_peak 调用计数（确定性电平序列）
    int bitrate;
    char path[80];
    unsigned path_seq;
    buzz_rec_event_cb_t cb;
    void *cb_ctx;
} sim_rec_t;
static sim_rec_t s_rec;

// 确定性电平序列：前 2 个为填充（6000ms/28 轮询后挤出历史带），
// 后 28 个取自已确认原型 rec 场景的 28 根电平高度（% → 0..24 档）
static const uint8_t s_level_seq[30] = {
    14, 14, 5, 9, 15, 10, 18, 13, 7, 16, 21, 12, 6, 14, 19,
    11, 17, 9, 15, 22, 13, 7, 18, 12, 8, 16, 20, 11, 6, 14,
};

// ---------- 后台定时器 ----------
static lv_timer_t *s_clock_timer;    // 1s：BLE 窗口倒计时
static lv_timer_t *s_transfer_timer; // 240ms：传输进度动画
static uint32_t s_transfer_elapsed;
static bool s_format_fail;    // 仿真注入：下一次格式化以失败完成（回归失败路径）
static bool s_format_instant; // 仿真注入：格式化即时完成（FORMATTING 与终态同泵周期）
#ifdef BOARD_UI_FORM_DESK
// P3 外观主题的 settings 仿真：保存运行值/持久化值分离，支持写失败注入与预置持久态。
static uint8_t s_theme_setting = 1u;   // 运行值 1=暖瓷 2=石墨
static uint8_t s_theme_persisted = 1u; // 持久化值（写失败保持旧值）
static bool s_setting_save_ok = true;
static bool s_theme_save_fail;
#endif
static uint8_t s_auto_rotate_setting = 1u; // 自动旋转模拟持久运行值，默认开

// ---------- 基础 ----------

void sim_backend_set_frozen(bool frozen)
{
    s_frozen = frozen;
}

bool sim_backend_frozen(void)
{
    return s_frozen;
}

device_snapshot_t *sim_backend_edit(void)
{
    return &s_snap;
}

void sim_backend_commit(void)
{
    device_model_recount(&s_snap);
    device_model_publish(&s_snap);
}

#ifdef BEECORD_HAS_MED
void sim_backend_med_reset(void)
{
    memset(&s_med, 0, sizeof(s_med));
    s_med.prompt_slot = -1;
    s_med.store_epoch = 1u;
    s_med.time_valid = 1u;
    snprintf(s_med.plan_digest, sizeof(s_med.plan_digest), "00000000");
    s_med.local_date[0] = '\0';
    s_med.local_time[0] = '\0';
    sim_backend_med_commit();
}

med_snapshot_t *sim_backend_med_edit(void)
{
    return &s_med;
}

void sim_backend_med_commit(void)
{
    device_model_med_publish(&s_med);
}

void sim_backend_set_med_plan(bool has_plan, uint32_t plan_version)
{
    s_med.has_plan = has_plan ? 1u : 0u;
    s_med.plan_version = plan_version;
    sim_backend_med_commit();
}

void sim_backend_set_med_time(bool valid, bool suspect)
{
    s_med.time_valid = valid ? 1u : 0u;
    s_med.time_suspect = suspect ? 1u : 0u;
    sim_backend_med_commit();
}

void sim_backend_set_med_prompt(int slot_index, bool active)
{
    s_med.prompt_active = active ? 1u : 0u;
    s_med.prompt_slot = active ? (int8_t)slot_index : -1;
    s_med.alert_pending = 0u;
    sim_backend_med_commit();
}

void sim_backend_set_med_unsaved(uint32_t count)
{
    s_med.unsaved_count = count;
    sim_backend_med_commit();
}

static uint32_t sim_med_now_s(void)
{
    const int64_t local_s = rtc_datetime_to_epoch(&s_rtc);
    const int64_t utc_s = local_s - (int64_t)s_med.utc_offset_min * 60LL;
    return utc_s > 0 ? (uint32_t)utc_s : 1704067200u;
}

static bool sim_item_final(uint8_t st)
{
    return st == MED_STATUS_TAKEN || st == MED_STATUS_SKIPPED || st == MED_STATUS_MISSED;
}

static void sim_med_recompute_slot(med_snapshot_slot_t *slot)
{
    uint8_t final = 0;
    uint8_t missed = 0;
    uint8_t taken = 0;
    uint8_t skipped = 0;
    for (uint8_t i = 0; i < slot->item_count && i < MED_SNAPSHOT_ITEMS; i++) {
        const uint8_t st = slot->items[i].status;
        if (!sim_item_final(st)) {
            continue;
        }
        final++;
        if (st == MED_STATUS_MISSED) {
            missed++;
        } else if (st == MED_STATUS_TAKEN) {
            taken++;
        } else {
            skipped++;
        }
    }
    slot->final_count = final;
    if (slot->item_count == 0u) {
        slot->agg = MED_AGG_NONE;
    } else if (final == slot->item_count) {
        if (missed == final) {
            slot->agg = MED_AGG_MISSED;
        } else if (missed > 0u) {
            slot->agg = MED_AGG_MISSED_MIXED;
        } else if (taken == final) {
            slot->agg = MED_AGG_TAKEN;
        } else if (skipped == final) {
            slot->agg = MED_AGG_SKIPPED;
        } else {
            slot->agg = MED_AGG_PARTIAL;
        }
    } else if (final > 0u) {
        slot->agg = MED_AGG_PARTIAL;
    } else if (slot->snoozed != 0u) {
        slot->agg = MED_AGG_SNOOZED;
    } else if (slot->agg != MED_AGG_UPCOMING && slot->agg != MED_AGG_NONE) {
        slot->agg = MED_AGG_PENDING;
    }
}

int med_service_post_action(const med_action_t *action)
{
    if (action == NULL) {
        return -1;
    }
    const uint32_t now_s = sim_med_now_s();
    if ((action->flags & MED_ACTION_FLAG_IDS) != 0u) {
        for (uint8_t i = 0; i < s_med.removed_count && i < MED_SNAPSHOT_REMOVED_MAX; i++) {
            med_snapshot_removed_t *r = &s_med.removed[i];
            if (memcmp(r->slot_id, action->slot_id, MED_ID_BYTES) == 0 &&
                memcmp(r->item_id, action->item_id, MED_ID_BYTES) == 0) {
                if (action->kind == (uint8_t)MED_ACTION_TAKEN) {
                    r->status = MED_STATUS_TAKEN;
                    r->flags &= (uint8_t)~MED_SNAP_ITEM_AUTO;
                    r->updated_at_s = now_s;
                } else if (action->kind == (uint8_t)MED_ACTION_SKIPPED) {
                    r->status = MED_STATUS_SKIPPED;
                    r->flags &= (uint8_t)~MED_SNAP_ITEM_AUTO;
                    r->updated_at_s = now_s;
                }
                s_med.pending_sync_count += 1u;
                if (s_med.recording != 0u) {
                    s_med.unsaved_count += 1u;
                }
                sim_backend_med_commit();
                return 0;
            }
        }
        return -1;
    }
    if (action->slot_index >= s_med.slot_count || action->slot_index >= MED_SNAPSHOT_SLOTS) {
        return -1;
    }
    med_snapshot_slot_t *slot = &s_med.slots[action->slot_index];
    if (action->kind == (uint8_t)MED_ACTION_SNOOZE) {
        if ((slot->flags & (MED_SNAP_SLOT_SNOOZE_LIMIT | MED_SNAP_SLOT_SNOOZE_WINDOW)) != 0u) {
            return -1;
        }
        slot->snoozed = 1u;
        slot->agg = MED_AGG_SNOOZED;
        int hh = 0, mm = 0;
        if (sscanf(s_med.local_time, "%d:%d", &hh, &mm) == 2) {
            const unsigned total = (unsigned)((hh * 60 + mm + 10) % 1440);
            slot->snooze_at_min = (uint16_t)total;
        }
        if ((uint8_t)s_med.prompt_slot == action->slot_index) {
            s_med.prompt_active = 0u;
            s_med.prompt_slot = -1;
        }
        s_med.pending_sync_count += 1u;
        if (s_med.recording != 0u) {
            s_med.unsaved_count += 1u;
        }
        sim_backend_med_commit();
        return 0;
    }
    if (action->kind != (uint8_t)MED_ACTION_TAKEN &&
        action->kind != (uint8_t)MED_ACTION_SKIPPED) {
        return -1;
    }
    const uint8_t status = action->kind == (uint8_t)MED_ACTION_TAKEN ? MED_STATUS_TAKEN
                                                                      : MED_STATUS_SKIPPED;
    if (action->item_index == MED_ACTION_ITEM_ALL) {
        for (uint8_t i = 0; i < slot->item_count && i < MED_SNAPSHOT_ITEMS; i++) {
            if (sim_item_final(slot->items[i].status)) {
                continue;
            }
            slot->items[i].status = status;
            slot->items[i].flags &= (uint8_t)~MED_SNAP_ITEM_AUTO;
            slot->items[i].updated_at_s = now_s;
        }
    } else if (action->item_index < slot->item_count &&
               action->item_index < MED_SNAPSHOT_ITEMS) {
        slot->items[action->item_index].status = status;
        slot->items[action->item_index].flags &= (uint8_t)~MED_SNAP_ITEM_AUTO;
        slot->items[action->item_index].updated_at_s = now_s;
    } else {
        return -1;
    }
    slot->snoozed = 0u;
    slot->snooze_at_min = MED_SNAPSHOT_SNOOZE_NONE;
    sim_med_recompute_slot(slot);
    if (slot->final_count >= slot->item_count && slot->item_count > 0u) {
        if ((uint8_t)s_med.prompt_slot == action->slot_index) {
            s_med.prompt_active = 0u;
            s_med.prompt_slot = -1;
            s_med.prompt_extra_count = 0u;
        }
    }
    s_med.pending_sync_count += 1u;
    if (s_med.recording != 0u) {
        s_med.unsaved_count += 1u;
    }
    sim_backend_med_commit();
    return 0;
}

void med_service_clear_alert_pending(void)
{
    if (s_med.alert_pending != 0u) {
        s_med.alert_pending = 0u;
        sim_backend_med_commit();
    }
}
#endif

void sim_backend_notice(device_notice_t notice)
{
    s_snap.notice = notice;
    s_snap.notice_seq++;
    sim_backend_commit();
}

static uint32_t now_tick(void)
{
    return lv_tick_get();
}

// ---------- 假 RTC（sys/rtc.c 真实日历换算） ----------

void rtc_pcf_clock_snapshot(rtc_datetime_t *out, bool *valid)
{
    if (out == NULL || valid == NULL) {
        return;
    }
    if (!s_rtc_valid) {
        *valid = false;
        return;
    }
    *valid = true;
    *out = s_rtc;
    if (!s_frozen) {
        const uint32_t delta_s = (now_tick() - s_rtc_tick) / 1000u;
        if (delta_s > 0u) {
            const int64_t epoch = rtc_datetime_to_epoch(&s_rtc) + (int64_t)delta_s;
            rtc_datetime_t advanced;
            if (rtc_epoch_to_datetime(epoch, &advanced)) {
                *out = advanced;
            }
        }
    }
}

// ---------- 假录音机 ----------

static void rec_fire(buzz_rec_evt_t evt, const char *message, int32_t value)
{
    if (s_rec.cb != NULL) {
        s_rec.cb(evt, message, value, s_rec.cb_ctx);
    }
}

static bool s_sim_start_guard;

void buzz_recorder_set_start_guard(bool active)
{
    s_sim_start_guard = active;
}

bool buzz_recorder_start_guard_active(void)
{
    return s_sim_start_guard;
}

bool buzz_recorder_rec_busy_or_starting(void)
{
    return s_rec.state != BUZZ_REC_STATE_IDLE || s_sim_start_guard;
}

buzz_rec_state_t buzz_recorder_state(void)
{
    return s_rec.state;
}

uint32_t buzz_recorder_elapsed_ms(void)
{
    if (s_rec.state == BUZZ_REC_STATE_RECORDING && !s_frozen) {
        return s_rec.elapsed_ms + (now_tick() - s_rec.base_tick);
    }
    return s_rec.elapsed_ms;
}

uint8_t buzz_recorder_level(void)
{
    if (s_rec.state != BUZZ_REC_STATE_RECORDING) {
        return 0;
    }
    return s_level_seq[s_rec.level_call % 30u];
}

uint8_t buzz_recorder_level_peak(void)
{
    if (s_rec.state != BUZZ_REC_STATE_RECORDING) {
        return 0;
    }
    const uint8_t lvl = s_level_seq[s_rec.level_call % 30u];
    s_rec.level_call++;
    return lvl;
}

uint64_t buzz_recorder_bytes_written(void)
{
    return (uint64_t)buzz_recorder_elapsed_ms() * 11u / 2u; // 44kbps ≈ 5.5B/ms
}

uint32_t buzz_recorder_mark_count(void)
{
    return s_rec.mark_count;
}

uint32_t buzz_recorder_mark_ms(uint32_t idx)
{
    return idx < s_rec.mark_count ? s_rec.marks[idx] : 0u;
}

const char *buzz_recorder_current_path(void)
{
    return s_rec.path;
}

void buzz_recorder_meter_diag(uint32_t *last_rms, uint32_t *min_rms, uint32_t *max_rms)
{
    if (last_rms != NULL) {
        *last_rms = 0;
    }
    if (min_rms != NULL) {
        *min_rms = 0;
    }
    if (max_rms != NULL) {
        *max_rms = 0;
    }
}

void buzz_recorder_set_bitrate(int bitrate_bps)
{
    s_rec.bitrate = bitrate_bps;
}

int buzz_recorder_get_bitrate(void)
{
    return s_rec.bitrate;
}

void buzz_recorder_set_event_cb(buzz_rec_event_cb_t cb, void *ctx)
{
    s_rec.cb = cb;
    s_rec.cb_ctx = ctx;
}

esp_err_t buzz_recorder_start(buzz_rec_fmt_t fmt)
{
    if (s_rec.state != BUZZ_REC_STATE_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
#ifdef BEECORD_HAS_METRONOME
    buzz_recorder_set_start_guard(true);
    metronome_app_stop_sync_for_recording(300u);
#endif
    s_rec.state = BUZZ_REC_STATE_RECORDING;
    buzz_recorder_set_start_guard(false);
    s_rec.elapsed_ms = 0;
    s_rec.base_tick = now_tick();
    s_rec.mark_count = 0;
    s_rec.level_call = 0;
    s_rec.path_seq++;
    rtc_datetime_t dt;
    bool valid = false;
    rtc_pcf_clock_snapshot(&dt, &valid);
    if (valid) {
        snprintf(s_rec.path, sizeof(s_rec.path),
                 "/sdcard/REC_%04u%02u%02u_%02u%02u%02u_S%03u.OGG",
                 (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
                 (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second,
                 s_rec.path_seq % 1000u);
    } else {
        snprintf(s_rec.path, sizeof(s_rec.path), "/sdcard/REC_SIM_%03u.OGG",
                 s_rec.path_seq % 1000u);
    }
    ESP_LOGI(TAG, "rec start fmt=%d -> %s", (int)fmt, s_rec.path);
    rec_fire(BUZZ_REC_EVT_STARTED, s_rec.path, 0);
    return ESP_OK;
}

// 停止即落卡：新文件进入后端文件列表（等待 request_refresh 发布，镜像真实扫描）
static void rec_append_file(void)
{
    const char *base = strrchr(s_rec.path, '/');
    base = base != NULL ? base + 1 : s_rec.path;
    if (s_snap.file_count < DEVICE_MODEL_MAX_FILES) {
        memmove(&s_snap.files[1], &s_snap.files[0],
                s_snap.file_count * sizeof(s_snap.files[0]));
        device_file_t *f = &s_snap.files[0];
        memset(f, 0, sizeof(*f));
        snprintf(f->id, sizeof(f->id), "%s", base);
        f->size = (uint32_t)((uint64_t)s_rec.elapsed_ms * 11u / 2u);
        f->duration_ms = s_rec.elapsed_ms;
        f->synced = false;
        s_snap.file_count++;
        s_snap.total_count = s_snap.file_count;
    }
}

esp_err_t buzz_recorder_stop(void)
{
    if (s_rec.state == BUZZ_REC_STATE_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    s_rec.elapsed_ms = buzz_recorder_elapsed_ms();
    s_rec.state = BUZZ_REC_STATE_IDLE;
    rec_append_file();
    ESP_LOGI(TAG, "rec stop -> %s (%ums)", s_rec.path, (unsigned)s_rec.elapsed_ms);
#ifdef BEECORD_HAS_MED
    if (s_med.recording != 0u) {
        // 模拟停止录音：补写暂存（unsaved 归零）；若有未处理提醒置一次性 alert_pending
        s_med.recording = 0u;
        s_med.unsaved_count = 0u;
        if (s_med.prompt_active != 0u) {
            s_med.alert_pending = 1u;
        }
        sim_backend_med_commit();
    }
#endif
    rec_fire(BUZZ_REC_EVT_STOPPED, s_rec.path, 0);
    return ESP_OK;
}

esp_err_t buzz_recorder_pause(void)
{
    if (s_rec.state != BUZZ_REC_STATE_RECORDING) {
        return ESP_ERR_INVALID_STATE;
    }
    s_rec.elapsed_ms = buzz_recorder_elapsed_ms();
    s_rec.state = BUZZ_REC_STATE_PAUSED;
    rec_fire(BUZZ_REC_EVT_PAUSED, s_rec.path, 0);
    return ESP_OK;
}

esp_err_t buzz_recorder_resume(void)
{
    if (s_rec.state != BUZZ_REC_STATE_PAUSED) {
        return ESP_ERR_INVALID_STATE;
    }
    s_rec.state = BUZZ_REC_STATE_RECORDING;
    s_rec.base_tick = now_tick();
    rec_fire(BUZZ_REC_EVT_RESUMED, s_rec.path, 0);
    return ESP_OK;
}

esp_err_t buzz_recorder_mark(void)
{
    if (s_rec.state != BUZZ_REC_STATE_RECORDING) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_rec.mark_count >= 64u) {
        return ESP_ERR_NO_MEM;
    }
    s_rec.marks[s_rec.mark_count] = buzz_recorder_elapsed_ms();
    s_rec.mark_count++;
    rec_fire(BUZZ_REC_EVT_MARKED, s_rec.path, (int32_t)s_rec.mark_count);
    return ESP_OK;
}

// ---------- 假存储 ----------

bool buzz_sdcard_mounted(void)
{
    return s_snap.storage_state == DEVICE_STORAGE_MOUNTED;
}

esp_err_t buzz_sdcard_last_error(void)
{
    return s_snap.storage_state == DEVICE_STORAGE_FORMAT_CANDIDATE ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_vfs_fat_info(const char *base_path, uint64_t *total_bytes,
                           uint64_t *free_bytes)
{
    (void)base_path;
    if (!buzz_sdcard_mounted()) {
        return ESP_FAIL;
    }
    if (total_bytes != NULL) {
        *total_bytes = s_snap.storage_total;
    }
    if (free_bytes != NULL) {
        *free_bytes = s_snap.storage_free;
    }
    return ESP_OK;
}

// ---------- 假提示音 ----------

static bool s_beep_enabled = true;
static uint32_t s_beep_calls;

uint32_t sim_backend_beep_count(void)
{
    return s_beep_calls;
}

esp_err_t beep_play(beep_event_t evt)
{
    s_beep_calls++;
#ifdef BEECORD_HAS_METRONOME
    if (s_beep_enabled) {
        metronome_app_sim_beep_preempt(); // 实际发声的系统提示音先抢占节拍器（静音时不抢占）
    }
#endif
    ESP_LOGI(TAG, "beep evt=%d%s", (int)evt, s_beep_enabled ? "" : " (muted)");
    return ESP_OK;
}

esp_err_t beep_play_tone(uint16_t freq_hz, uint16_t dur_ms, int vol)
{
    s_beep_calls++;
#ifdef BEECORD_HAS_METRONOME
    if (s_beep_enabled) {
        metronome_app_sim_beep_preempt();
    }
#endif
    ESP_LOGI(TAG, "beep tone %uHz %ums vol=%d", freq_hz, dur_ms, vol);
    return ESP_OK;
}

void beep_set_enabled(bool enabled)
{
    s_beep_enabled = enabled;
}

bool beep_is_enabled(void)
{
    return s_beep_enabled;
}

// ---------- 假 BLE 身份 ----------

const char *buzz_ble_device_name(void)
{
    return "Beecord-2.16-SIM";
}

// ---------- 假本地命令服务（buzz_cmds） ----------

esp_err_t buzz_cmds_request_refresh(void)
{
    sim_backend_commit();
    return ESP_OK;
}

esp_err_t buzz_cmds_cycle_setting(buzz_local_setting_t setting)
{
    switch (setting) {
    case BUZZ_LOCAL_SETTING_SCREEN_OFF: {
        const uint8_t old = s_snap.screen_off_s;
        const uint8_t next = old == 10u ? 30u : old == 30u ? 60u : old == 60u ? 0u : 10u;
        s_snap.screen_off_s = next;
        screen_pwr_set_timeout_ms((uint32_t)next * 1000u);
        break;
    }
    case BUZZ_LOCAL_SETTING_QUALITY:
        s_snap.rec_quality = s_snap.rec_quality == 0u ? 1u : 0u;
        buzz_recorder_set_bitrate(s_snap.rec_quality == 1u ? 24000 : 0);
        break;
    case BUZZ_LOCAL_SETTING_BEEP:
        s_snap.beep_enabled = s_snap.beep_enabled == 0u ? 1u : 0u;
        beep_set_enabled(s_snap.beep_enabled != 0u);
        break;
    case BUZZ_LOCAL_SETTING_BLE_MODE:
        s_snap.ble_mode = s_snap.ble_mode == BUZZ_BLE_MODE_ON_DEMAND
                              ? BUZZ_BLE_MODE_ALWAYS_ON
                              : BUZZ_BLE_MODE_ON_DEMAND;
        // 常开：关闭/失败态立即启动射频（镜像 ble_policy_change_mode）
        if (s_snap.ble_mode == BUZZ_BLE_MODE_ALWAYS_ON &&
            (s_snap.ble_state == BUZZ_BLE_STATE_OFF ||
             s_snap.ble_state == BUZZ_BLE_STATE_ERROR)) {
            s_snap.ble_state = BUZZ_BLE_STATE_DISCOVERABLE;
            s_snap.ble_window_remaining_s = 0;
        }
        break;
    case BUZZ_LOCAL_SETTING_AUTO_ROTATE:
        s_auto_rotate_setting = s_auto_rotate_setting == 0u ? 1u : 0u;
        break;
    default:
        return ESP_ERR_INVALID_ARG;
    }
    sim_backend_commit();
    return ESP_OK;
}

esp_err_t buzz_cmds_set_ble(bool enabled)
{
    if (enabled) {
        if (s_snap.ble_state == BUZZ_BLE_STATE_OFF ||
            s_snap.ble_state == BUZZ_BLE_STATE_ERROR) {
            s_snap.ble_state = BUZZ_BLE_STATE_STARTING;
            sim_backend_commit();
            // 仿真不模拟协议栈启动耗时：立即进入可连接窗口
            s_snap.ble_state = BUZZ_BLE_STATE_DISCOVERABLE;
            s_snap.ble_window_remaining_s =
                s_snap.ble_mode == BUZZ_BLE_MODE_ON_DEMAND ? SIM_BLE_WINDOW_S : 0u;
            sim_backend_commit();
        }
        return ESP_OK;
    }
    if (s_snap.transfer_state != DEVICE_TRANSFER_IDLE) {
        sim_backend_notice(DEVICE_NOTICE_BLE_BUSY);
        return ESP_OK;
    }
    s_snap.ble_state = BUZZ_BLE_STATE_OFF;
    s_snap.ble_connected = false;
    s_snap.ble_subscribed = false;
    s_snap.ble_window_remaining_s = 0;
    sim_backend_commit();
    return ESP_OK;
}

static void format_complete(lv_timer_t *timer)
{
    (void)timer;
    if (s_format_fail) {
        // 失败路径：真实状态机 FORMATTING→FAILED + 失败通知（不清文件、不重挂）
        s_snap.storage_state = device_format_transition(DEVICE_STORAGE_FORMATTING,
                                                        DEVICE_FORMAT_EVT_FAILED, false);
        sim_backend_notice(DEVICE_NOTICE_FORMAT_FAILED);
        return;
    }
    // 成功：清空卡上全部录音与同步标记（手动/未识别卡共用路径）
    sim_backend_clear_files();
    s_snap.storage_state = device_format_transition(DEVICE_STORAGE_FORMATTING,
                                                    DEVICE_FORMAT_EVT_SUCCEEDED, false);
    s_snap.storage_total = SIM_STORAGE_TOTAL;
    s_snap.storage_free = SIM_STORAGE_TOTAL * SIM_STORAGE_FREE_PCT / 100u;
    sim_backend_notice(DEVICE_NOTICE_FORMAT_DONE);
}

void sim_backend_set_format_fail(bool fail)
{
    s_format_fail = fail;
}

void sim_backend_set_format_instant(bool instant)
{
    s_format_instant = instant;
}

esp_err_t buzz_cmds_format_action(buzz_format_action_t action)
{
    const bool busy = s_rec.state != BUZZ_REC_STATE_IDLE ||
                      s_snap.transfer_state != DEVICE_TRANSFER_IDLE;
    device_storage_state_t state = s_snap.storage_state;
    device_format_event_t evt;
    if (action == BUZZ_FORMAT_CANCEL) {
        evt = DEVICE_FORMAT_EVT_CANCEL;
    } else if (action == BUZZ_FORMAT_CONFIRM) {
        if (state == DEVICE_STORAGE_FORMAT_CANDIDATE ||
            state == DEVICE_STORAGE_FORMAT_FAILED) {
            state = device_format_transition(state, DEVICE_FORMAT_EVT_REQUEST, busy);
        }
        evt = DEVICE_FORMAT_EVT_CONFIRM;
    } else {
        evt = DEVICE_FORMAT_EVT_REQUEST;
    }
    if (busy && (action == BUZZ_FORMAT_CONFIRM || action == BUZZ_FORMAT_REQUEST)) {
        sim_backend_notice(DEVICE_NOTICE_BUSY);
        return ESP_OK;
    }
    const device_storage_state_t next = device_format_transition(state, evt, busy);
    s_snap.storage_state = next;
    sim_backend_commit();
    if (next == DEVICE_STORAGE_FORMATTING) {
        if (s_format_instant) {
            format_complete(NULL); // 即时完成：FORMATTING 与终态同泵周期（回归错过窗口路径）
        } else {
            // 正常 1.5s 完成（无头虚拟时钟同样推进；场景直接设状态不经此路径，不受影响）
            lv_timer_t *t = lv_timer_create(format_complete, SIM_FORMAT_MS, NULL);
            lv_timer_set_repeat_count(t, 1);
        }
    }
    return ESP_OK;
}

// ---------- Mac 环境模拟（交互） ----------

void sim_backend_mac_connect(void)
{
    if (s_snap.ble_state == BUZZ_BLE_STATE_DISCOVERABLE) {
        s_snap.ble_state = BUZZ_BLE_STATE_CONNECTED;
        s_snap.ble_connected = true;
        s_snap.ble_subscribed = true;
        s_snap.ble_window_remaining_s = 0;
        // 连接即自动对时（v0.2 TIME_SET 语义）：记录对时时刻
        rtc_datetime_t dt;
        bool valid = false;
        rtc_pcf_clock_snapshot(&dt, &valid);
        if (valid) {
            s_snap.time_set_valid = true;
            s_snap.time_year = dt.year;
            s_snap.time_month = dt.month;
            s_snap.time_day = dt.day;
            s_snap.time_hour = dt.hour;
            s_snap.time_minute = dt.minute;
#ifdef BEECORD_HAS_MED
            sim_backend_set_med_time(true, false);
            snprintf(s_med.local_date, sizeof(s_med.local_date), "%04u-%02u-%02u",
                     (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day);
            snprintf(s_med.local_time, sizeof(s_med.local_time), "%02u:%02u",
                     (unsigned)dt.hour, (unsigned)dt.minute);
            sim_backend_med_commit();
#endif
        }
        ui_toast_show("已连接 Beecord Studio · 自动对时", false);
    } else if (s_snap.ble_state == BUZZ_BLE_STATE_CONNECTED) {
        s_snap.transfer_state = DEVICE_TRANSFER_IDLE;
        lv_timer_pause(s_transfer_timer);
        s_snap.ble_state = BUZZ_BLE_STATE_DISCOVERABLE;
        s_snap.ble_connected = false;
        s_snap.ble_subscribed = false;
        s_snap.ble_window_remaining_s = SIM_BLE_WINDOW_S;
        ui_toast_show("连接断开，当前文件仍未同步；保留重连窗口", true);
    } else {
        ui_toast_show("请先在同步页开启蓝牙", true);
    }
    sim_backend_commit();
}

static void transfer_complete(lv_timer_t *timer)
{
    (void)timer;
    // DL_END 确认：当前文件标记已同步，回到已连接空闲
    for (uint16_t i = 0; i < s_snap.file_count; i++) {
        if (strcmp(s_snap.files[i].id, s_snap.transfer_id) == 0) {
            s_snap.files[i].synced = true;
            break;
        }
    }
    s_snap.transfer_state = DEVICE_TRANSFER_IDLE;
    s_snap.transfer_id[0] = '\0';
    s_snap.sent_chunks = 0;
    s_snap.total_chunks = 0;
    ui_toast_show("当前文件已确认同步", false);
    sim_backend_commit();
}

static void transfer_step(lv_timer_t *timer)
{
    (void)timer;
    if (s_snap.transfer_state != DEVICE_TRANSFER_SENDING) {
        lv_timer_pause(s_transfer_timer);
        return;
    }
    s_transfer_elapsed += SIM_TRANSFER_STEP_MS;
    if (s_snap.total_chunks > 0u) {
        s_snap.sent_chunks = s_snap.total_chunks * s_transfer_elapsed /
                             (SIM_TRANSFER_STEP_MS * 10u);
        if (s_snap.sent_chunks >= s_snap.total_chunks) {
            s_snap.sent_chunks = s_snap.total_chunks;
            s_snap.transfer_state = DEVICE_TRANSFER_WAIT_END;
            lv_timer_pause(s_transfer_timer);
            lv_timer_t *t = lv_timer_create(transfer_complete, SIM_TRANSFER_CONFIRM_MS,
                                            NULL);
            lv_timer_set_repeat_count(t, 1);
        }
    }
    sim_backend_commit();
}

void sim_backend_mac_sync(void)
{
    if (s_snap.ble_state != BUZZ_BLE_STATE_CONNECTED) {
        ui_toast_show("请先连接 Mac，且等待当前文件确认完成", true);
        return;
    }
    if (s_snap.pending_count == 0u) {
        ui_toast_show("没有待同步录音", true);
        return;
    }
    const device_file_t *target = NULL;
    for (uint16_t i = 0; i < s_snap.file_count; i++) {
        if (!s_snap.files[i].synced) {
            target = &s_snap.files[i];
            break;
        }
    }
    if (target == NULL) {
        return;
    }
#ifdef BOARD_UI_FORM_DESK
    desk_shell_navigate(DESK_PAGE_SYNC); // 桌面：Mac 发起同步时跳到同步页
#endif
    // 手表：固件无同步自动跳页行为，保持当前页面（同步进度在同步页可查）
    s_snap.transfer_state = DEVICE_TRANSFER_SENDING;
    snprintf(s_snap.transfer_id, sizeof(s_snap.transfer_id), "%s", target->id);
    s_snap.total_chunks = (target->size + 223u) / 224u;
    s_snap.sent_chunks = 0;
    s_transfer_elapsed = 0;
    lv_timer_resume(s_transfer_timer);
    sim_backend_commit();
}

// ---------- 后台定时 ----------

static void clock_tick(lv_timer_t *timer)
{
    (void)timer;
    if (s_frozen) {
        return;
    }
    if (s_snap.ble_state == BUZZ_BLE_STATE_DISCOVERABLE &&
        s_snap.ble_mode == BUZZ_BLE_MODE_ON_DEMAND &&
        s_snap.ble_window_remaining_s > 0u) {
        s_snap.ble_window_remaining_s--;
        if (s_snap.ble_window_remaining_s == 0u) {
            s_snap.ble_state = BUZZ_BLE_STATE_OFF;
        }
        sim_backend_commit();
    }
}

// ---------- 场景装配 ----------

// 基线 24 条录音（对齐原型 makeFiles：首条 12:47/4.2MB 待同步，次条待同步，
// 其余已同步；REC_YYYYMMDD_HHMMSS_XXXX 固件命名，扩展名 5 条一 WAV）
static void build_baseline_files(void)
{
    for (uint16_t i = 0; i < 24u; i++) {
        char id[DEVICE_FILE_ID_CAP];
        const unsigned month = 12u;
        const unsigned day = 8u - i / 6u;
        const unsigned hour = 14u - i / 3u;
        const unsigned minute = 18u + (i % 3u) * 7u;
        const char *ext = (i % 5u == 4u) ? "WAV" : "OGG";
        snprintf(id, sizeof(id), "REC_2026%02u%02u_%02u%02u00_%04X.%s", month, day,
                 hour, minute, (unsigned)(0xA000u + i * 0x101u), ext);
        const uint32_t duration_ms = i == 0u ? 767000u : (305u + i * 97u) * 1000u;
        const uint32_t size =
            i == 0u ? 4404019u : (uint32_t)((1.6 + (double)i * 0.7) * 1048576.0);
        sim_backend_add_file(id, size, duration_ms, i > 1u);
    }
}

static bool sim_true(void *ctx)
{
    (void)ctx;
    return true;
}

static fw_update_error_t sim_begin(fw_update_t *s, uint32_t offset)
{
    (void)s;
    (void)offset;
    return FW_UPDATE_OK;
}

static fw_update_error_t sim_inspect(fw_update_t *s, const uint8_t *data, size_t len)
{
    (void)s;
    (void)data;
    (void)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t sim_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len)
{
    (void)s;
    (void)offset;
    (void)data;
    (void)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t sim_end(fw_update_t *s)
{
    (void)s;
    return FW_UPDATE_OK;
}

static fw_update_error_t sim_apply(fw_update_t *s)
{
    (void)s;
    return FW_UPDATE_OK;
}

static void sim_abort(void *ctx)
{
    (void)ctx;
}

static void sim_checkpoint(fw_update_t *s, uint32_t offset)
{
    (void)s;
    (void)offset;
}

static const char *sim_active_slot(void *ctx)
{
    (void)ctx;
    return "factory";
}

static const char *sim_target_slot(void *ctx)
{
    (void)ctx;
    return "ota_0";
}

static bool sim_pending_verify(void *ctx)
{
    (void)ctx;
    return s_fw.state == FW_UPDATE_STATE_PENDING_VERIFY;
}

static fw_update_error_t sim_mark(void *ctx)
{
    (void)ctx;
    return FW_UPDATE_OK;
}

static void sim_ota_init(void)
{
    memset(&s_fw, 0, sizeof(s_fw));
    const fw_update_config_t config = {
        .supported = true,
#ifdef BOARD_UI_FORM_DESK
        .board_id = "esp32_s3_touch_amoled_2_16",
        .project_name = "beecord-amoled-2.16",
#else
        .board_id = "esp32_s3_touch_amoled_2_06",
        .project_name = "beecord-amoled-2.06",
#endif
        .schema = FW_UPDATE_SCHEMA_AB_V1,
        .current_build = 600,
        .max_image_size = 4 * 1024 * 1024,
        .inspect_size = 8,
    };
    const fw_update_io_t io = {
        .business_idle = sim_true,
        .power_ready = sim_true,
        .begin = sim_begin,
        .inspect = sim_inspect,
        .write = sim_write,
        .end = sim_end,
        .apply = sim_apply,
        .abort = sim_abort,
        .checkpoint = sim_checkpoint,
        .active_slot = sim_active_slot,
        .target_slot = sim_target_slot,
        .pending_verify = sim_pending_verify,
        .mark_valid = sim_mark,
        .mark_invalid = sim_mark,
    };
    (void)fw_update_init(&s_fw, &config, &io, NULL);
    s_fw.image.size = 1804656;
}

fw_update_t *buzz_fw_context(void)
{
    return &s_fw;
}

bool buzz_fw_busy(void)
{
    return fw_update_busy(&s_fw);
}

uint8_t settings_get_u8(settings_id_t id)
{
#ifdef BOARD_UI_FORM_DESK
    if (id == SETTINGS_THEME) {
        return s_theme_setting;
    }
    if (id == SETTINGS_AUTO_ROTATE) {
        return s_auto_rotate_setting;
    }
#else
    (void)id;
#endif
    return s_snap.screen_off_s;
}

#ifdef BOARD_UI_FORM_DESK
void settings_set_u8(settings_id_t id, uint8_t value)
{
    s_setting_save_ok = true;
    if (id == SETTINGS_AUTO_ROTATE) {
        if (value <= 1u) {
            s_auto_rotate_setting = value;
        }
        return;
    }
    if (id != SETTINGS_THEME || (value != 1u && value != 2u)) {
        return;
    }
    s_theme_setting = value; // 写失败也保留运行值（与真实 settings 语义一致）
    if (s_theme_save_fail) {
        s_setting_save_ok = false;
        return;
    }
    s_theme_persisted = value;
}

bool settings_last_save_ok(void)
{
    return s_setting_save_ok;
}

void sim_backend_seed_saved_theme(uint8_t theme_id)
{
    if (theme_id != 1u && theme_id != 2u) {
        return;
    }
    s_theme_setting = theme_id;
    s_theme_persisted = theme_id;
}

void sim_backend_set_theme_save_fail(bool fail)
{
    s_theme_save_fail = fail;
}

uint8_t sim_backend_saved_theme(void)
{
    return s_theme_persisted;
}

esp_err_t buzz_cmds_set_theme(uint8_t theme)
{
    settings_set_u8(SETTINGS_THEME, theme);
    const bool save_ok = settings_last_save_ok();
    sim_backend_notice(save_ok ? DEVICE_NOTICE_THEME_SAVE_OK
                               : DEVICE_NOTICE_THEME_SAVE_FAILED);
    return ESP_OK;
}
#else
esp_err_t buzz_cmds_set_theme(uint8_t theme)
{
    (void)theme;
    return ESP_ERR_INVALID_ARG;
}
#endif

void sim_backend_set_ota(fw_update_state_t state, uint32_t offset)
{
    s_fw.state = state;
    s_fw.next_offset = offset;
    s_fw.last_error = state == FW_UPDATE_STATE_ROLLED_BACK ? FW_UPDATE_ERR_SELF_TEST : FW_UPDATE_OK;
}

void sim_backend_reset(void)
{
#ifdef BEECORD_HAS_METRONOME
    metronome_app_sim_reset();
#endif
    s_sim_start_guard = false;
    // 保留 ui_rec_init 注册的事件回调（reset 在 ui_init 之后的场景装配中也会调用）
    const buzz_rec_event_cb_t cb = s_rec.cb;
    const void *cb_ctx = s_rec.cb_ctx;
    memset(&s_snap, 0, sizeof(s_snap));
    memset(&s_rec, 0, sizeof(s_rec));
    s_rec.cb = cb;
    s_rec.cb_ctx = (void *)cb_ctx;

    // 桌面常态基线：已对时（2026-12-08 14:32:08 周二）、68% 未充电、
    // 卡挂载 38% 可用、BLE 按需关闭、本次启动已对时 14:30、标准质量、提示音开、
    // 桌面默认熄屏 30s（ux-desktop §4.5）
    s_rtc.year = 2026;
    s_rtc.month = 12;
    s_rtc.day = 8;
    s_rtc.hour = 14;
    s_rtc.minute = 32;
    s_rtc.second = 8;
    s_rtc_valid = true;
    s_rtc_tick = now_tick();

    s_snap.storage_state = DEVICE_STORAGE_MOUNTED;
    s_snap.storage_total = SIM_STORAGE_TOTAL;
    s_snap.storage_free = SIM_STORAGE_TOTAL * SIM_STORAGE_FREE_PCT / 100u;
    s_snap.ble_state = BUZZ_BLE_STATE_OFF;
    s_snap.ble_mode = BUZZ_BLE_MODE_ON_DEMAND;
    s_snap.transfer_state = DEVICE_TRANSFER_IDLE;
    s_snap.time_set_valid = true;
    s_snap.time_year = 2026;
    s_snap.time_month = 12;
    s_snap.time_day = 8;
    s_snap.time_hour = 14;
    s_snap.time_minute = 30;
    s_snap.rec_quality = 0;
    s_snap.beep_enabled = 1;
#ifdef BOARD_UI_FORM_WATCH
    s_snap.screen_off_s = 10; // 手表默认熄屏 10s（screen_pwr UI_SCREEN_OFF_MS）
#else
    s_snap.screen_off_s = 30; // 桌面默认熄屏 30s（ux-desktop §4.5）
#endif

    sim_ota_init();
    build_baseline_files();
#ifdef BEECORD_HAS_MED
    sim_backend_med_reset();
    snprintf(s_med.local_date, sizeof(s_med.local_date), "%04u-%02u-%02u",
             (unsigned)s_rtc.year, (unsigned)s_rtc.month, (unsigned)s_rtc.day);
    snprintf(s_med.local_time, sizeof(s_med.local_time), "%02u:%02u",
             (unsigned)s_rtc.hour, (unsigned)s_rtc.minute);
    sim_backend_med_commit();
#endif
    sim_backend_commit();
    // 电量经 PWR 消息路径注入（ui_init 前调用时队列未就绪，安全空转；
    // 场景装配在 ui_init 后调用即生效）
    sim_backend_set_power(68, false);
}

void sim_backend_set_storage(device_storage_state_t state)
{
    s_snap.storage_state = state;
    if (state == DEVICE_STORAGE_MOUNTED) {
        s_snap.storage_total = SIM_STORAGE_TOTAL;
        s_snap.storage_free = SIM_STORAGE_TOTAL * SIM_STORAGE_FREE_PCT / 100u;
        s_snap.storage_error = 0;
    } else {
        s_snap.storage_total = 0;
        s_snap.storage_free = 0;
        sim_backend_clear_files();
    }
    sim_backend_commit();
}

void sim_backend_set_rec(buzz_rec_state_t state, uint32_t elapsed_ms,
                         const uint32_t *marks, uint32_t mark_count)
{
#ifdef BEECORD_HAS_METRONOME
    if (state != BUZZ_REC_STATE_IDLE) {
        metronome_app_stop_sync_for_recording(300u);
    }
#endif
    s_rec.state = state;
    s_rec.elapsed_ms = elapsed_ms;
    s_rec.base_tick = now_tick();
    s_rec.mark_count = mark_count > 64u ? 64u : mark_count;
    for (uint32_t i = 0; i < s_rec.mark_count; i++) {
        s_rec.marks[i] = marks[i];
    }
    if (state != BUZZ_REC_STATE_IDLE && s_rec.path[0] == '\0') {
        snprintf(s_rec.path, sizeof(s_rec.path), "/sdcard/REC_20261208_141800_A000.OGG");
    }
#ifdef BEECORD_HAS_MED
    s_med.recording = state != BUZZ_REC_STATE_IDLE ? 1u : 0u;
    sim_backend_med_commit();
#endif
}

// 无头断言用：假后端当前录音状态/标记数（--expect-rec/--expect-marks）
buzz_rec_state_t sim_backend_rec_state(void)
{
    return s_rec.state;
}

uint32_t sim_backend_rec_mark_count(void)
{
    return s_rec.mark_count;
}

// 经真实事件回调路径注入 recorder 事件（→ ui_rec 控制任务：提示音/toast/转发 UI），
// 与 buzz_recorder 实机触发同路径；用于写错误等会话事件场景
void sim_backend_rec_emit(buzz_rec_evt_t evt, const char *message, int32_t value)
{
    rec_fire(evt, message, value);
}

void sim_backend_add_file(const char *id, uint32_t size, uint32_t duration_ms,
                          bool synced)
{
    if (s_snap.file_count >= DEVICE_MODEL_MAX_FILES) {
        return;
    }
    device_file_t *f = &s_snap.files[s_snap.file_count];
    memset(f, 0, sizeof(*f));
    snprintf(f->id, sizeof(f->id), "%s", id);
    f->size = size;
    f->duration_ms = duration_ms;
    f->synced = synced;
    s_snap.file_count++;
    s_snap.total_count = s_snap.file_count;
}

void sim_backend_clear_files(void)
{
    memset(s_snap.files, 0, sizeof(s_snap.files));
    s_snap.file_count = 0;
    s_snap.total_count = 0;
    s_snap.pending_count = 0;
}

void sim_backend_invalidate_rtc(void)
{
    s_rtc_valid = false;
#ifdef BEECORD_HAS_MED
    sim_backend_set_med_time(false, false);
#endif
}

void sim_backend_set_power(uint8_t pct, bool charging)
{
    // 与 power_axp 轮询同一入口：UI_MSG_SRC_PWR（code=百分比，value=充电位）
    const ui_msg_t msg = {
        .src = UI_MSG_SRC_PWR,
        .code = (int32_t)pct,
        .value = charging ? 1 : 0,
    };
    (void)ui_msg_post(&msg);
}

void sim_backend_init(void)
{
    sim_backend_reset();
    // 镜像 main.c 启动时的设置应用：桌面默认熄屏 30s（ux-desktop §4.5）
    screen_pwr_set_timeout_ms((uint32_t)s_snap.screen_off_s * 1000u);
    s_clock_timer = lv_timer_create(clock_tick, 1000, NULL);
    s_transfer_timer = lv_timer_create(transfer_step, SIM_TRANSFER_STEP_MS, NULL);
    lv_timer_pause(s_transfer_timer);
}


bool med_service_diag_suppressed(void)
{
    return false;
}

void med_service_diag_set_suppress(bool suppress)
{
    (void)suppress;
}
