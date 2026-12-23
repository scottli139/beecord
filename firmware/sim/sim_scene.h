// 宿主仿真场景装配（sim_scene.h）：无头进入与交互切换。
// 场景表按板型二选一编译：2.16 桌面 = sim_scene.c（核心场景与 OTA 评审状态，
// ux-desktop-2.16.md §7 及 firmware-update.html）；2.06 手表 = sim_scene_watch.c
// （watch.html 录音页评审状态、issue #24 验收场景与 OTA 浮层）。场景只配置假后端状态与 UI 导航/浮层，
// 不复制业务逻辑。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;   // 与原型 ?scene= 参数一致
    uint32_t run_ms;    // 无头渲染时长（虚拟毫秒；电平历史/动画相位确定性）
    void (*setup)(void);
} sim_scene_t;

uint32_t sim_scene_count(void);
const sim_scene_t *sim_scene_at(uint32_t index);
const sim_scene_t *sim_scene_find(const char *name);
// 应用场景：重置后端基线 → 场景增量 → 导航/浮层（ui_init 完成后调用）
void sim_scene_apply(const sim_scene_t *scene);
// 仿真专用：立即触发/关闭真实用药提醒（经 med 快照子通道发布，桌面 sim 使用）
void sim_med_trigger_reminder(bool on);

#ifdef __cplusplus
}
#endif
