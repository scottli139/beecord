#pragma once

#include <stdbool.h>

#include "buzz_server.h"
#include "esp_err.h"
#include "fw_update.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*business_idle)(void);
} buzz_fw_hooks_t;

esp_err_t buzz_fw_init(const buzz_fw_hooks_t *hooks);
int buzz_fw_control(void *ctx, const buzz_frame_t *req, uint8_t *resp, size_t resp_cap,
                    int *err_code, const char **err_msg);
int buzz_fw_chunk(void *ctx, const buzz_frame_t *req, uint8_t *resp, size_t resp_cap,
                  int *err_code, const char **err_msg);
void buzz_fw_disconnect(void);
bool buzz_fw_busy(void);
void buzz_fw_info_json(char *out, size_t cap);
fw_update_t *buzz_fw_context(void);

#ifdef __cplusplus
}
#endif
