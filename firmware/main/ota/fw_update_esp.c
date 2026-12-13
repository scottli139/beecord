#include "fw_update_esp.h"

#include <stdio.h>
#include <string.h>

#include "fw_image.h"

#include "crc16.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_secure_boot.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "fw_version.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

#define FW_UPDATE_NVS_NAMESPACE "fwupdate"
#define FW_UPDATE_JOURNAL_KEY "journal"
#define FW_UPDATE_BOOTFAIL_KEY "bootfail"
#define FW_UPDATE_JOURNAL_MAGIC 0x42465731u
#define FW_UPDATE_JOURNAL_FORMAT 1u
#define FW_UPDATE_CHECKPOINT_STEP 16384u

static const char *TAG = "fw_update";

typedef struct {
    uint32_t magic;
    uint16_t format;
    uint16_t crc;
    fw_update_metadata_t metadata;
    uint32_t next_offset;
    char target_slot[FW_UPDATE_SLOT_CAP];
} fw_journal_t;

typedef struct {
    const esp_partition_t *running;
    const esp_partition_t *target;
    esp_ota_handle_t handle;
    mbedtls_sha256_context sha;
    bool open;
    uint32_t committed;
    uint32_t saved_offset;
    esp_timer_handle_t reboot_timer;
    fw_journal_t journal;
} fw_esp_ctx_t;

static fw_esp_ctx_t s_esp;
static fw_update_config_t s_config;
static fw_update_io_t s_io;
static fw_update_restore_t s_restore;

static uint16_t journal_crc(const fw_journal_t *journal)
{
    return buzz_crc16((const uint8_t *)journal + offsetof(fw_journal_t, metadata),
                      sizeof(*journal) - offsetof(fw_journal_t, metadata));
}

static void journal_clear(void)
{
    nvs_handle_t handle;
    if (nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        (void)nvs_erase_key(handle, FW_UPDATE_JOURNAL_KEY);
        (void)nvs_commit(handle);
        nvs_close(handle);
    }
    memset(&s_esp.journal, 0, sizeof(s_esp.journal));
    s_esp.saved_offset = UINT32_MAX;
}

static void journal_checkpoint(fw_update_t *s, uint32_t offset)
{
    if (s_esp.target == NULL || offset > s_esp.committed) {
        offset = s_esp.committed;
    }
    if (s_esp.target == NULL) {
        return;
    }
    const bool force = fw_update_state(s) == FW_UPDATE_STATE_PAUSED ||
                       fw_update_state(s) == FW_UPDATE_STATE_READY;
    if (!force && offset == s_esp.saved_offset) {
        return;
    }
    if (!force && offset != 0 && offset != s->image.size &&
        (s_esp.saved_offset == UINT32_MAX || offset < s_esp.saved_offset ||
         offset - s_esp.saved_offset < FW_UPDATE_CHECKPOINT_STEP)) {
        return;
    }
    fw_journal_t journal = {
        .magic = FW_UPDATE_JOURNAL_MAGIC,
        .format = FW_UPDATE_JOURNAL_FORMAT,
        .metadata = s->image,
        .next_offset = offset,
    };
    strncpy(journal.target_slot, s_esp.target->label, sizeof(journal.target_slot) - 1u);
    journal.crc = journal_crc(&journal);
    nvs_handle_t handle;
    esp_err_t rc = nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (rc == ESP_OK) {
        rc = nvs_set_blob(handle, FW_UPDATE_JOURNAL_KEY, &journal, sizeof(journal));
        if (rc == ESP_OK) {
            rc = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "checkpoint save failed: %s", esp_err_to_name(rc));
        return;
    }
    s_esp.journal = journal;
    s_esp.saved_offset = offset;
}

