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
int diag_esp_print_power(bool json);

#ifdef __cplusplus
}
#endif
