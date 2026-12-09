// Beecord 2.16 桌面模型泵（desk_model.h）：100ms 设备模型快照 → 各页面渲染 +
// 通知 toast。与手表 ui_model 同构，渲染目标为桌面页面。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// 建系统浮层并启动 100ms 渲染泵（ui_init 流程、主屏加载后调用）
void desk_model_start(void);

#ifdef __cplusplus
}
#endif
