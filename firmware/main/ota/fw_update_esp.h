#pragma once

#include "esp_err.h"
#include "fw_update.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t fw_update_esp_init(fw_update_t *s,
                             bool (*business_idle)(void *ctx),
                             bool (*power_ready)(void *ctx));
const fw_update_config_t *fw_update_esp_config(void);
esp_err_t fw_update_esp_schedule_restart(void);

#ifdef __cplusplus
}
#endif
