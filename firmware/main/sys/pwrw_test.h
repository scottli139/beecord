// W2 待机体检纯逻辑：启动门禁、中断判定、CSV 解析、流式分段固定效应 OLS 斜率与 sidecar JSON。
// 硬件无关（仅 C 标准库），零 esp_* 依赖、零 malloc；规格见 WIDGET_W2_POWER_DIAG_PLAN.md §6、§11。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PWRW_TEST_GATE_MIN_PCT 20u
#define PWRW_TEST_ABORT_LOW_PCT 15u
#define PWRW_TEST_MIN_FREE_BYTES ((uint64_t)4u * 1024u * 1024u)
#define PWRW_TEST_SETTLE_MS 60000u
#define PWRW_TEST_MIN_SLOPE_EFF_S 180u
#define PWRW_TEST_MIN_SEG_POINTS 30u
#define PWRW_TEST_MIN_SEG_SPAN_MS 25000u
#define PWRW_TEST_FIT_MAX_GAP_MS 2000u
#define PWRW_TEST_VBUS_ABORT_STREAK 2u
#define PWRW_TEST_VBUS_FLAG 0x20u
#define PWRW_TEST_VBAT_MIN_VALID_MV 3000u
#define PWRW_TEST_VBAT_MAX_VALID_MV 4500u
#define PWRW_TEST_NAME_BUF_CAP 24u

typedef enum {
    PWRW_TEST_BLOCK_OK = 0,
    PWRW_TEST_BLOCK_VBUS,          // G1：VBUS 未确认断开或仍插着 USB
    PWRW_TEST_BLOCK_REC,           // G2：录音忙/起停中
    PWRW_TEST_BLOCK_FW,            // G3：OTA 固件更新忙
    PWRW_TEST_BLOCK_EXPORT,        // G3：诊断导出运行中
    PWRW_TEST_BLOCK_SLOG,          // G3：串口/UI pslog 曲线记录中
    PWRW_TEST_BLOCK_FORMAT,        // G3：存储格式化中
    PWRW_TEST_BLOCK_METRONOME,     // G4：节拍器运行中
    PWRW_TEST_BLOCK_SD,            // G5：TF 未挂载或剩余空间 <4MB
    PWRW_TEST_BLOCK_PCT_UNKNOWN,   // G6：电量未知
    PWRW_TEST_BLOCK_LOW_PCT        // G6：未充电 pct<20% 或确认低电
} pwrw_test_block_t;

typedef struct {
    bool vbus_sample_ok;
    bool vbus_present;
    bool rec_busy;
    bool fw_busy;
    bool export_busy;
    bool slog_running;
    bool format_busy;
    bool metronome_running;
    bool sd_mounted;
    uint64_t sd_free_bytes;
    bool pct_known;
    uint8_t pct;
    bool power_low_confirmed;
} pwrw_test_gate_in_t;

typedef struct {
    bool med_prompted;             // 由 pwrw_test_med_prompt_detected 事先算出的提醒触发沿
    bool rec_busy;
    uint8_t vbus_good_streak;      // 连续 VBUS_GOOD 采样次数（>=2 才判中途接入 USB）
    bool pct_known;
    uint8_t pct;
    bool charging;
    bool power_low_confirmed;
    bool vlow_confirmed;
    bool fw_busy;
    bool metronome_running;
} pwrw_test_monitor_in_t;

typedef enum {
    PWRW_TEST_RUN = 0,
    PWRW_TEST_ABORT_MED,
    PWRW_TEST_ABORT_REC,
    PWRW_TEST_ABORT_USB,
    PWRW_TEST_ABORT_LOW,
    PWRW_TEST_ABORT_FW,
    PWRW_TEST_ABORT_METRO
} pwrw_test_abort_t;

typedef enum {
    PWRW_TEST_STATUS_DONE = 0,   // "done"（自然到时跑满）
    PWRW_TEST_STATUS_EARLY,      // "early"（用户主动提前结束）
    PWRW_TEST_STATUS_ABORTED     // "aborted"（自动中断）
} pwrw_test_status_t;

typedef enum {
    PWRW_TEST_REASON_DURATION = 0,
    PWRW_TEST_REASON_USER_EARLY,
    PWRW_TEST_REASON_MED,
    PWRW_TEST_REASON_USB,
    PWRW_TEST_REASON_REC,
    PWRW_TEST_REASON_LOW,
    PWRW_TEST_REASON_FW,
    PWRW_TEST_REASON_METRO,
    PWRW_TEST_REASON_SD_IO
} pwrw_test_reason_t;

