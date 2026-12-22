#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "esp_err.h"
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

#ifdef __cplusplus
}
#endif
