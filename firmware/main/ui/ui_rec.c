// 录音控制层实现（ui_rec.c，M5.3）。
#include "ui_rec.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "audio/buzz_recorder.h"
#ifdef ESP_PLATFORM
#include "audio/buzz_audio.h"
#endif
#include "storage/buzz_sdcard.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "ota/buzz_fw.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "board.h"
#include "sys/beep_play.h"
#include "sys/rec_intent.h"
#ifdef BEECORD_HAS_METRONOME
#include "metronome_runtime.h"
#endif
#include "ui_task.h"
#include "ui_toast.h"

static const char *TAG = "ui_rec";

#define UI_REC_TASK_STACK 4096
#define UI_REC_TASK_PRIO 2
#define UI_REC_Q_LEN 16

#define BEEP_TASK_STACK 4096
#define BEEP_TASK_PRIO 1
#define BEEP_Q_LEN 8

// 开始录音的剩余空间下限（<10% 总容量拒绝，ux-device §7"存储将满"）
#define UI_REC_MIN_FREE_PCT 10u

typedef enum {
    UI_REC_CMD_USER_TOGGLE = 0,
    UI_REC_CMD_PAUSE_TOGGLE,
    UI_REC_CMD_MARK,
    UI_REC_CMD_STOP_LOW, // M5.4：低电自动停止（显式停止，空闲态不动作）
    UI_REC_CMD_EXEC_START, // 内部：起录提示音播完（或静音）后执行真正起录
    UI_REC_CMD_CUE_DONE,   // 内部：beep_task 完成开录提示音回调（value 携带 token）
} ui_rec_cmd_t;

typedef struct {
    uint8_t kind; // 0=普通提示音 1=开录提示音（完成后回传 token）
    uint8_t evt;
    uint32_t token;
} beep_req_t;

// 低电停止标记：STOPPED 事件反馈用三短音替代"滴滴"、并抑制重复 toast
static bool s_stop_low_pending;
static rec_intent_t s_intent;

typedef struct {
    uint8_t kind; // 0=命令 1=recorder 事件
    uint8_t code;
    int32_t value;
    char message[80];
} ui_rec_qmsg_t;

static QueueHandle_t s_q;
static QueueHandle_t s_beep_q;
static char s_recovered_file[80];
static bool s_recovered_pending;

// ---------- 事件转发 ----------

static void forward_to_ui(uint8_t code, int32_t value, const char *message)
{
    ui_msg_t msg = {
        .src = UI_MSG_SRC_REC,
        .code = (int32_t)code,
        .value = value,
    };
    (void)message; // 详情走控制任务日志；UI 侧只用 code/value
    ui_msg_post(&msg);
}

// recorder 事件回调（采集任务上下文）：入队给控制任务，严禁在此阻塞/播 beep
static void on_recorder_event(buzz_rec_evt_t evt, const char *message, int32_t value,
                              void *ctx)
{
    (void)ctx;
    if (s_q == NULL) {
        return;
    }
    ui_rec_qmsg_t m = { .kind = 1, .code = (uint8_t)evt, .value = value, .message = { 0 } };
    snprintf(m.message, sizeof(m.message), "%s", message != NULL ? message : "");
    if (xQueueSend(s_q, &m, 0) != pdTRUE) {
        ESP_LOGW(TAG, "rec event dropped (queue full): %d", (int)evt);
    }
}

// ---------- 提示音映射（ux-device §8） ----------

// 纯映射：recorder 事件 → 异步提示音事件；STARTED 返回 -1（开录提示音已在起录前由 beep_task 播完）
static int beep_evt_for_rec_evt(uint8_t evt)
{
    switch ((buzz_rec_evt_t)evt) {
    case BUZZ_REC_EVT_STARTED:
        return -1;
    case BUZZ_REC_EVT_STOPPED:
        return BEEP_EVT_REC_STOP;
    case BUZZ_REC_EVT_PAUSED:
        return BEEP_EVT_PAUSE;
    case BUZZ_REC_EVT_RESUMED:
        return BEEP_EVT_RESUME;
    case BUZZ_REC_EVT_MARKED:
        return BEEP_EVT_MARK;
    case BUZZ_REC_EVT_ERROR:
    case BUZZ_REC_EVT_AUTO_STOPPED:
        return BEEP_EVT_ERROR;
    default:
        return -1;
    }
}

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000LL;
}