typedef enum {
    PWRW_TEST_BADGE_COMPLETE = 0,
    PWRW_TEST_BADGE_REF_VALID,
    PWRW_TEST_BADGE_REF_EARLY,
    PWRW_TEST_BADGE_INSUFFICIENT
} pwrw_test_badge_t;

typedef struct {
    uint32_t t_ms;
    uint32_t up_ms;
    uint8_t st1;
    uint8_t st2;
    uint32_t vbat_mv;
    uint32_t vbus_mv;
    uint32_t vsys_mv;
    uint8_t reg34;
    uint8_t scr_off;
    uint32_t err;
} pwrw_test_row_t;

// 流式分段固定效应 OLS 状态（定长无指针，可直接放 PSRAM/栈；头 15 与末 15 点均值在线维护）。
typedef struct {
    bool any_row;
    uint32_t first_t_ms;
    uint32_t last_t_ms;
    uint32_t rows_total;
    uint32_t rows_skipped;
    // 区间积分时长归属：每行覆盖到下一行的间隔（<=2000ms 有效），末点取前一间隔（无则 1000ms）。
    bool prev_valid;
    bool prev_is_eff;
    bool prev_scr_on;
    uint32_t prev_t_ms;
    uint32_t last_dt_ms;
    uint64_t sum_eff_off_ms;
    uint64_t sum_screen_on_ms;
    uint64_t sum_other_ms;
    // 当前拟合子段（已过滤首 60s 弛豫与非纯电池熄屏点）。
    bool seg_active;
    uint32_t seg_first_ms;
    uint32_t seg_last_ms;
    uint32_t seg_n;
    uint16_t seg_v0;
    double seg_sum_dt;
    double seg_sum_dt2;
    double seg_sum_dv;
    double seg_sum_dtdv;
    uint16_t head15_mv[15];
    uint32_t head15_n;
    uint16_t tail15_mv[15];
    uint32_t tail15_pos;
    uint32_t tail15_count;
    uint32_t tail15_sum;
    // 达标子段汇总与首末参考电压。
    double s_tt;
    double s_tv;
    uint32_t fit_seg_count;
    uint32_t segments_dropped;
    bool ref_done;
    uint16_t ref_start_mv;
    uint16_t ref_end_mv;
} pwrw_test_analyzer_t;

typedef struct {
    uint32_t requested_duration_s;
    uint32_t elapsed_s;                // total_s（首尾数据行跨度秒数）
    uint32_t effective_screen_off_s;
    uint32_t screen_on_s;
    uint32_t ratio_pct;
    uint32_t removed_segments_count;
    bool has_slope;
    double slope_mv_per_min;           // 负值表示电压下降；has_slope=false 时无意义
    bool vbat_refs_valid;
    uint16_t vbat_ref_start_mv;
    uint16_t vbat_ref_end_mv;
    int32_t delta_mv;
    int32_t pct_start;                 // -1 表示无效
    int32_t pct_end;
    pwrw_test_badge_t badge;
} pwrw_test_report_t;

typedef struct {
    const char *csv_file;
    const char *fw_version;
    uint32_t fw_build;
    uint32_t boot_seq;
    pwrw_test_status_t status;
    pwrw_test_reason_t reason;
    uint32_t requested_duration_s;
    uint32_t elapsed_s;
    uint32_t effective_screen_off_s;
    uint32_t screen_on_s;
    uint32_t removed_segments_count;
    int32_t pct_start;
    int32_t pct_end;
    int32_t vbat_ref_start_mv;         // 无效传 -1
    int32_t vbat_ref_end_mv;           // 无效传 -1
    bool has_slope;
    double slope_mv_per_min;
    int64_t start_rtc_epoch_s;
    bool start_rtc_valid;
} pwrw_test_sidecar_in_t;

// 门禁与时长档位（仅允许 5/10/20 分钟三档，返回秒或 0）。
pwrw_test_block_t pwrw_test_gate_check(const pwrw_test_gate_in_t *in);
bool pwrw_test_duration_min_valid(uint32_t dur_min);
uint32_t pwrw_test_duration_to_sec(uint32_t dur_min);

// 中断判定与提醒沿检测（med 优先级最高；USB 需连续 2 次确认）。
pwrw_test_abort_t pwrw_test_abort_check(const pwrw_test_monitor_in_t *in);
bool pwrw_test_med_prompt_detected(const uint8_t *prev_counts, uint8_t prev_count,
                                   const uint8_t *cur_counts, uint8_t cur_count);
const char *pwrw_test_reason_key(pwrw_test_reason_t reason);
const char *pwrw_test_status_key(pwrw_test_status_t status);

