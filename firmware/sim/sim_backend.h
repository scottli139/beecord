// 宿主仿真假后端（sim_backend.h）：以依赖注入提供 RTC/电量/存储/录音/BLE/文件
// 列表状态，并实现固件 UI 依赖的服务 API（buzz_cmds/buzz_recorder/rtc_pcf/
// buzz_sdcard/beep/buzz_ble 的宿主替身）。不触碰真实录音库、TF 卡与业务协议。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "audio/buzz_recorder.h"
#include "device_model.h"
#include "ota/fw_update.h"

#ifdef __cplusplus
extern "C" {
#endif

// 初始化默认状态（桌面常态基线）并发布首份快照；建后台 1s/传输定时器。
// 在 lv_init 之后、ui_init 之前调用。
void sim_backend_init(void);

// 重置为桌面常态基线（24 条录音、已对时、68% 电量、卡挂载、BLE 关闭）；
// 场景装配前调用（不重建定时器）。
void sim_backend_reset(void);

// 无头冻结：RTC 不走字、窗口倒计时/传输动画/格式化完成不推进（截图确定性）
void sim_backend_set_frozen(bool frozen);
bool sim_backend_frozen(void);

// ---------- 场景装配 ----------
// 可写快照（改完调 sim_backend_commit 发布）
device_snapshot_t *sim_backend_edit(void);
void sim_backend_commit(void);
void sim_backend_set_storage(device_storage_state_t state);
void sim_backend_set_rec(buzz_rec_state_t state, uint32_t elapsed_ms,
                         const uint32_t *marks, uint32_t mark_count);
void sim_backend_add_file(const char *id, uint32_t size, uint32_t duration_ms,
                          bool synced);
void sim_backend_clear_files(void);
void sim_backend_notice(device_notice_t notice);
void sim_backend_invalidate_rtc(void); // RTC 无效（未对时场景）
// 无头断言用：假后端当前录音状态/标记数（--expect-rec/--expect-marks）
buzz_rec_state_t sim_backend_rec_state(void);
uint32_t sim_backend_rec_mark_count(void);
// 经真实事件回调路径注入 recorder 事件（写错误等会话事件场景）
void sim_backend_rec_emit(buzz_rec_evt_t evt, const char *message, int32_t value);
// 电量注入：与 power_axp 同一 UI_MSG_SRC_PWR 消息路径（含低电事件位）
void sim_backend_set_power(uint8_t pct, bool charging);
void sim_backend_set_ota(fw_update_state_t state, uint32_t offset);
// 仿真注入：下一次格式化以失败完成（操作流回归的失败路径；仅仿真侧）
void sim_backend_set_format_fail(bool fail);
// 仿真注入：格式化即时完成（FORMATTING 与终态落在同一渲染泵周期，
// 覆盖"泵错过 FORMATTING 窗口"的确认层收敛路径；仅仿真侧）
void sim_backend_set_format_instant(bool instant);

#ifdef BEECORD_HAS_MED
// P3 外观主题持久化仿真（仅 2.16 桌面 sim）：预置 NVS 持久态、注入写失败、读取持久态。
void sim_backend_seed_saved_theme(uint8_t theme_id); // 1=暖瓷 2=石墨
void sim_backend_set_theme_save_fail(bool fail);
uint8_t sim_backend_saved_theme(void);
#endif

// Mac 环境模拟（交互模式键盘触发；语义对齐原型评审面板）
void sim_backend_mac_connect(void);
void sim_backend_mac_sync(void);

#ifdef BEECORD_HAS_MED
// ---------- 用药提醒仿真镜像（W1 T2.8；仅 2.16 桌面 sim 编译）----------
// 独立 med 子通道快照（与 device_model_med_publish 同一路径）+ 时间/录音注入。
void sim_backend_med_reset(void);
med_snapshot_t *sim_backend_med_edit(void);
void sim_backend_med_commit(void);
void sim_backend_set_med_plan(bool has_plan, uint32_t plan_version);
void sim_backend_set_med_time(bool valid, bool suspect);
void sim_backend_set_med_prompt(int slot_index, bool active);
void sim_backend_set_med_unsaved(uint32_t count);
#endif

uint32_t sim_backend_beep_count(void); // 进程启动以来 beep_play/beep_play_tone 调用次数

#ifdef __cplusplus
}
#endif