// 非阻塞投递提示音到独立 beep_task：队列满只丢提示音，绝不阻塞控制任务
static void post_beep(uint8_t kind, uint8_t evt, uint32_t token)
{
    if (s_beep_q == NULL) {
        if (kind == 1u) {
            ui_rec_qmsg_t m = { .kind = 0, .code = UI_REC_CMD_CUE_DONE, .value = (int32_t)token };
            (void)xQueueSend(s_q, &m, 0);
        }
        return;
    }
    const beep_req_t req = { .kind = kind, .evt = evt, .token = token };
    if (xQueueSend(s_beep_q, &req, 0) != pdTRUE && kind == 1u) {
        // 队列满导致开录提示音无法入队：立即回传 cue_done 触发直接起录，避免卡在 CUE_WAIT
        ui_rec_qmsg_t m = { .kind = 0, .code = UI_REC_CMD_CUE_DONE, .value = (int32_t)token };
        (void)xQueueSend(s_q, &m, 0);
    }
}

// 独立提示音任务：唯一调用阻塞式 beep_play 的地方，不占用控制任务、采集任务或 LVGL 任务
static void beep_task(void *arg)
{
    (void)arg;
    beep_req_t req;
    for (;;) {
        if (xQueueReceive(s_beep_q, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (req.kind == 0u) {
            (void)beep_play((beep_event_t)req.evt);
        } else {
#ifdef ESP_PLATFORM
            // P1b：起录提示音播放前预热开麦（扬声器未开无共享 I2S 冲突，复用“先开麦后播音”已验证顺序）。
            // 幂等接口已开时微秒级返回；失败留给 buzz_recorder_start 内 acquire 做有限重试与收尾。
            esp_codec_dev_handle_t pre_mic = NULL;
            (void)buzz_audio_open_mic(&pre_mic);
#endif
            if (beep_is_enabled()) {
                (void)beep_play(BEEP_EVT_REC_START);
            }
            const ui_rec_qmsg_t m = {
                .kind = 0, .code = UI_REC_CMD_CUE_DONE, .value = (int32_t)req.token,
                .message = { 0 },
            };
            (void)xQueueSend(s_q, &m, pdMS_TO_TICKS(500));
        }
    }
}

// ---------- 开始前置检查 ----------

// 返回 ESP_OK；否则给 toast + 错误音并返回错误码（ux-device §7 存储行为）
static esp_err_t check_can_start(void)
{
    if (buzz_fw_busy()) {
        ui_toast_show("固件更新中，暂不可录音", true);
        (void)beep_play(BEEP_EVT_ERROR);
        return ESP_ERR_INVALID_STATE;
    }
    if (!buzz_sdcard_mounted()) {
        ui_toast_show("无存储卡，无法录音", true);
        (void)beep_play(BEEP_EVT_ERROR);
        return ESP_ERR_NOT_FOUND;
    }
    uint64_t total = 0;
    uint64_t free_ = 0;
    if (esp_vfs_fat_info(BOARD_SD_MOUNT_POINT, &total, &free_) != ESP_OK) {
        ui_toast_show("存储不可用", true);
        (void)beep_play(BEEP_EVT_ERROR);
        return ESP_FAIL;
    }
    if (total > 0 && free_ * 100u / total < UI_REC_MIN_FREE_PCT) {
        ui_toast_show("存储空间不足", true);
        (void)beep_play(BEEP_EVT_ERROR);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

// ---------- 控制任务 ----------

// 执行真正起录（开录提示音已由 beep_task 播完，或由 rec_intent 判定静音直开）；不播 beep
static void exec_start_rec(void)
{
    buzz_recorder_set_start_guard(true);
    if (buzz_recorder_state() != BUZZ_REC_STATE_IDLE) {
        buzz_recorder_set_start_guard(false);
        rec_intent_note_started(&s_intent, true, now_ms());
        return;
    }
#ifdef BEECORD_HAS_METRONOME
    // 起录 guard 已在 do_user_toggle 或 ui_rec_request_toggle 置位；这里幂等确认节拍器停净后再进检查/起录。
    metronome_app_stop_sync_for_recording(300u);
#endif
    if (check_can_start() != ESP_OK) {
        buzz_recorder_set_start_guard(false);
        rec_intent_note_started(&s_intent, false, now_ms());
        forward_to_ui((uint8_t)BUZZ_REC_EVT_ERROR, 0, NULL);
        return;
    }
    const esp_err_t ret = buzz_recorder_start(BUZZ_REC_FMT_OGG);
    buzz_recorder_set_start_guard(false);
    rec_intent_note_started(&s_intent, ret == ESP_OK, now_ms());
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "start failed: %s", esp_err_to_name(ret));
        ui_toast_show("录音启动失败", true);
        post_beep(0, BEEP_EVT_ERROR, 0);
        forward_to_ui((uint8_t)BUZZ_REC_EVT_ERROR, 0, NULL);
    }
}

// 幂等停止：已空闲时只同步状态机回冷却；录音中（含暂停）立即封尾，不播 beep
static void exec_stop_rec(void)
{
    if (buzz_recorder_state() == BUZZ_REC_STATE_IDLE) {
        rec_intent_note_stopped(&s_intent, now_ms());
        return;
    }
    const esp_err_t ret = buzz_recorder_stop();
    rec_intent_note_stopped(&s_intent, now_ms());
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "stop failed: %s", esp_err_to_name(ret));
        ui_toast_show("停止失败", true);
    }
}

