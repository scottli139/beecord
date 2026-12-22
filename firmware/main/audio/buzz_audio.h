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

typedef struct {
    bool hw_open;
    float gain_db;
    uint32_t create_calls;
    uint32_t create_failures;
    uint32_t open_calls;
    uint32_t open_failures;
    uint32_t close_calls;
} buzz_audio_diag_t;

void buzz_audio_get_diag(buzz_audio_diag_t *out);

#ifdef __cplusplus
}
#endif
