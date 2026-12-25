// Beecord 2.16 桌面外壳（desk_shell.h）。
// 职责：主屏页面容器 + 固定底部五项导航（桌面/录音/小组件/同步/设置）+ 页面切换 +
// 电源状态存取 + 页头/状态栏共享助手。布局依据 ux-desktop-2.16.md §3/§6。
// 线程约定：所有 lv_* 调用须持有 board_display_lock（与手表一致）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device_model.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DESK_PAGE_HOME = 0,
    DESK_PAGE_LIST,
    DESK_PAGE_WIDGETS, // 小组件（W1 吃药打卡入口）
    DESK_PAGE_MED,     // 吃药打卡二级页；导航高亮归小组件
    DESK_PAGE_SYNC,
    DESK_PAGE_SETTINGS,
    DESK_PAGE_ABOUT, // 设置二级页；导航高亮仍归设置
    DESK_PAGE_APPEARANCE, // 设置二级页（P3 外观）；导航高亮仍归设置
    DESK_PAGE_HANOI,   // 汉诺塔二级页（2.16）；导航高亮归小组件
    DESK_PAGE_METRONOME, // W5 节拍器二级页（仅 2.16 BEECORD_HAS_METRONOME）；导航高亮归小组件
    DESK_PAGE_PWR,       // W2 电源与诊断主页（仅 2.16 BEECORD_HAS_PWR_WIDGET）；导航高亮归小组件
    DESK_PAGE_PWR_REVIEW, // W2 异常复盘详情；导航高亮归小组件
    DESK_PAGE_PWR_TEST,   // W2 待机体检；导航高亮归小组件
    DESK_PAGE_PWR_EXPORT, // W2 诊断导出（来源为设置时高亮设置，否则小组件）
    DESK_PAGE_COUNT,
} desk_page_t;

// 在主屏上建页面容器与底部导航，并创建各页面内容（ui_init 流程调用一次）
void desk_shell_create(lv_obj_t *screen);

// 页面切换（导航点击/ PWR 双击回桌面）；about 归设置高亮
void desk_shell_navigate(desk_page_t page);
void desk_shell_refresh_theme(void); // 集中应用当前页有效主题并保留业务状态
desk_page_t desk_shell_current(void);

// UI 共享只读快照（静态 PSRAM 缓冲）：供页面换肤/点击回读模型，避免在任务栈上
// 拷贝 6KB device_snapshot_t / 2KB med_snapshot_t。仅限持有 board_display_lock
// 的 UI 上下文立即使用，不得保存返回指针跨事件周期。
const device_snapshot_t *desk_shell_device_snapshot(void);
#ifdef BEECORD_HAS_MED
const med_snapshot_t *desk_shell_med_snapshot(void);
#endif

// 电源状态（UI_MSG_SRC_PWR 写入；各页面 render 读取）
void desk_shell_set_power(uint8_t pct, bool charging); // pct=0xFF 未知
uint8_t desk_shell_power_pct(void);
bool desk_shell_power_charging(void);

// 100ms 模型泵分发：各页面 render + 导航态
void desk_shell_render(const device_snapshot_t *snapshot);

// ---------- 共享助手 ----------
void desk_page_head_apply_theme(lv_obj_t *head); // 统一页头字号、高度与语义色
// 页头（h48：左标题 18/600 + 可选副标题计数；右 meta "68% · BLE 关闭"），返回 meta 标签
lv_obj_t *desk_page_head_create(lv_obj_t *page, const char *title, lv_obj_t **subtitle_out);
void desk_page_head_set_meta(lv_obj_t *meta, const device_snapshot_t *snapshot);

// 状态栏 BLE 文案：off/error→"BLE"，窗口→"BLE 可连接"，连接/下载/待确认→"BLE 已连接"
const char *desk_ble_status_text(const device_snapshot_t *snapshot);
// 页头 meta 的 BLE 开关归并：off/error→false，其余→true
bool desk_ble_is_on(const device_snapshot_t *snapshot);

#ifndef ESP_PLATFORM
// 仿真只读观测（不进目标固件）
int desk_shell_sim_nav_active_index(void);
lv_obj_t *desk_shell_sim_nav_item_obj(uint8_t index);
#endif

#ifdef __cplusplus
}
#endif
