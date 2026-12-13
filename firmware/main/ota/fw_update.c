#include "fw_update.h"

#include <stdio.h>
#include <string.h>

static fw_update_error_t fail(fw_update_t *s, fw_update_error_t error)
{
    s->last_error = error;
    s->state = FW_UPDATE_STATE_ERROR;
    return error;
}

static fw_update_error_t reject(fw_update_t *s, fw_update_error_t error)
{
    s->last_error = error;
    return error;
}

static bool text_present(const char *text, size_t cap)
{
    return text[0] != '\0' && memchr(text, '\0', cap) != NULL;
}

static bool metadata_same(const fw_update_metadata_t *a, const fw_update_metadata_t *b)
{
    return strncmp(a->board_id, b->board_id, FW_UPDATE_BOARD_ID_CAP) == 0 &&
           strncmp(a->version, b->version, FW_UPDATE_VERSION_CAP) == 0 &&
           strncmp(a->schema, b->schema, FW_UPDATE_SCHEMA_CAP) == 0 &&
           a->build == b->build && a->size == b->size &&
           memcmp(a->sha256, b->sha256, FW_UPDATE_SHA256_LEN) == 0;
}

static fw_update_error_t validate_metadata(const fw_update_t *s,
                                           const fw_update_metadata_t *metadata)
{
    if (!text_present(metadata->board_id, FW_UPDATE_BOARD_ID_CAP) ||
        !text_present(metadata->version, FW_UPDATE_VERSION_CAP) ||
        !text_present(metadata->schema, FW_UPDATE_SCHEMA_CAP)) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (strcmp(metadata->board_id, s->config.board_id) != 0) {
        return FW_UPDATE_ERR_WRONG_BOARD;
    }
    if (strcmp(metadata->schema, s->config.schema) != 0) {
        return FW_UPDATE_ERR_BAD_LAYOUT;
    }
    if (metadata->size < s->config.inspect_size || metadata->size > s->config.max_image_size) {
        return FW_UPDATE_ERR_INVALID_IMAGE;
    }
    if (metadata->build < s->config.current_build ||
        (metadata->build == s->config.current_build && !metadata->allow_same_build)) {
        return FW_UPDATE_ERR_VERSION_REJECTED;
    }
    return FW_UPDATE_OK;
}

static fw_update_error_t start_session(fw_update_t *s)
{
    if (!s->session_open || s->resume_required) {
        fw_update_error_t rc = s->io.begin(s, s->resume_required ? s->next_offset : 0);
        if (rc == FW_UPDATE_ERR_RESUME) {
            s->next_offset = 0;
            s->resume_required = false;
            s->header_len = 0;
            s->session_open = false;
            s->io.abort(s->io.ctx);
            rc = s->io.begin(s, 0);
        }
        if (rc != FW_UPDATE_OK) {
            return fail(s, rc);
        }
        s->session_open = true;
    }
    s->resume_required = false;
    s->state = FW_UPDATE_STATE_RECEIVING;
    s->last_error = FW_UPDATE_OK;
    const char *slot = s->io.target_slot != NULL ? s->io.target_slot(s->io.ctx) : "ota_0";
    strncpy(s->target_slot, slot != NULL ? slot : "ota_0", sizeof(s->target_slot) - 1u);
    s->target_slot[sizeof(s->target_slot) - 1u] = '\0';
    if (s->io.checkpoint != NULL) {
        s->io.checkpoint(s, s->next_offset);
    }
    return FW_UPDATE_OK;
}

