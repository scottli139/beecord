// 宿主仿真键盘映射（sim_keys.h）：SDL 键盘 indev → 语义键消息（KEY3/PWR/BOOT）
// 与场景切换/Mac 环境模拟快捷键。仅交互模式使用。
#pragma once

#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// 接管键盘 indev（LV_EVENT_KEY 钩子）；indev 为 NULL 时空操作
void sim_keys_init(lv_indev_t *kbd_indev);

// 记录当前场景序号（场景循环键 [ / ] 使用）
void sim_keys_set_scene_index(uint32_t index);

#ifdef __cplusplus
}
#endif
