#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"

esp_err_t diag_esp_init(void);
esp_err_t diag_esp_record_boot(void);

#ifdef __cplusplus
}
#endif