static void journal_load(void)
{
    memset(&s_restore, 0, sizeof(s_restore));
    nvs_handle_t handle;
    if (nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    fw_journal_t journal;
    size_t length = sizeof(journal);
    const esp_err_t rc = nvs_get_blob(handle, FW_UPDATE_JOURNAL_KEY, &journal, &length);
    nvs_close(handle);
    if (rc != ESP_OK || length != sizeof(journal) || journal.magic != FW_UPDATE_JOURNAL_MAGIC ||
        journal.format != FW_UPDATE_JOURNAL_FORMAT || journal.crc != journal_crc(&journal)) {
        return;
    }
    s_esp.journal = journal;
    s_restore.available = true;
    s_restore.metadata = journal.metadata;
    s_restore.next_offset = journal.next_offset;
    snprintf(s_restore.target_slot, sizeof(s_restore.target_slot), "%s", journal.target_slot);
}

static const char *active_slot(void *ctx)
{
    (void)ctx;
    return s_esp.running != NULL ? s_esp.running->label : "factory";
}

static const char *target_slot(void *ctx)
{
    (void)ctx;
    return s_esp.target != NULL ? s_esp.target->label : NULL;
}

static bool pending_verify(void *ctx)
{
    (void)ctx;
    if (s_esp.running == NULL) {
        return false;
    }
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(s_esp.running, &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

static void bootfail_clear(void)
{
    nvs_handle_t handle;
    if (nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        (void)nvs_erase_key(handle, FW_UPDATE_BOOTFAIL_KEY);
        (void)nvs_commit(handle);
        nvs_close(handle);
    }
}

static fw_update_error_t mark_valid(void *ctx)
{
    (void)ctx;
    bootfail_clear();
    return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK ? FW_UPDATE_OK : FW_UPDATE_ERR_INTERNAL;
}

static fw_update_error_t mark_invalid(void *ctx)
{
    (void)ctx;
    nvs_handle_t handle;
    if (nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        (void)nvs_set_str(handle, FW_UPDATE_BOOTFAIL_KEY, "self_test");
        (void)nvs_commit(handle);
        nvs_close(handle);
    }
    return esp_ota_mark_app_invalid_rollback_and_reboot() == ESP_OK ? FW_UPDATE_OK : FW_UPDATE_ERR_INTERNAL;
}

static bool metadata_compatible(const fw_update_metadata_t *a, const fw_update_metadata_t *b)
{
    return strncmp(a->board_id, b->board_id, FW_UPDATE_BOARD_ID_CAP) == 0 &&
           strncmp(a->version, b->version, FW_UPDATE_VERSION_CAP) == 0 &&
           strncmp(a->schema, b->schema, FW_UPDATE_SCHEMA_CAP) == 0 &&
           a->build == b->build && a->size == b->size &&
           memcmp(a->sha256, b->sha256, FW_UPDATE_SHA256_LEN) == 0;
}

static fw_update_error_t inspect_bytes(const fw_update_t *s, const uint8_t *data, size_t len)
{
    return fw_image_inspect(data, len, s->config.project_name, s->image.version);
}

static fw_update_error_t esp_inspect(fw_update_t *s, const uint8_t *data, size_t len)
{
    return inspect_bytes(s, data, len);
}

static fw_update_error_t esp_begin(fw_update_t *s, uint32_t offset)
{
    s_esp.committed = offset;
    if (offset == 0) {
        s_esp.target = esp_ota_get_next_update_partition(NULL);
        if (s_esp.target == NULL || s_esp.target == s_esp.running) {
            return FW_UPDATE_ERR_BAD_LAYOUT;
        }
        if (s->image.size > s_esp.target->size) {
            return FW_UPDATE_ERR_INVALID_IMAGE;
        }
        s_esp.open = false;
        return FW_UPDATE_OK;
    }

    s_esp.target = NULL;
    if (!s_restore.available || !metadata_compatible(&s_restore.metadata, &s->image) ||
        s_restore.next_offset != offset || offset < s->config.inspect_size) {
        return FW_UPDATE_ERR_RESUME;
    }
    const esp_partition_subtype_t subtype = strcmp(s_restore.target_slot, "ota_0") == 0
        ? ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1;
    s_esp.target = esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, NULL);
    if (s_esp.target == NULL || s_esp.target == s_esp.running || offset > s->image.size) {
        return FW_UPDATE_ERR_RESUME;
    }
    uint8_t header[FW_UPDATE_HEADER_CAP];
    if (esp_partition_read(s_esp.target, 0, header, s->config.inspect_size) != ESP_OK ||
        inspect_bytes(s, header, s->config.inspect_size) != FW_UPDATE_OK) {
        return FW_UPDATE_ERR_RESUME;
    }
    const esp_err_t rc = esp_ota_resume(s_esp.target, s->image.size, offset, &s_esp.handle);
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "resume rejected: %s", esp_err_to_name(rc));
        return FW_UPDATE_ERR_RESUME;
    }
    mbedtls_sha256_init(&s_esp.sha);
    if (mbedtls_sha256_starts(&s_esp.sha, 0) != 0) {
        (void)esp_ota_abort(s_esp.handle);
        return FW_UPDATE_ERR_RESUME;
    }
    uint8_t *buffer = heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buffer == NULL) {
        mbedtls_sha256_free(&s_esp.sha);
        (void)esp_ota_abort(s_esp.handle);
        return FW_UPDATE_ERR_RESUME;
    }
    for (uint32_t position = 0; position < offset;) {
        const size_t length = (offset - position > 4096u) ? 4096u : offset - position;
        if (esp_partition_read(s_esp.target, position, buffer, length) != ESP_OK ||
            mbedtls_sha256_update(&s_esp.sha, buffer, length) != 0) {
            heap_caps_free(buffer);
            mbedtls_sha256_free(&s_esp.sha);
            (void)esp_ota_abort(s_esp.handle);
            return FW_UPDATE_ERR_RESUME;
        }
        position += (uint32_t)length;
    }
    heap_caps_free(buffer);
    s_esp.open = true;
    ESP_LOGI(TAG, "resume %s at %lu", s_esp.target->label, (unsigned long)offset);
    return FW_UPDATE_OK;
}

