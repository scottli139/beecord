// Beecord 2.16 节拍器运行时门面（目标 ESP 与桌面 sim 共用同一 metronome_service 状态机）。
// 线程安全：内部递归互斥锁保护纯 C 服务状态；阻塞等扬声器 close 与系统提示音抢占均不持该锁。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "metronome_model.h"

#ifdef __cplusplus
extern "C" {
#endif

void metronome_app_init(void);
metronome_model_t metronome_app_model(void);

// 非阻塞启动请求（底层 open 在流任务异步执行；若后续打开失败经模型转 AUDIO_ERROR 供页内“重试”）。
metronome_start_result_t metronome_app_start(void);
// 非阻塞停止（模型立即落 STOPPED 并释放保亮持有位；扬声器由流任务在 ~10ms 写切片后自行 close）。
void metronome_app_stop(metronome_stop_reason_t reason);
// 离开详情页收口：若运行中以 LEAVE_PAGE 停（已停则保留原打断原因），并合并写一次脏参数到 NVS。
void metronome_app_leave_page(void);
// 显式触发一次脏参数持久化检查（仅在有未落盘变更时写一次，失败保留脏标记下次重试）。
void metronome_app_flush_on_leave(void);

// 录音优先专用：同步等待扬声器 close 确认（有界 timeout_ms），绝不阻塞录音流程超过上限。
void metronome_app_stop_sync_for_recording(uint32_t timeout_ms);
// screen_pwr 熄屏前钩子：仅当运行中（或流会话仍活跃）以 SCREEN_OFF 有界停止。
void metronome_app_on_screen_turning_off(void);

bool metronome_app_set_bpm(int32_t bpm);
bool metronome_app_adjust_bpm(int32_t delta);
bool metronome_app_set_meter_button(uint8_t lever);
void metronome_app_cycle_vol(void);

bool metronome_app_get_visual(uint64_t now_us, float *out_phase_beats,
                              uint8_t *out_beat_index, float *out_angle_deg);
bool metronome_app_rec_busy(void);
// 无锁原子镜像读取运行态（不取互斥锁、不触发 init，可在电源轮询任务上下文调用）。
bool metronome_app_is_running_atomic(void);
uint32_t metronome_app_store_save_count(void);
void metronome_app_seq_counts(uint64_t *bells, uint64_t *clicks);

#ifndef ESP_PLATFORM
// ---- 仿真测试钩子（不进目标固件符号表） ----
void metronome_app_sim_pump(uint64_t now_us); // 推进假流 open 与 PCM 拉流（驱动音序器拍点环）
void metronome_app_sim_inject_open_fail_once(void);
void metronome_app_sim_beep_preempt(void); // 模拟实际发声的系统提示音抢占（调用方需先判 beep_is_enabled）
uint32_t metronome_app_sim_stream_start_calls(void);
uint32_t metronome_app_sim_opened_count(void);
void metronome_app_sim_set_store_fail(bool fail);
bool metronome_app_sim_has_saved(void);
uint32_t metronome_app_sim_saved_word(void);
void metronome_app_sim_reset(void); // 场景进入前复位模拟存储/计数并恢复默认参数（保留页面生命周期）
#endif

#ifdef __cplusplus
}
#endif
