// W2 待机体检后端接口（纯 C 类型与声明，无 esp_* 依赖；目标由 pwrw_test_esp.c 实现，
// 桌面 sim 由 sim/pwrw_test_sim.c 提供同名接口供 desk_pwr.c 原样共用）。
// 后台状态机单写者运行在 power_poll_task 1Hz tick；重活（流式读 CSV、OLS 斜率、sidecar 落盘、扫描）
// 全部投递到常驻 diag_worker 串行执行并回填结果，UI/REPL 只做非阻塞请求与只读快照。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sys/pwrw_test.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PWRW_TEST_STAGE_IDLE = 0,       // 说明页空闲（无进行中测量/收尾）
    PWRW_TEST_STAGE_RUNNING = 1,    // pslog 1Hz 采样记录进行中
    PWRW_TEST_STAGE_STOPPING = 2,   // 已发停止请求，等待 pslog 关闭 CSV（含取消/提前/中断停止）
    PWRW_TEST_STAGE_FINALIZING = 3, // pslog 已关闭 CSV，diag_worker 正在流式分析与写 sidecar
    PWRW_TEST_STAGE_REPORT = 4      // 本次报告已就绪（资源已释放，不占测量互斥）
} pwrw_test_stage_t;

typedef struct {
    pwrw_test_report_t report;      // canonical：斜率已量化 milli/1000、ratio/badge/delta 一致
    uint8_t test_status;            // pwrw_test_status_t
    uint8_t reason;                 // pwrw_test_reason_t
    char csv_name[24];
    char json_name[24];
} pwrw_test_report_slot_t;

typedef struct {
    uint32_t version;               // 每次快照发布递增
    uint8_t stage;                  // pwrw_test_stage_t
    uint8_t dur_min;                // 当前/本次测试设定分钟（默认 10）
    bool running;                   // pslog 采样仍在写入（非停止等待）
    bool finishing;                 // 停止等待/收尾分析中（UI 禁用取消与提前结束并提示生成中）
    uint32_t total_s;               // 本次设定总秒数
    uint32_t elapsed_s;             // 运行 RAM 估算已测秒 / 报告精确总秒
    uint32_t remain_s;              // 剩余秒（向上取整，结束时 0）
    uint32_t eff_off_s;             // 运行 RAM 估算熄屏秒 / 报告精确有效熄屏秒
    uint32_t lit_s;                 // 运行 RAM 估算亮屏秒 / 报告精确亮屏秒
    uint16_t vbat_now_mv;           // 当前 1Hz 缓存电压
    uint8_t pct_now;                // 当前表显电量

    pwrw_test_report_slot_t cur;    // stage==REPORT 时的本次报告
    pwrw_test_report_slot_t last;   // 最近有效 sidecar 对应的上次报告缓存（供回看）
    bool has_last_report;           // last 有效（intro 显示「上次体检报告」行）
    char last_slope_text[24];       // last 斜率预格式化（如 "-1.10 mV/min" 或 "--"）
    bool last_incomplete;           // 最新 W2T CSV 无有效同名 sidecar（未完成/可能断电）

    uint32_t report_event_seq;      // 新报告就绪一次性事件计数（UI 停留在体检页时自动切报告）
    uint32_t cancel_event_seq;      // 取消删除已确认完成事件（UI 回 intro 并 toast 已删除）
    uint32_t error_event_seq;       // 异步启动失败/取消未删/停止超时等需提示事件（UI 回 intro toast）
    bool error_is_block;            // true 时 block_code 有效（用统一门禁文案），false 用 error_text
    uint8_t block_code;             // pwrw_test_block_t
    char error_text[96];            // 非门禁类异步错误/保留提示文本
} pwrw_test_esp_status_t;

void pwrw_test_esp_get_status(pwrw_test_esp_status_t *out);
// 快速预检门禁并投递后台启动请求（后台 tick 启动前再做含 FAT 实测空间的硬校验）。
// 返回 PWRW_TEST_BLOCK_OK 表示已受理；否则返回门禁拒绝码且不启动。重复启动请求幂等合并。
pwrw_test_block_t pwrw_test_esp_request_start(uint8_t dur_min);
void pwrw_test_esp_finish_early(void);   // 请求提前结束：保留 CSV 并异步出报告
void pwrw_test_esp_request_cancel(void); // 请求取消删除：确认 pslog 关闭后删 CSV 再发 cancel_event_seq
bool pwrw_test_esp_is_active(void);      // RUNNING/STOPPING/FINALIZING（供导出互斥门禁）

void pwrw_test_esp_tick_1hz(uint32_t boot_seq); // 仅由 pwrw_bridge_tick_1hz 在 power_poll_task 调用（宿主测试直调）

#ifndef ESP_PLATFORM
void pwrw_test_esp_reset_for_test(void); // 仅宿主单测复位模块静态状态；目标固件不编译不导出
#endif

#ifdef __cplusplus
}
#endif