static fw_update_error_t esp_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len)
{
    if (s_esp.target == NULL || offset != s_esp.committed) {
        return FW_UPDATE_ERR_INVALID_STATE;
    }
    if (!s_esp.open) {
        if (offset != 0) {
            return FW_UPDATE_ERR_INVALID_STATE;
        }
        esp_err_t rc = esp_ota_begin(s_esp.target, s->image.size, &s_esp.handle);
        if (rc != ESP_OK) {
            ESP_LOGE(TAG, "OTA begin failed: %s", esp_err_to_name(rc));
            return rc == ESP_ERR_OTA_PARTITION_CONFLICT ? FW_UPDATE_ERR_BAD_LAYOUT : FW_UPDATE_ERR_STORAGE;
        }
        mbedtls_sha256_init(&s_esp.sha);
        if (mbedtls_sha256_starts(&s_esp.sha, 0) != 0) {
            (void)esp_ota_abort(s_esp.handle);
            return FW_UPDATE_ERR_INTERNAL;
        }
        s_esp.open = true;
        ESP_LOGI(TAG, "writing %s, image=%lu", s_esp.target->label, (unsigned long)s->image.size);
    }
    const esp_err_t rc = esp_ota_write(s_esp.handle, data, len);
    if (rc != ESP_OK) {
        return rc == ESP_ERR_OTA_VALIDATE_FAILED ? FW_UPDATE_ERR_INVALID_IMAGE : FW_UPDATE_ERR_STORAGE;
    }
    if (mbedtls_sha256_update(&s_esp.sha, data, len) != 0) {
        return FW_UPDATE_ERR_INTERNAL;
    }
    s_esp.committed += (uint32_t)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t esp_end(fw_update_t *s)
{
    if (!s_esp.open || s_esp.committed != s->image.size) {
        return FW_UPDATE_ERR_INVALID_STATE;
    }
    uint8_t actual[FW_UPDATE_SHA256_LEN];
    const int sha_rc = mbedtls_sha256_finish(&s_esp.sha, actual);
    mbedtls_sha256_free(&s_esp.sha);
    if (sha_rc != 0) {
        (void)esp_ota_abort(s_esp.handle);
        s_esp.open = false;
        return FW_UPDATE_ERR_INTERNAL;
    }
    if (memcmp(actual, s->image.sha256, sizeof(actual)) != 0) {
        (void)esp_ota_abort(s_esp.handle);
        s_esp.open = false;
        return FW_UPDATE_ERR_HASH_MISMATCH;
    }
    const esp_err_t rc = esp_ota_end(s_esp.handle);
    s_esp.open = false;
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "image validation failed: %s", esp_err_to_name(rc));
        return rc == ESP_ERR_OTA_VALIDATE_FAILED ? FW_UPDATE_ERR_SIGNATURE_INVALID : FW_UPDATE_ERR_INVALID_IMAGE;
    }
    ESP_LOGI(TAG, "image and RSA-PSS signature verified for %s", s_esp.target->label);
    return FW_UPDATE_OK;
}