// CSV 单行解析：0=数据行成功；1=空行/表头/注释行（跳过）；-1=非法或截断行（跳过）。
int pwrw_test_parse_csv_line(const char *line, pwrw_test_row_t *out);

// 体检文件名生成：name 为 "W2T_%04u"（4 位序号 0000..9999），full_path=false 返回纯 name。
int pwrw_test_make_name(uint32_t seq, char *name_out, size_t name_cap);
int pwrw_test_make_csv_filename(uint32_t seq, char *file_out, size_t file_cap);
int pwrw_test_make_json_filename(uint32_t seq, char *file_out, size_t file_cap);

// 流式分析器：init 后逐行 feed_row（可直接喂解析后的 pwrw_test_row_t），最后 finish。
void pwrw_test_analyzer_init(pwrw_test_analyzer_t *acc);
void pwrw_test_analyzer_feed_row(pwrw_test_analyzer_t *acc, const pwrw_test_row_t *row);
int pwrw_test_analyzer_finish(pwrw_test_analyzer_t *acc, uint32_t requested_duration_s,
                              pwrw_test_status_t status, int32_t pct_start, int32_t pct_end,
                              pwrw_test_report_t *out);
pwrw_test_badge_t pwrw_test_badge_for(pwrw_test_status_t status, bool has_slope, uint32_t lit_s);

// 便捷完整 CSV 文本分析（按 '\n' 切行，末尾无换行最后一行也尝试解析；pct_start/pct_end 传 -1 表示未知）。
int pwrw_test_analyze_csv_text(const char *csv, uint32_t requested_duration_s,
                               pwrw_test_status_t status, int32_t pct_start, int32_t pct_end,
                               pwrw_test_report_t *out);

// sidecar JSON 生成：成功 0；容量不足/NULL -1；csv_file 含非白名单字符 -2。
int pwrw_test_build_sidecar_json(const pwrw_test_sidecar_in_t *in, char *out, size_t cap);

// sidecar JSON 解析结果（与 pwrw_test_build_sidecar_json 对称；纯数据无 esp_* 依赖）。
typedef struct {
    char csv_file[24];
    char fw_version[32];
    uint32_t fw_build;
    uint32_t boot_seq;
    pwrw_test_status_t status;
    pwrw_test_reason_t reason;
    uint32_t requested_duration_s;
    uint32_t elapsed_s;
    uint32_t effective_screen_off_s;
    uint32_t screen_on_s;
    uint32_t removed_segments_count;
    int32_t pct_start;
    int32_t pct_end;
    int32_t vbat_ref_start_mv;         // 无效 -1
    int32_t vbat_ref_end_mv;           // 无效 -1
    bool has_slope;
    double slope_mv_per_min;           // 由 slopeMvPerMinMilli/1000.0 还原（量化一致）
    int64_t start_rtc_epoch_s;
    bool start_rtc_valid;
} pwrw_test_sidecar_data_t;

// 报告统一口径规范化：斜率量化到 0.001 mV/min（与 sidecar milli 存储往返逐位一致）、
// 有效熄屏比例按秒字段重算、参考电压差值重算；不改 badge（badge 由含 status 的调用方计算）。
void pwrw_test_report_canonicalize(pwrw_test_report_t *r);

// 由 sidecar 数据重建 canonical 报告（badge 用 pwrw_test_badge_for(in->status,...) 重算）。
void pwrw_test_sidecar_to_report(const pwrw_test_sidecar_data_t *in, pwrw_test_report_t *out);

// 解析本模块生成的 sidecar JSON：严格校验全部 19 个键唯一、类型/分隔符/范围/一致性合法，
// schemaVersion 必须为 1，csvFile 必须是 PL_W2T_NNNN.CSV 且与后续扫描序号可核对。
// 成功返回 0；任何缺失/重复键、畸形/转义字符串/尾随垃圾/越界或矛盾字段返回负值并清零 *out。
int pwrw_test_parse_sidecar_json(const char *json, pwrw_test_sidecar_data_t *out);

// 严格识别体检文件名 PL_W2T_NNNN.CSV（15 字符）或 PL_W2T_NNNN.json（16 字符）：
// 成功 0 并输出 0000..9999 序号与是否 .json；其他名字/小写后缀/路径分隔符/长度不符返回 -1。
int pwrw_test_parse_pl_w2t_filename(const char *filename, uint32_t *seq_out, bool *is_json_out);

// 斜率展示文本统一格式化：有斜率 "%s%.2f mV/min"（正带 +、负不带多余 0，消除 -0.00），无斜率 "--"。
// 成功返回写入字符数（不含 NUL），参数无效返回 0。
size_t pwrw_test_format_slope_text(const pwrw_test_report_t *r, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