// 用户单击请求在控制任务串行上下文中经 rec_intent 做幂等决策后分发
static void do_user_toggle(void)
{
    const bool idle = (buzz_recorder_state() == BUZZ_REC_STATE_IDLE);
    uint32_t token = 0;
    const uint8_t act = rec_intent_user_toggle(&s_intent, idle, beep_is_enabled(), now_ms(), &token);
    if ((act & REC_INTENT_ACT_PLAY_START_CUE) != 0u || (act & REC_INTENT_ACT_START_REC) != 0u) {
        // 开录先停净节拍器并关扬声器，再投递开录提示音（异步 beep_task 与预热开麦都在其后）。
        buzz_recorder_set_start_guard(true);
#ifdef BEECORD_HAS_METRONOME
        metronome_app_stop_sync_for_recording(300u);
#endif
    } else {
        buzz_recorder_set_start_guard(false);
    }
    if ((act & REC_INTENT_ACT_PLAY_START_CUE) != 0u) {
        post_beep(1, BEEP_EVT_REC_START, token);
    }
    if ((act & REC_INTENT_ACT_START_REC) != 0u) {
        exec_start_rec();
    }
    if ((act & REC_INTENT_ACT_STOP_REC) != 0u) {
        exec_stop_rec();
    }
}

static void do_pause_toggle(void)
{
    buzz_rec_state_t st = buzz_recorder_state();
    esp_err_t ret;
    if (st == BUZZ_REC_STATE_RECORDING) {
        ret = buzz_recorder_pause();
    } else if (st == BUZZ_REC_STATE_PAUSED) {
        ret = buzz_recorder_resume();
    } else {
        return; // 非会话态忽略双击
    }
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "pause/resume failed: %s", esp_err_to_name(ret));
    }
}

// M5.4：低电自动停止（ux-device §7：未充电 <10% 录音中自动保存停止 + 三短音）
static void do_stop_low_battery(void)
{
    const buzz_rec_state_t st = buzz_recorder_state();
    if (st == BUZZ_REC_STATE_IDLE) {
        return; // 空闲态绝不动作（防止误启动录音）
    }
    s_stop_low_pending = true;
    const esp_err_t ret = buzz_recorder_stop();
    rec_intent_note_stopped(&s_intent, now_ms());
    if (ret != ESP_OK) {
        s_stop_low_pending = false;
        ESP_LOGE(TAG, "低电自动停止失败: %s（不静默）", esp_err_to_name(ret));
        ui_toast_show("停止失败", true); // 失败反馈，不静默
    }
    // 成功路径：STOPPED 事件分支按 s_stop_low_pending 异步投三短音
}

static void do_mark(void)
{
    esp_err_t ret = buzz_recorder_mark();
    if (ret == ESP_ERR_NO_MEM) {
        ui_toast_show("标记已满", true);
    }
    // MARKED 事件走事件分支；暂停态 mark 被 recorder 拒绝（无事件，符合预期）
}

