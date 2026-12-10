// 宿主仿真键盘映射实现（sim_keys.c）。
// 语义键经 UI_MSG_SRC_KEY 投递（与 keyd 实机事件同一入口）；场景/ Mac 模拟为
// 仿真专用快捷键，不进入固件。
#include "sim_keys.h"

#include <stdio.h>

#include "board_config.h"
#include "sim_backend.h"
#include "sim_scene.h"
#include "sys/keyd.h"
#include "ui_task.h"

static uint32_t s_scene_index;

// 录音语义键：2.16 = KEY3 候选录音键；2.06 = BOOT 功能键
#ifdef BOARD_UI_FORM_WATCH
#define BOARD_SIM_REC_KEY KEYD_KEY_BOOT
#else
#define BOARD_SIM_REC_KEY KEYD_KEY_KEY3
#endif

void sim_keys_set_scene_index(uint32_t index)
{
    s_scene_index = index;
}

static void post_key(keyd_key_id_t key, keyd_event_t ev)
{
    const ui_msg_t msg = { .src = UI_MSG_SRC_KEY, .code = (int32_t)key, .value = (int32_t)ev };
    (void)ui_msg_post(&msg);
}

static void apply_scene_at(uint32_t index)
{
    const sim_scene_t *scene = sim_scene_at(index);
    if (scene == NULL) {
        return;
    }
    s_scene_index = index;
    sim_scene_apply(scene);
    printf("[sim] scene -> %s\n", scene->name);
}

static void on_key(lv_event_t *e)
{
    lv_indev_t *indev = (lv_indev_t *)lv_event_get_target(e);
    const uint32_t key = lv_indev_get_key(indev);
    switch (key) {
    // 候选实体键：2.16 = KEY3 录音键（仅仿真语义；实机业务映射未启用）；2.06 = BOOT 功能键
    case '1':
        post_key(BOARD_SIM_REC_KEY, KEYD_EVENT_CLICK);
        break;
    case '2':
        post_key(BOARD_SIM_REC_KEY, KEYD_EVENT_DOUBLE_CLICK);
        break;
    case '3':
        post_key(BOARD_SIM_REC_KEY, KEYD_EVENT_LONG_PRESS_1_5S);
        break;
    case '4':
        post_key(KEYD_KEY_PWR, KEYD_EVENT_CLICK);
        break;
    case '5':
        post_key(KEYD_KEY_PWR, KEYD_EVENT_DOUBLE_CLICK);
        break;
    case '6':
        post_key(KEYD_KEY_PWR, KEYD_EVENT_LONG_PRESS_4_5S);
        break;
    case '7':
        post_key(KEYD_KEY_BOOT, KEYD_EVENT_CLICK); // BOOT：桌面保留无业务；手表=功能键（同 '1'）
        break;
    // Mac 环境模拟（对齐原型评审面板）
    case 'c':
        sim_backend_mac_connect();
        break;
    case 's':
        sim_backend_mac_sync();
        break;
    // 场景切换
    case '[':
        apply_scene_at(s_scene_index == 0 ? sim_scene_count() - 1u : s_scene_index - 1u);
        break;
    case ']':
        apply_scene_at((s_scene_index + 1u) % sim_scene_count());
        break;
    case 'r':
        apply_scene_at(s_scene_index);
        break;
    default:
        break;
    }
}

void sim_keys_init(lv_indev_t *kbd_indev)
{
    if (kbd_indev == NULL) {
        return;
    }
    lv_indev_add_event_cb(kbd_indev, on_key, LV_EVENT_KEY, NULL);
}
