// 宿主仿真场景装配实现（sim_scene_watch.c，2.06 手表形态）。
// 场景对齐 docs/prototype/watch.html 录音页评审状态与 issue #24 验收场景；
// 文件/时间/进度为排版 mock，状态语义走真实固件页面（scr_*/ui_task）与假后端。
#include "sim_scene.h"

#include <stdio.h>
#include <string.h>

#include "device_model.h"
#include "scr_rec.h"
#include "sim_backend.h"
#include "ui_task.h"

// 原型 rec 场景：12:47（767s）+ 标记 03:12（192s）
#define SCENE_REC_ELAPSED_MS 767000u
static const uint32_t s_scene_marks[] = { 192000u };
// 多标记场景：00:45 / 03:12 / 10:08（均在 12:47 会话内）
static const uint32_t s_scene_marks3[] = { 45000u, 192000u, 608000u };

// ---------- 表盘主页 ----------

static void scene_home(void)
{
    ui_nav_to_home();
}

// ---------- 录音页 ----------

static void enter_rec_page(buzz_rec_state_t state, const uint32_t *marks,
                           uint32_t mark_count)
{
    sim_backend_set_rec(state, SCENE_REC_ELAPSED_MS, marks, mark_count);
    scr_rec_show(true);
}

static void scene_rec(void)
{
    enter_rec_page(BUZZ_REC_STATE_RECORDING, s_scene_marks, 1);
}

static void scene_rec_paused(void)
{
    enter_rec_page(BUZZ_REC_STATE_PAUSED, s_scene_marks, 1);
}

static void scene_rec_marks(void)
{
    enter_rec_page(BUZZ_REC_STATE_RECORDING, s_scene_marks3, 3);
}

static void scene_rec_no_card(void)
{
    // 录音中卡不可用：无卡红条 + 录音页其余元素照常（写错误由 rec-error 覆盖）
    sim_backend_set_storage(DEVICE_STORAGE_UNAVAILABLE);
    enter_rec_page(BUZZ_REC_STATE_RECORDING, s_scene_marks, 1);
}

static void scene_rec_error(void)
{
    // 会话中写卡失败：经真实事件回调路径（ui_rec 控制任务 → 重要 toast + 转发
    // UI 退出录音页回主页），存储进入错误态
    sim_backend_set_storage(DEVICE_STORAGE_ERROR);
    enter_rec_page(BUZZ_REC_STATE_RECORDING, s_scene_marks, 1);
    sim_backend_rec_emit(BUZZ_REC_EVT_ERROR, "sim write error", 0);
}

static void scene_ota_receive(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_RECEIVING, 1119222);
}

static void scene_ota_ready(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_READY, 1804656);
}

static void scene_ota_rollback(void)
{
    sim_backend_set_ota(FW_UPDATE_STATE_ROLLED_BACK, 0);
}

// ---------- 场景表（run_ms：电平历史 24 轮询=4800ms→6000；脉冲相位 1200 整倍数） ----------

static const sim_scene_t s_scenes[] = {
    { "home", 1200, scene_home },
    { "rec", 6000, scene_rec },
    { "rec-paused", 1500, scene_rec_paused },
    { "rec-marks", 6000, scene_rec_marks },
    { "rec-no-card", 1500, scene_rec_no_card },
    { "rec-error", 2500, scene_rec_error },
    { "ota-receive", 1200, scene_ota_receive },
    { "ota-ready", 1200, scene_ota_ready },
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
