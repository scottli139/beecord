#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FW_UPDATE_BOARD_ID_CAP 32u
#define FW_UPDATE_VERSION_CAP 32u
#define FW_UPDATE_SCHEMA_CAP 16u
#define FW_UPDATE_SLOT_CAP 16u
#define FW_UPDATE_SHA256_LEN 32u
#define FW_UPDATE_HEADER_CAP 512u
#define FW_UPDATE_MAX_CHUNK 224u
#define FW_UPDATE_SCHEMA_AB_V1 "ab-v1"
#define FW_UPDATE_SCHEMA_FACTORY_V1 "factory-v1"

typedef enum {
    FW_UPDATE_STATE_UNSUPPORTED = 0,
    FW_UPDATE_STATE_IDLE,
    FW_UPDATE_STATE_RECEIVING,
    FW_UPDATE_STATE_PAUSED,
    FW_UPDATE_STATE_VERIFYING,
    FW_UPDATE_STATE_READY,
    FW_UPDATE_STATE_PENDING_VERIFY,
    FW_UPDATE_STATE_ROLLED_BACK,
    FW_UPDATE_STATE_ERROR,
} fw_update_state_t;

typedef enum {
    FW_UPDATE_OK = 0,
    FW_UPDATE_ERR_BAD_REQUEST = 4000,
    FW_UPDATE_ERR_UNSUPPORTED = 4003,
    FW_UPDATE_ERR_BUSY = 4009,
    FW_UPDATE_ERR_WRONG_BOARD = 4401,
    FW_UPDATE_ERR_BAD_LAYOUT = 4402,
    FW_UPDATE_ERR_INVALID_IMAGE = 4403,
    FW_UPDATE_ERR_LOW_BATTERY = 4404,
    FW_UPDATE_ERR_INVALID_STATE = 4405,
    FW_UPDATE_ERR_HASH_MISMATCH = 4406,
    FW_UPDATE_ERR_SIGNATURE_INVALID = 4407,
    FW_UPDATE_ERR_NOT_READY = 4408,
    FW_UPDATE_ERR_VERSION_REJECTED = 4409,
    FW_UPDATE_ERR_RESUME = 4410,
    FW_UPDATE_ERR_SELF_TEST = 4411,
    FW_UPDATE_ERR_STORAGE = 4500,
    FW_UPDATE_ERR_INTERNAL = 4999,
} fw_update_error_t;

typedef struct {
    char board_id[FW_UPDATE_BOARD_ID_CAP];
    char version[FW_UPDATE_VERSION_CAP];
    char schema[FW_UPDATE_SCHEMA_CAP];
    uint32_t build;
    uint32_t size;
    uint8_t sha256[FW_UPDATE_SHA256_LEN];
    bool allow_same_build;
} fw_update_metadata_t;

typedef struct {
    bool supported;
    const char *board_id;
    const char *schema;
    const char *project_name;
    uint32_t current_build;
    uint32_t max_image_size;
    size_t inspect_size;
} fw_update_config_t;

typedef struct {
    bool available;
    fw_update_metadata_t metadata;
    uint32_t next_offset;
    char target_slot[FW_UPDATE_SLOT_CAP];
} fw_update_restore_t;

typedef struct fw_update_t fw_update_t;
typedef struct {
    void *ctx;
    bool (*business_idle)(void *ctx);
    bool (*power_ready)(void *ctx);
    fw_update_error_t (*begin)(fw_update_t *s, uint32_t offset);
    fw_update_error_t (*inspect)(fw_update_t *s, const uint8_t *data, size_t len);
    fw_update_error_t (*write)(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len);
    fw_update_error_t (*end)(fw_update_t *s);
    fw_update_error_t (*apply)(fw_update_t *s);
    void (*abort)(void *ctx);
    void (*checkpoint)(fw_update_t *s, uint32_t offset);
    const char *(*active_slot)(void *ctx);
    const char *(*target_slot)(void *ctx);
    bool (*pending_verify)(void *ctx);
    fw_update_error_t (*mark_valid)(void *ctx);
    fw_update_error_t (*mark_invalid)(void *ctx);
} fw_update_io_t;

struct fw_update_t {
    fw_update_config_t config;
    fw_update_io_t io;
    fw_update_metadata_t image;
    fw_update_state_t state;
    fw_update_error_t last_error;
    uint32_t next_offset;
    char target_slot[FW_UPDATE_SLOT_CAP];
    uint8_t header[FW_UPDATE_HEADER_CAP];
    size_t header_len;
    bool resume_required;
    bool session_open;
};

fw_update_error_t fw_update_init(fw_update_t *s, const fw_update_config_t *config,
                                 const fw_update_io_t *io, const fw_update_restore_t *restore);
fw_update_error_t fw_update_begin(fw_update_t *s, const fw_update_metadata_t *metadata);
fw_update_error_t fw_update_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len);
fw_update_error_t fw_update_end(fw_update_t *s);
fw_update_error_t fw_update_apply(fw_update_t *s);
fw_update_error_t fw_update_abort(fw_update_t *s);
void fw_update_pause(fw_update_t *s);
fw_update_error_t fw_update_complete_health_check(fw_update_t *s, bool passed);
void fw_update_note_rollback(fw_update_t *s);

const fw_update_metadata_t *fw_update_metadata(const fw_update_t *s);
fw_update_state_t fw_update_state(const fw_update_t *s);
fw_update_error_t fw_update_last_error(const fw_update_t *s);
uint32_t fw_update_next_offset(const fw_update_t *s);
const char *fw_update_target_slot(const fw_update_t *s);
const char *fw_update_active_slot(const fw_update_t *s);
const char *fw_update_state_name(fw_update_state_t state);
const char *fw_update_error_name(fw_update_error_t error);
bool fw_update_busy(const fw_update_t *s);

#ifdef __cplusplus
}
#endif
