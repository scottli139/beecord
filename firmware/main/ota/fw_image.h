#pragma once

#include <stddef.h>

#include "fw_update.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FW_UPDATE_IMAGE_HEADER_LEN 288u

fw_update_error_t fw_image_inspect(const uint8_t *data, size_t len,
                                   const char *project_name, const char *version);

#ifdef __cplusplus
}
#endif
