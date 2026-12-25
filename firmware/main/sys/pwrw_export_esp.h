// W2 全量诊断导出 ESP 后端（仅 2.16 构建，BEECORD_HAS_PWR_WIDGET）：常驻 diag_worker 队列任务写卡。
// LVGL/REPL 只投递非阻塞请求或读状态快照；写卡、fsync、CRC 回读全在内部 SRAM 栈的 diag_worker 中执行。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sys/pwrw_export.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PWRW_EXPORT_ST_IDLE = 0,
    PWRW_EXPORT_ST_QUEUED = 1,        // 已入 diag_worker 队列，尚未开始写
    PWRW_EXPORT_ST_RUNNING = 2,       // 正在写数据文件
    PWRW_EXPORT_ST_DONE = 3,          // manifest.json 已写入 fsync 且全部成功
    PWRW_EXPORT_ST_PARTIAL = 4,       // manifest.json 已写入 fsync，存在单项失败或字段错误
    PWRW_EXPORT_ST_ERROR = 5,         // 门禁开写前未过或 manifest.json 写失败（不冒充完成）
    PWRW_EXPORT_ST_CANCELLED = 6,     // 用户主动取消中断，无 manifest.json
    PWRW_EXPORT_ST_ABORTED_REC = 7    // 录音开始抢占中断，无 manifest.json
} pwrw_export_state_t;

typedef struct {
    int state;
    pwrw_export_gate_t block_gate;   // 最近一次启动门禁拒绝码（PWRW_EXPORT_GATE_OK 表示未拒）
    uint32_t files_done;             // UI 口径分子：已写完且回读一致的数据文件数 +（manifest 成功 ? 1 : 0）
    uint32_t files_total;            // UI 口径分母：预期数据文件数 + 1（manifest.json）
    uint32_t files_succeeded_data;   // 数据文件口径成功数（不含 manifest）
    uint32_t files_expected_data;    // 数据文件口径预期数（不含 manifest）
    bool manifest_written;           // manifest.json 已成功写入 fsync 并关闭
    bool redact_names;               // 本次导出药名/剂量脱敏开关
    bool stalled;                    // >60s 无进度标记（仅提示，不强杀写卡任务）
    char dir_name[56];               // DIAG_* 目录名（未创建时为空串）
    char dir_path[96];               // 完整挂载路径
    int32_t last_error;              // 最近错误码（esp_err_t 或 errno，0 无）
    uint32_t start_uptime_ms;
    uint32_t end_uptime_ms;
    uint32_t duration_ms;            // 完成/结束时总耗时（运行中为当前已耗时）
    uint32_t last_progress_ms;       // 最近一次写/回读进展时刻（ms）
    uint32_t stall_ms;               // 当前距 last_progress_ms 毫秒数
    uint32_t worker_stack_hwm_bytes; // diag_worker 最近一次任务结束后的栈高水位（字节）
    uint32_t progress_pct;           // UI 进度百分比（0..100，按已完成文件数估算，manifest 写完为 100）
    uint32_t total_bytes;            // 已成功落盘数据文件字节合计（manifest 成功后再加 manifest 字节数）
    char failed_file[32];            // 首个回读/写入失败的数据文件名（全成功为空串）
    char fail_reason[48];            // 首个失败文件的机器可读错误码文本（ASCII，UI 亦可按错误码展示）
} pwrw_export_status_t;

// 非阻塞请求启动导出（默认脱敏 redact_names=true）。返回 PWRW_EXPORT_GATE_OK 表示已投递队列，
// 其余枚举值为门禁拒绝原因（导出运行中再点返回 PWRW_EXPORT_GATE_EXPORT_RUNNING，幂等不重复开）。
pwrw_export_gate_t pwrw_export_request_start(bool redact_names);

// 非阻塞请求取消当前/排队中的导出（置原子标志，worker 在下一个分块边界退出，不写 manifest）。
void pwrw_export_request_cancel(void);

// 共享常驻 diag_worker 投递非导出短收尾任务（如体检 CSV 斜率分析与 sidecar 落盘、报告扫描）。
// 与导出在同一 worker 串行执行，互不并发访问 SD；非阻塞投递，队列满或未就绪返回 false。
bool pwrw_diag_worker_post(void (*fn)(void *), void *arg);

// 开录入口抢占通知：置原子录音抢占标志并唤醒检查；开录路径绝不等待导出退出。
void pwrw_export_notify_recording_start(void);

// 实时采集导出启动轻量门禁（SD 挂载/格式化/录音/OTA/BLE 同步/pslog/导出运行中，纯 RAM/原子读不碰 FAT I/O）。
// 剩余空间 >=4MB 硬门禁由 request_start 内尽力查询与 diag_worker 开写前双查（worker 内 esp_vfs_fat_info 权威复核）。
pwrw_export_gate_t pwrw_export_check_gate_now(void);

// 导出是否处于 QUEUED 或 RUNNING（原子读，无锁）。
bool pwrw_export_is_running(void);

void pwrw_export_esp_get_status(pwrw_export_status_t *out);
const char *pwrw_export_state_name(int state);

// 供电源任务 1Hz 调用：仅更新时间差与 stalled 标志（绝不 vTaskDelete 写卡任务）。
void pwrw_export_esp_tick_1hz(void);

#ifdef __cplusplus
}
#endif
