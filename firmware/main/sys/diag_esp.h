#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "sys/diag_history.h"
#include "sys/diag_power.h"

esp_err_t diag_esp_init(void);
esp_err_t diag_esp_record_boot(void);
void diag_esp_fill_power_sample(diag_power_sample_t *sample);
int diag_esp_record_power(diag_power_sample_t *sample);
int diag_esp_record_power_reason(diag_power_sample_t *sample, uint8_t save_reason,
                                 bool force_save);
int diag_esp_flush_power(void);
// 写入一次性预期人为关机标记（须由内部 SRAM 栈任务调用，如电源任务）；启动消费后自动清零
esp_err_t diag_esp_set_expected_poweroff(bool expected);
int diag_esp_print_power(bool json);

// 本次启动 diag_esp_record_boot 是否消费到一次性预期人为关机标记（只读，写于 record_boot 锁内）。
bool diag_esp_expected_poweroff_consumed(void);

// 短锁快照拷贝接口：持 diag_lock 内只做结构体 memcpy，立即解锁；格式化/写卡必须由调用方在锁外进行。
// out 按时间顺序（最旧在前、最新在后）拷入最近 min(count, max_count) 条启动记录，返回实际拷贝条数。
uint32_t diag_esp_copy_boot_history(diag_boot_record_t *out, uint32_t max_count,
                                    uint32_t *out_next_seq, bool *out_save_ok,
                                    uint32_t *out_rejected);

typedef struct {
    bool valid;                 // 槽位 header 有效
    uint8_t current_slot;       // 读取时刻的当前写槽下标
    diag_power_slot_info_t info;
    diag_pmic_config_t config;
    uint32_t count;             // 实际拷贝样本数（<= DIAG_POWER_CAPACITY）
    diag_power_sample_t samples[DIAG_POWER_CAPACITY];
} diag_esp_power_slot_snap_t;

bool diag_esp_copy_power_slot(uint8_t slot, diag_esp_power_slot_snap_t *out);
// 单次短锁内拷贝全部 5 个槽（前 4 历史窗口 + 事故槽），返回拷贝的槽位数（最多 DIAG_POWER_SLOT_COUNT）。
uint32_t diag_esp_copy_all_power_slots(diag_esp_power_slot_snap_t *out_slots, uint32_t max_slots);

typedef struct {
    bool last_save_ok;
    uint32_t save_errors;
    uint32_t rejected;
    uint32_t history_rejected;
    bool history_save_ok;
    uint8_t current_slot;
} diag_esp_store_stats_t;

void diag_esp_get_store_stats(diag_esp_store_stats_t *out);

#ifdef __cplusplus
}
#endif
