// 2.16 屏幕方向自动翻转服务（QMI8658 重力判定 + 板级显示/触摸同步翻转）。
// 仅 2.16 固件编译（CMake 按板型选源）；调用点以 BOARD_AUTO_ROTATION 宏保护。
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 在 UI（显示与触摸 indev）就绪后调用：初始化策略与 IMU、落实初始方向、启动后台采样任务
// 并注册 `orient` 诊断命令。IMU 不可用时仍返回 ESP_OK（保留手动 `orient 0|180` 能力），
// 不阻断 UI 启动。内部不长时间持有 LVGL 锁。
esp_err_t orient_service_start(void);

// 熄屏 → 亮屏切换时调用，用于在黑层/dummy draw 保护与 LVGL 锁内把方向同步到当前姿态，
// 使亮屏首帧即方向正确。调用方必须已持有 board_display_lock()，本函数内不再获取 LVGL 锁。
void orient_service_on_screen_wake(void);

// 设置页“自动旋转”开关切换入口：enabled=true 切回 AUTO（由后台采样确认方向），
// enabled=false 立即固定为默认正立方向（inverted=false）。本函数只改策略并应用显示，
// NVS 持久化由调用方在服务任务上下文完成。调用方不得持有 LVGL 锁（内部自取）。
esp_err_t orient_service_set_auto_enabled(bool enabled);

#ifdef __cplusplus
}
#endif
