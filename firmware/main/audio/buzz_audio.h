// Beecord 音频采集封装（M2）：BSP 双麦（ES7210）初始化与 codec_dev 会话管理。
//
// 初始化序列（BSP 2.0.0 内部惰性完成 I2C/I2S，与官方 05_Spec_Analyzer 同路径）：
//   board_audio_codec_microphone_init() → esp_codec_dev_open(16kHz/16bit/双声道)
//   → esp_codec_dev_set_in_gain(33.0)。
// ES7210 为 I2S Slave，MCLK 由 BSP 供给；双麦默认开 MIC1|MIC2，无需改寄存器。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_codec_dev.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 采集格式（对齐 M3 Opus 终态）：立体声采集，混单声道在写入前由 buzz_recorder 完成
#define BUZZ_AUDIO_SAMPLE_RATE 16000u
#define BUZZ_AUDIO_BITS 16u
#define BUZZ_AUDIO_CHANNELS 2u
// 2.06 实测定案（M2.4 上板扫频）：24dB 偏低、36dB 近讲削顶，33dB 远近兼顾零削顶。
// 2.16 暂复用此候选初值，仍需独立扫频和试听。
// 开机默认麦克风增益（M3 实机标定：36 近距离爆音、33 正常；M5.3 电平标定复确认）。
// NVS 持久化归 M5.4（M5_PLAN §9 登记）；REPL `gain` 命令运行期可覆盖。
#define BUZA_MIC_GAIN_DEFAULT_DB 33.0f
#define BUZZ_AUDIO_IN_GAIN_DB BUZA_MIC_GAIN_DEFAULT_DB // 旧名别名，逐步收敛

// 打开麦克风采集：单例实例（仅首次创建一次，BSP 2.0.1 microphone_init 每次调用都会新建句柄，禁止反复调）
// + esp_codec_dev_open + 恢复最近一次生效输入增益（启动初值 33dB，main 随后以 settings 经 set_in_gain 覆盖）。
// 幂等：已打开时重复调用直接成功不重复 open；open/set_in_gain 任一步失败先 esp_codec_dev_close 回滚，
// 间隔 20ms 限次重试共 3 次，全败返回 ESP_FAIL（不 delete 实例）。
// 成功返回 ESP_OK 且 *out_handle 为常驻同一指针（buzz_recorder 缓存安全）；
// out_handle 为 NULL 返回 ESP_ERR_INVALID_ARG。
esp_err_t buzz_audio_open_mic(esp_codec_dev_handle_t *out_handle);

// 关闭采集（codec close，常驻实例保留，可再次 open 复用且不改变句柄指针）。
esp_err_t buzz_audio_close_mic(esp_codec_dev_handle_t handle);

// 兼容旧接口：实例常驻不删除（esp_codec_dev_delete 既不释放子接口又会使 buzz_recorder 缓存指针悬空），
// 仅执行 close 关闭采集会话。
esp_err_t buzz_audio_deinit_mic(esp_codec_dev_handle_t handle);

// 运行期设置麦克风增益（ES7210 PGA，0~37.5dB，3dB 步进就近取档）并记忆供重开恢复。
// 从未创建实例返回 ESP_ERR_INVALID_STATE；已创建但当前 close 时更新记忆值返回 ESP_OK（下次 open 生效）；
// 超范围返回 ESP_ERR_INVALID_ARG。
esp_err_t buzz_audio_set_in_gain(float db);

// 起录占用引用计数（P1b）：与 close/open 共用同一 s_mic_mux，消灭空闲关麦与起录投递命令之间的 TOCTOU 窗口。
// acquire 成功则 hold_cnt+1（若麦关着则同步重开成功才返回）；失败自动回滚本次 hold 并返回错误码。
esp_err_t buzz_audio_mic_acquire_for_start(void);
void buzz_audio_mic_release_after_start(void);

// 策略麦状态同步执行器（由 lpm_service 在策略锁外周期/档位变更时调用）：
// allow_idle_close=true 时仅在麦开、hold_cnt==0 且无提示音占用(beep_is_busy==false)时执行 close（实例保留）；
// allow_idle_close=false 且 reopen_closed=true 时若麦正处于“被策略空闲关闭”状态则恢复 open；
// allow_idle_close=false 且 reopen_closed=false 时不关也不开（用于熄屏冷却/切档重置窗口避免误重开空闲麦）。
// 返回 true 表示本次发生了关或开切换。
bool buzz_audio_policy_mic_sync(bool allow_idle_close, bool reopen_closed);

void buzz_audio_clear_mic_consec_fails(void);

typedef struct {
    bool hw_open;
    float gain_db;
    uint32_t create_calls;
    uint32_t create_failures;
    uint32_t open_calls;
    uint32_t open_failures;
    uint32_t close_calls;
    uint32_t hold_cnt;
    bool was_idle_closed;
    uint32_t idle_close_calls;
    uint32_t idle_close_errs;
    uint32_t idle_reopens;
    uint32_t open_round_fails_total;
    uint8_t consec_round_fails;
    uint32_t last_open_hw_ms; // 最近一次实际执行硬件 open 流程耗时（含增益恢复；幂等命中已开不计）
    uint32_t max_open_hw_ms;  // 本次启动内实际 open 流程最大耗时
    uint32_t idle_tx_quiesce_ok; // 策略新空闲关麦时同步完成 TX 静默的次数（与 idleClose 对应；已关期周期幂等自清理不重复计数）
} buzz_audio_diag_t;

void buzz_audio_get_diag(buzz_audio_diag_t *out);
void buzz_audio_dump_mic_events(void);

// 麦事件只读拷贝（kind: 1=CLOSE_B 2=CLOSE_E 3=OPEN_B 4=OPEN_OK 5=OPEN_FAIL），按 seq 升序，返回条数。
typedef struct {
    uint32_t seq;
    uint32_t t_ms;
    uint8_t kind;
} buzz_audio_mic_event_t;

uint32_t buzz_audio_copy_mic_events(buzz_audio_mic_event_t *out, uint32_t max_items);

#ifdef __cplusplus
}
#endif