static void ui_rec_task(void *arg)
{
    (void)arg;
    ui_rec_qmsg_t m;
    for (;;) {
        xQueueReceive(s_q, &m, portMAX_DELAY);
        if (m.kind == 0) {
            switch ((ui_rec_cmd_t)m.code) {
            case UI_REC_CMD_USER_TOGGLE:
                do_user_toggle();
                break;
            case UI_REC_CMD_PAUSE_TOGGLE:
                do_pause_toggle();
                break;
            case UI_REC_CMD_MARK:
                do_mark();
                break;
            case UI_REC_CMD_STOP_LOW:
                do_stop_low_battery();
                break;
            case UI_REC_CMD_EXEC_START:
                exec_start_rec();
                break;
            case UI_REC_CMD_CUE_DONE:
                if (rec_intent_cue_done(&s_intent, (uint32_t)m.value,
                                        buzz_recorder_state() == BUZZ_REC_STATE_IDLE) &
                    REC_INTENT_ACT_START_REC) {
                    exec_start_rec();
                } else {
                    buzz_recorder_set_start_guard(false);
                }
                break;
            default:
                break;
            }
            continue;
        }
        // 事件分支：提示音投给 beep_task 异步播放，UI 反馈立即转发不等提示音播完
        ESP_LOGI(TAG, "evt=%d value=%d %s", (int)m.code, (int)m.value, m.message);
        const buzz_rec_evt_t revt = (buzz_rec_evt_t)m.code;
        if (revt == BUZZ_REC_EVT_AUTO_STOPPED || revt == BUZZ_REC_EVT_ERROR ||
            revt == BUZZ_REC_EVT_STOPPED) {
            buzz_recorder_set_start_guard(false);
            rec_intent_note_stopped(&s_intent, now_ms());
        }
        if (revt == BUZZ_REC_EVT_STOPPED && s_stop_low_pending) {
            s_stop_low_pending = false;
            post_beep(0, BEEP_EVT_ERROR, 0); // 低电停止 = 三短音（§8）
            forward_to_ui((uint8_t)BUZZ_REC_EVT_STOPPED, m.value, m.message);
            continue; // 抑制普通"滴滴"与"已保存"toast（低电文案由触发方弹）
        }
        const int bevt = beep_evt_for_rec_evt(m.code);
        if (bevt >= 0) {
            post_beep(0, (uint8_t)bevt, 0);
        }
        if (revt == BUZZ_REC_EVT_AUTO_STOPPED) {
            ui_toast_show("存储已满，已自动保存", true);
        } else if (revt == BUZZ_REC_EVT_ERROR) {
            ui_toast_show("录音错误，已停止", true);
        }
        forward_to_ui(m.code, m.value, m.message);
    }
}

// ---------- 公共 API ----------

static esp_err_t post_cmd(ui_rec_cmd_t cmd)
{
    if (s_q == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    ui_rec_qmsg_t m = { .kind = 0, .code = (uint8_t)cmd, .value = 0, .message = { 0 } };
    return xQueueSend(s_q, &m, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t ui_rec_request_toggle(void)
{
    // 异步入队前若当前空闲且不在起录提示等待，按“起录意图”先占起录 guard，消除投递→执行空窗内节拍器误启动。
    if (buzz_recorder_state() == BUZZ_REC_STATE_IDLE && !ui_rec_is_cue_wait()) {
        buzz_recorder_set_start_guard(true);
    }
    const esp_err_t ret = post_cmd(UI_REC_CMD_USER_TOGGLE);
    if (ret != ESP_OK && !ui_rec_is_cue_wait()) {
        buzz_recorder_set_start_guard(false);
    }
    return ret;
}

esp_err_t ui_rec_request_pause_toggle(void)
{
    return post_cmd(UI_REC_CMD_PAUSE_TOGGLE);
}

esp_err_t ui_rec_request_mark(void)
{
    return post_cmd(UI_REC_CMD_MARK);
}

esp_err_t ui_rec_request_stop_low_battery(void)
{
    return post_cmd(UI_REC_CMD_STOP_LOW);
}

void ui_rec_set_recovered(const char *file)
{
    snprintf(s_recovered_file, sizeof(s_recovered_file), "%s",
             file != NULL ? file : "");
    s_recovered_pending = true;
}

bool ui_rec_take_recovered(char *out_file, size_t cap)
{
    if (!s_recovered_pending) {
        return false;
    }
    s_recovered_pending = false;
    if (out_file != NULL && cap > 0) {
        snprintf(out_file, cap, "%s", s_recovered_file);
    }
    return true;
}

esp_err_t ui_rec_init(void)
{
    s_q = xQueueCreate(UI_REC_Q_LEN, sizeof(ui_rec_qmsg_t));
    ESP_RETURN_ON_FALSE(s_q != NULL, ESP_ERR_NO_MEM, TAG, "queue create failed");
    s_beep_q = xQueueCreate(BEEP_Q_LEN, sizeof(beep_req_t));
    ESP_RETURN_ON_FALSE(s_beep_q != NULL, ESP_ERR_NO_MEM, TAG, "beep queue create failed");
    rec_intent_init(&s_intent);
    buzz_recorder_set_event_cb(on_recorder_event, NULL);
    BaseType_t ok = xTaskCreate(beep_task, "beep_play", BEEP_TASK_STACK, NULL,
                                BEEP_TASK_PRIO, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "beep task create failed");
    ok = xTaskCreate(ui_rec_task, "ui_rec", UI_REC_TASK_STACK, NULL,
                     UI_REC_TASK_PRIO, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task create failed");
    ESP_LOGI(TAG, "rec control up (async beep task + intent fsm)");
    return ESP_OK;
}

bool ui_rec_is_cue_wait(void)
{
    return s_intent.state == REC_INTENT_CUE_WAIT;
}

bool ui_rec_is_rec_busy_or_starting(void)
{
    return buzz_recorder_rec_busy_or_starting() || ui_rec_is_cue_wait();
}