static fw_update_error_t esp_apply(fw_update_t *s)
{
    (void)s;
    if (s_esp.target == NULL) {
        return FW_UPDATE_ERR_NOT_READY;
    }
    const esp_err_t rc = esp_ota_set_boot_partition(s_esp.target);
    if (rc != ESP_OK) {
        return FW_UPDATE_ERR_STORAGE;
    }
    journal_clear();
    ESP_LOGI(TAG, "boot partition selected: %s", s_esp.target->label);
    return FW_UPDATE_OK;
}

static void esp_abort(void *ctx)
{
    (void)ctx;
    if (s_esp.open) {
        mbedtls_sha256_free(&s_esp.sha);
        (void)esp_ota_abort(s_esp.handle);
        s_esp.open = false;
    }
    s_esp.target = NULL;
    s_esp.committed = 0;
    journal_clear();
    bootfail_clear();
}

static void restart_callback(void *arg)
{
    (void)arg;
    esp_restart();
}

esp_err_t fw_update_esp_schedule_restart(void)
{
    if (s_esp.reboot_timer == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_timer_start_once(s_esp.reboot_timer, 500000);
}

esp_err_t fw_update_esp_init(fw_update_t *s,
                             bool (*business_idle)(void *ctx),
                             bool (*power_ready)(void *ctx))
{
    if (s == NULL || s_esp.running != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(&s_esp, 0, sizeof(s_esp));
    s_esp.running = esp_ota_get_running_partition();
    s_esp.saved_offset = UINT32_MAX;
    const esp_timer_create_args_t timer_args = {
        .callback = restart_callback,
        .name = "fw_reboot",
    };
    const esp_err_t timer_rc = esp_timer_create(&timer_args, &s_esp.reboot_timer);
    if (timer_rc != ESP_OK) {
        return timer_rc;
    }
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    bool trusted = false;
#if CONFIG_SECURE_SIGNED_APPS_NO_SECURE_BOOT && CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT && CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    esp_image_sig_public_key_digests_t digests = {0};
    trusted = esp_secure_boot_get_signature_blocks_for_running_app(true, &digests) == ESP_OK &&
              digests.num_digests > 0;
#endif
    s_config = (fw_update_config_t){
        .supported = trusted && next != NULL,
        .board_id = BEECORD_BOARD_ID,
        .schema = next != NULL ? FW_UPDATE_SCHEMA_AB_V1 : FW_UPDATE_SCHEMA_FACTORY_V1,
        .project_name = BEECORD_IMAGE_NAME,
        .current_build = FW_BUILD,
        .max_image_size = next != NULL ? next->size : 0,
        .inspect_size = FW_UPDATE_IMAGE_HEADER_LEN,
    };
    if (s_config.inspect_size > FW_UPDATE_HEADER_CAP) {
        return ESP_ERR_INVALID_STATE;
    }
    s_io = (fw_update_io_t){
        .business_idle = business_idle,
        .power_ready = power_ready,
        .begin = esp_begin,
        .inspect = esp_inspect,
        .write = esp_write,
        .end = esp_end,
        .apply = esp_apply,
        .abort = esp_abort,
        .checkpoint = journal_checkpoint,
        .active_slot = active_slot,
        .target_slot = target_slot,
        .pending_verify = pending_verify,
        .mark_valid = mark_valid,
        .mark_invalid = mark_invalid,
    };
    journal_load();
    const fw_update_error_t rc = fw_update_init(s, &s_config, &s_io, &s_restore);
    if (rc != FW_UPDATE_OK) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_config.supported) {
        ESP_LOGW(TAG, "OTA unavailable: slots=%d, trusted running signature=%d", next != NULL, trusted);
    }
    nvs_handle_t handle;
    if (nvs_open(FW_UPDATE_NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        size_t length = 0;
        const esp_err_t rc_boot = nvs_get_str(handle, FW_UPDATE_BOOTFAIL_KEY, NULL, &length);
        nvs_close(handle);
        if (rc_boot == ESP_OK && fw_update_state(s) != FW_UPDATE_STATE_PENDING_VERIFY) {
            fw_update_note_rollback(s);
        }
    }
    return ESP_OK;
}

const fw_update_config_t *fw_update_esp_config(void)
{
    return &s_config;
}