fw_update_error_t fw_update_init(fw_update_t *s, const fw_update_config_t *config,
                                 const fw_update_io_t *io, const fw_update_restore_t *restore)
{
    if (s == NULL || config == NULL || io == NULL || config->board_id == NULL ||
        config->schema == NULL || config->inspect_size == 0 ||
        config->inspect_size > FW_UPDATE_HEADER_CAP || io->business_idle == NULL ||
        io->power_ready == NULL || io->begin == NULL || io->inspect == NULL ||
        io->write == NULL || io->end == NULL || io->apply == NULL || io->abort == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    memset(s, 0, sizeof(*s));
    s->config = *config;
    s->io = *io;
    s->state = config->supported ? FW_UPDATE_STATE_IDLE : FW_UPDATE_STATE_UNSUPPORTED;
    if (!config->supported) {
        return FW_UPDATE_OK;
    }
    if (restore != NULL && restore->available && restore->next_offset <= restore->metadata.size &&
        text_present(restore->metadata.board_id, FW_UPDATE_BOARD_ID_CAP) &&
        text_present(restore->metadata.schema, FW_UPDATE_SCHEMA_CAP) &&
        strcmp(restore->metadata.board_id, config->board_id) == 0 &&
        strcmp(restore->metadata.schema, config->schema) == 0) {
        s->image = restore->metadata;
        s->next_offset = restore->next_offset;
        s->resume_required = restore->next_offset > 0;
        s->state = FW_UPDATE_STATE_PAUSED;
        snprintf(s->target_slot, sizeof(s->target_slot), "%s", restore->target_slot);
    }
    if (io->pending_verify != NULL && io->pending_verify(io->ctx)) {
        s->state = FW_UPDATE_STATE_PENDING_VERIFY;
    }
    return FW_UPDATE_OK;
}

fw_update_error_t fw_update_begin(fw_update_t *s, const fw_update_metadata_t *metadata)
{
    if (s == NULL || metadata == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (s->state == FW_UPDATE_STATE_UNSUPPORTED) {
        return reject(s, FW_UPDATE_ERR_UNSUPPORTED);
    }
    if (s->state == FW_UPDATE_STATE_PENDING_VERIFY || s->state == FW_UPDATE_STATE_ERROR) {
        return reject(s, FW_UPDATE_ERR_INVALID_STATE);
    }
    if (!s->io.business_idle(s->io.ctx)) {
        return reject(s, FW_UPDATE_ERR_BUSY);
    }
    if (!s->io.power_ready(s->io.ctx)) {
        return reject(s, FW_UPDATE_ERR_LOW_BATTERY);
    }
    const fw_update_error_t valid = validate_metadata(s, metadata);
    if (valid != FW_UPDATE_OK) {
        return reject(s, valid);
    }
    if (s->state == FW_UPDATE_STATE_ROLLED_BACK) {
        s->io.abort(s->io.ctx);
        s->state = FW_UPDATE_STATE_IDLE;
        s->last_error = FW_UPDATE_OK;
        s->next_offset = 0;
        s->header_len = 0;
        s->target_slot[0] = '\0';
        s->resume_required = false;
        s->session_open = false;
    }
    if (s->state == FW_UPDATE_STATE_READY && metadata_same(&s->image, metadata)) {
        return FW_UPDATE_OK;
    }
    if ((s->state == FW_UPDATE_STATE_RECEIVING || s->state == FW_UPDATE_STATE_PAUSED) &&
        metadata_same(&s->image, metadata)) {
        return start_session(s);
    }
    if (s->state != FW_UPDATE_STATE_IDLE) {
        return reject(s, FW_UPDATE_ERR_BUSY);
    }
    memset(&s->image, 0, sizeof(s->image));
    s->image = *metadata;
    s->next_offset = 0;
    s->header_len = 0;
    s->target_slot[0] = '\0';
    s->resume_required = false;
    return start_session(s);
}

fw_update_error_t fw_update_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len)
{
    if (s == NULL || (data == NULL && len > 0)) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (s->state != FW_UPDATE_STATE_RECEIVING && s->state != FW_UPDATE_STATE_PAUSED) {
        return reject(s, FW_UPDATE_ERR_INVALID_STATE);
    }
    if (len == 0 || len > FW_UPDATE_MAX_CHUNK || offset > s->image.size ||
        len > s->image.size - offset) {
        return reject(s, FW_UPDATE_ERR_BAD_REQUEST);
    }
    if (offset + len <= s->next_offset) {
        return FW_UPDATE_OK;
    }
    if (offset != s->next_offset) {
        return reject(s, FW_UPDATE_ERR_BAD_REQUEST);
    }

    if (offset < s->config.inspect_size) {
        const size_t take = (len < s->config.inspect_size - offset) ? len : s->config.inspect_size - offset;
        memcpy(s->header + offset, data, take);
        s->header_len += take;
        s->next_offset += (uint32_t)take;
        offset += (uint32_t)take;
        data += take;
        len -= take;
        if (s->header_len < s->config.inspect_size) {
            return FW_UPDATE_OK;
        }
        fw_update_error_t rc = s->io.inspect(s, s->header, s->header_len);
        if (rc != FW_UPDATE_OK) {
            return fail(s, rc);
        }
        rc = s->io.write(s, 0, s->header, s->header_len);
        if (rc != FW_UPDATE_OK) {
            return fail(s, rc);
        }
        s->header_len = 0;
        if (s->io.checkpoint != NULL) {
            s->io.checkpoint(s, s->next_offset);
        }
        if (len == 0) {
            return FW_UPDATE_OK;
        }
    }

    const fw_update_error_t rc = s->io.write(s, offset, data, len);
    if (rc != FW_UPDATE_OK) {
        return fail(s, rc);
    }
    s->next_offset += (uint32_t)len;
    if (s->io.checkpoint != NULL) {
        s->io.checkpoint(s, s->next_offset);
    }
    return FW_UPDATE_OK;
}

fw_update_error_t fw_update_end(fw_update_t *s)
{
    if (s == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if ((s->state != FW_UPDATE_STATE_RECEIVING && s->state != FW_UPDATE_STATE_PAUSED) ||
        s->next_offset != s->image.size) {
        return reject(s, FW_UPDATE_ERR_INVALID_STATE);
    }
    s->state = FW_UPDATE_STATE_VERIFYING;
    const fw_update_error_t rc = s->io.end(s);
    if (rc != FW_UPDATE_OK) {
        return fail(s, rc);
    }
    s->state = FW_UPDATE_STATE_READY;
    s->last_error = FW_UPDATE_OK;
    if (s->io.checkpoint != NULL) {
        s->io.checkpoint(s, s->next_offset);
    }
    return FW_UPDATE_OK;
}

fw_update_error_t fw_update_apply(fw_update_t *s)
{
    if (s == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (s->state != FW_UPDATE_STATE_READY) {
        return reject(s, FW_UPDATE_ERR_NOT_READY);
    }
    const fw_update_error_t rc = s->io.apply(s);
    if (rc != FW_UPDATE_OK) {
        return fail(s, rc);
    }
    s->state = FW_UPDATE_STATE_PENDING_VERIFY;
    return FW_UPDATE_OK;
}

fw_update_error_t fw_update_abort(fw_update_t *s)
{
    if (s == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (s->state == FW_UPDATE_STATE_PENDING_VERIFY) {
        return reject(s, FW_UPDATE_ERR_INVALID_STATE);
    }
    s->io.abort(s->io.ctx);
    const fw_update_config_t config = s->config;
    const fw_update_io_t io = s->io;
    memset(s, 0, sizeof(*s));
    s->config = config;
    s->io = io;
    s->state = config.supported ? FW_UPDATE_STATE_IDLE : FW_UPDATE_STATE_UNSUPPORTED;
    return FW_UPDATE_OK;
}

void fw_update_pause(fw_update_t *s)
{
    if (s == NULL || s->state != FW_UPDATE_STATE_RECEIVING) {
        return;
    }
    s->state = FW_UPDATE_STATE_PAUSED;
    if (s->io.checkpoint != NULL) {
        s->io.checkpoint(s, s->next_offset);
    }
}

fw_update_error_t fw_update_complete_health_check(fw_update_t *s, bool passed)
{
    if (s == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    if (s->state != FW_UPDATE_STATE_PENDING_VERIFY) {
        return reject(s, FW_UPDATE_ERR_INVALID_STATE);
    }
    if (passed) {
        const fw_update_error_t rc = s->io.mark_valid != NULL ? s->io.mark_valid(s->io.ctx) : FW_UPDATE_OK;
        if (rc != FW_UPDATE_OK) {
            return fail(s, rc);
        }
        s->state = FW_UPDATE_STATE_IDLE;
        s->last_error = FW_UPDATE_OK;
        return FW_UPDATE_OK;
    }
    const fw_update_error_t rc = s->io.mark_invalid != NULL ? s->io.mark_invalid(s->io.ctx) : FW_UPDATE_OK;
    if (rc != FW_UPDATE_OK) {
        return fail(s, rc);
    }
    s->state = FW_UPDATE_STATE_ROLLED_BACK;
    s->last_error = FW_UPDATE_ERR_SELF_TEST;
    return FW_UPDATE_ERR_SELF_TEST;
}

void fw_update_note_rollback(fw_update_t *s)
{
    if (s != NULL) {
        s->state = FW_UPDATE_STATE_ROLLED_BACK;
        s->last_error = FW_UPDATE_ERR_SELF_TEST;
    }
}

const fw_update_metadata_t *fw_update_metadata(const fw_update_t *s)
{
    return s != NULL ? &s->image : NULL;
}

fw_update_state_t fw_update_state(const fw_update_t *s)
{
    return s != NULL ? s->state : FW_UPDATE_STATE_UNSUPPORTED;
}

fw_update_error_t fw_update_last_error(const fw_update_t *s)
{
    return s != NULL ? s->last_error : FW_UPDATE_ERR_BAD_REQUEST;
}

uint32_t fw_update_next_offset(const fw_update_t *s)
{
    return s != NULL ? s->next_offset : 0;
}

const char *fw_update_target_slot(const fw_update_t *s)
{
    return s != NULL && s->target_slot[0] != '\0' ? s->target_slot : NULL;
}

const char *fw_update_active_slot(const fw_update_t *s)
{
    if (s == NULL || s->io.active_slot == NULL) {
        return "factory";
    }
    const char *slot = s->io.active_slot(s->io.ctx);
    return slot != NULL ? slot : "factory";
}

const char *fw_update_state_name(fw_update_state_t state)
{
    static const char *const names[] = {
        [FW_UPDATE_STATE_UNSUPPORTED] = "unsupported",
        [FW_UPDATE_STATE_IDLE] = "idle",
        [FW_UPDATE_STATE_RECEIVING] = "receiving",
        [FW_UPDATE_STATE_PAUSED] = "paused",
        [FW_UPDATE_STATE_VERIFYING] = "verifying",
        [FW_UPDATE_STATE_READY] = "ready",
        [FW_UPDATE_STATE_PENDING_VERIFY] = "pendingVerify",
        [FW_UPDATE_STATE_ROLLED_BACK] = "rolledBack",
        [FW_UPDATE_STATE_ERROR] = "error",
    };
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "error";
}

const char *fw_update_error_name(fw_update_error_t error)
{
    switch (error) {
    case FW_UPDATE_OK: return "ok";
    case FW_UPDATE_ERR_BAD_REQUEST: return "bad_request";
    case FW_UPDATE_ERR_UNSUPPORTED: return "unsupported";
    case FW_UPDATE_ERR_BUSY: return "busy";
    case FW_UPDATE_ERR_WRONG_BOARD: return "wrong_board";
    case FW_UPDATE_ERR_BAD_LAYOUT: return "bad_layout";
    case FW_UPDATE_ERR_INVALID_IMAGE: return "invalid_image";
    case FW_UPDATE_ERR_LOW_BATTERY: return "low_battery";
    case FW_UPDATE_ERR_INVALID_STATE: return "invalid_state";
    case FW_UPDATE_ERR_HASH_MISMATCH: return "hash_mismatch";
    case FW_UPDATE_ERR_SIGNATURE_INVALID: return "signature_invalid";
    case FW_UPDATE_ERR_NOT_READY: return "not_ready";
    case FW_UPDATE_ERR_VERSION_REJECTED: return "version_rejected";
    case FW_UPDATE_ERR_RESUME: return "resume_failed";
    case FW_UPDATE_ERR_SELF_TEST: return "self_test";
    case FW_UPDATE_ERR_STORAGE: return "storage_error";
    case FW_UPDATE_ERR_INTERNAL: return "internal";
    default: return "internal";
    }
}

bool fw_update_busy(const fw_update_t *s)
{
    if (s == NULL) {
        return false;
    }
    return s->state == FW_UPDATE_STATE_RECEIVING || s->state == FW_UPDATE_STATE_PAUSED ||
           s->state == FW_UPDATE_STATE_VERIFYING || s->state == FW_UPDATE_STATE_READY ||
           s->state == FW_UPDATE_STATE_PENDING_VERIFY;
}
