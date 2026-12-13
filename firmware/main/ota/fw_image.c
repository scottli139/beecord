#include "fw_image.h"

#include <string.h>

#define FW_IMAGE_MAGIC 0xE9u
#define FW_IMAGE_DESC_MAGIC 0xABCD5432u
#define FW_IMAGE_DESC_OFFSET 32u
#ifdef ESP_PLATFORM
#include "esp_app_desc.h"
#endif

#define FW_IMAGE_VERSION_OFFSET 48u
#define FW_IMAGE_PROJECT_OFFSET 80u

#ifdef ESP_PLATFORM
_Static_assert(FW_IMAGE_VERSION_OFFSET == FW_IMAGE_DESC_OFFSET + offsetof(esp_app_desc_t, version),
               "ESP app version offset");
_Static_assert(FW_IMAGE_PROJECT_OFFSET == FW_IMAGE_DESC_OFFSET + offsetof(esp_app_desc_t, project_name),
               "ESP app project offset");
#endif

static uint32_t read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

fw_update_error_t fw_image_inspect(const uint8_t *data, size_t len,
                                   const char *project_name, const char *version)
{
    if (data == NULL || project_name == NULL || version == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (len < FW_UPDATE_IMAGE_HEADER_LEN || data[0] != FW_IMAGE_MAGIC ||
        read_le32(data + FW_IMAGE_DESC_OFFSET) != FW_IMAGE_DESC_MAGIC) {
        return FW_UPDATE_ERR_INVALID_IMAGE;
    }
    if (strncmp((const char *)data + FW_IMAGE_PROJECT_OFFSET, project_name, 32) != 0) {
        return FW_UPDATE_ERR_WRONG_BOARD;
    }
    if (strncmp((const char *)data + FW_IMAGE_VERSION_OFFSET, version, 32) != 0) {
        return FW_UPDATE_ERR_VERSION_REJECTED;
    }
    return FW_UPDATE_OK;
}
