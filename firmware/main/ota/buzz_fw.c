#include "buzz_fw.h"

#include <stdio.h>
#include <string.h>

#include "fw_update_esp.h"
#include "fw_version.h"
#include "sys/power_axp.h"

static fw_update_t s_fw;
static buzz_fw_hooks_t s_hooks;
static bool s_initialized;

static bool business_idle(void *ctx)
{
    (void)ctx;
    return s_hooks.business_idle != NULL && s_hooks.business_idle();
}

static bool power_ready(void *ctx)
{
    (void)ctx;
    uint8_t pct = 0xFF;
    uint32_t read_ok = 0;
    uint32_t read_errors = 0;
    bool charging = false;
    power_axp_get_debug(NULL, NULL, &pct, &charging, &read_ok, &read_errors);
    return pct != 0xFF && read_ok > 0 && (charging || pct >= 50);
}

static int error_json(char *out, size_t cap, fw_update_error_t error)
{
    return snprintf(out, cap,
                    "{\"status\":\"error\",\"code\":%d,\"message\":\"%s\","
                    "\"state\":\"%s\",\"nextOffset\":%lu}",
                    (int)error, fw_update_error_name(error),
                    fw_update_state_name(fw_update_state(&s_fw)),
                    (unsigned long)fw_update_next_offset(&s_fw));
}

void buzz_fw_info_json(char *out, size_t cap)
{
    if (out == NULL || cap == 0) {
        return;
    }
    if (!s_initialized) {
        snprintf(out, cap,
                 "{\"supported\":false,\"state\":\"unsupported\",\"activeSlot\":\"factory\","
                 "\"targetSlot\":null,\"nextOffset\":0,\"lastError\":null}");
        return;
    }
    const char *target = fw_update_target_slot(&s_fw);
    const fw_update_error_t error = fw_update_last_error(&s_fw);
    char target_json[FW_UPDATE_SLOT_CAP + 3];
    char error_json_text[40];
    if (target != NULL) {
        snprintf(target_json, sizeof(target_json), "\"%s\"", target);
    } else {
        snprintf(target_json, sizeof(target_json), "null");
    }
    if (error != FW_UPDATE_OK) {
        snprintf(error_json_text, sizeof(error_json_text), "\"%s\"", fw_update_error_name(error));
    } else {
        snprintf(error_json_text, sizeof(error_json_text), "null");
    }
    snprintf(out, cap,
             "{\"supported\":%s,\"state\":\"%s\",\"activeSlot\":\"%s\","
             "\"targetSlot\":%s,\"nextOffset\":%lu,\"lastError\":%s}",
             s_fw.config.supported ? "true" : "false",
             fw_update_state_name(fw_update_state(&s_fw)), fw_update_active_slot(&s_fw),
             target_json, (unsigned long)fw_update_next_offset(&s_fw), error_json_text);
}

static int status_json(char *out, size_t cap)
{
    char ota[256];
    buzz_fw_info_json(ota, sizeof(ota));
    return snprintf(out, cap,
                    "{\"status\":\"ok\",\"boardId\":\"%s\",\"fwVersion\":\"%s\","
                    "\"fwBuild\":%u,\"partitionSchema\":\"%s\",\"ota\":%s}",
                    s_fw.config.board_id, FW_VERSION, (unsigned)s_fw.config.current_build,
                    s_fw.config.schema, ota);
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

static bool decode_sha256(const char *text, uint8_t out[FW_UPDATE_SHA256_LEN])
{
    if (strlen(text) != FW_UPDATE_SHA256_LEN * 2) {
        return false;
    }
    for (size_t i = 0; i < FW_UPDATE_SHA256_LEN; i++) {
        const int high = hex_nibble(text[i * 2]);
        const int low = hex_nibble(text[i * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = (uint8_t)((high << 4) | low);
    }
    return true;
}

static void hex_encode(const uint8_t *data, char *out)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < FW_UPDATE_SHA256_LEN; i++) {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 0x0F];
    }
    out[FW_UPDATE_SHA256_LEN * 2] = '\0';
}

static bool bool_delimiter(char c)
{
    return c == ',' || c == '}' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static fw_update_error_t json_bool(const char *json, const char *key, bool *out)
{
    *out = false;
    char needle[48];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char *value = strstr(json, needle);
    if (value == NULL) {
        return FW_UPDATE_OK;
    }
    value = strchr(value + strlen(needle), ':');
    if (value == NULL) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    value++;
    while (*value == ' ' || *value == '\t' || *value == '\r' || *value == '\n') {
        value++;
    }
    if (strncmp(value, "true", 4) == 0 && bool_delimiter(value[4])) {
        *out = true;
        return FW_UPDATE_OK;
    }
    if (strncmp(value, "false", 5) == 0 && bool_delimiter(value[5])) {
        return FW_UPDATE_OK;
    }
    return FW_UPDATE_ERR_BAD_REQUEST;
}

static fw_update_error_t parse_metadata(const char *json, fw_update_metadata_t *metadata)
{
    memset(metadata, 0, sizeof(*metadata));
    char sha[FW_UPDATE_SHA256_LEN * 2 + 1];
    long build = 0;
    long size = 0;
    if (buzz_json_get_str(json, "boardId", metadata->board_id, sizeof(metadata->board_id)) != BUZZ_OK ||
        buzz_json_get_str(json, "version", metadata->version, sizeof(metadata->version)) != BUZZ_OK ||
        buzz_json_get_str(json, "partitionSchema", metadata->schema, sizeof(metadata->schema)) != BUZZ_OK ||
        buzz_json_get_int(json, "build", &build) != BUZZ_OK || build <= 0 ||
        buzz_json_get_int(json, "size", &size) != BUZZ_OK || size <= 0 ||
        buzz_json_get_str(json, "sha256", sha, sizeof(sha)) != BUZZ_OK ||
        !decode_sha256(sha, metadata->sha256)) {
        return FW_UPDATE_ERR_BAD_REQUEST;
    }
    metadata->build = (uint32_t)build;
    metadata->size = (uint32_t)size;
    return json_bool(json, "allowSameBuild", &metadata->allow_same_build);
}

static bool empty_request(const buzz_frame_t *req)
{
    return req->length == 0;
}

int buzz_fw_control(void *ctx, const buzz_frame_t *req, uint8_t *resp, size_t resp_cap,
                    int *err_code, const char **err_msg)
{
    (void)ctx;
    char *out = (char *)resp;
    if (!s_initialized) {
        *err_code = BUZZ_ERR_CODE_FORBIDDEN;
        *err_msg = "ota unsupported";
        return -1;
    }
    if (req->type != BUZZ_TYPE_FW_STATUS_REQ && !empty_request(req) &&
        req->type != BUZZ_TYPE_FW_BEGIN_REQ) {
        return error_json(out, resp_cap, FW_UPDATE_ERR_BAD_REQUEST);
    }
    if (req->type == BUZZ_TYPE_FW_STATUS_REQ) {
        return empty_request(req) ? status_json(out, resp_cap)
                                  : error_json(out, resp_cap, FW_UPDATE_ERR_BAD_REQUEST);
    }
    if (req->type == BUZZ_TYPE_FW_END_REQ) {
        const fw_update_error_t rc = fw_update_end(&s_fw);
        if (rc != FW_UPDATE_OK) {
            return error_json(out, resp_cap, rc);
        }
        char sha[FW_UPDATE_SHA256_LEN * 2 + 1];
        hex_encode(s_fw.image.sha256, sha);
        return snprintf(out, resp_cap,
                        "{\"status\":\"ok\",\"state\":\"ready\",\"size\":%lu,\"sha256\":\"%s\"}",
                        (unsigned long)s_fw.image.size, sha);
    }
    if (req->type == BUZZ_TYPE_FW_APPLY_REQ) {
        const fw_update_error_t rc = fw_update_apply(&s_fw);
        if (rc != FW_UPDATE_OK) {
            return error_json(out, resp_cap, rc);
        }
        const esp_err_t restart_rc = fw_update_esp_schedule_restart();
        if (restart_rc != ESP_OK) {
            return error_json(out, resp_cap, FW_UPDATE_ERR_INTERNAL);
        }
        return snprintf(out, resp_cap, "{\"status\":\"ok\",\"state\":\"pendingVerify\",\"bootSlot\":\"%s\"}",
                        fw_update_target_slot(&s_fw));
    }
    if (req->type == BUZZ_TYPE_FW_ABORT) {
        const fw_update_error_t rc = fw_update_abort(&s_fw);
        if (rc != FW_UPDATE_OK) {
            return error_json(out, resp_cap, rc);
        }
        return snprintf(out, resp_cap, "{\"status\":\"ok\",\"state\":\"idle\"}");
    }
    if (req->type != BUZZ_TYPE_FW_BEGIN_REQ) {
        *err_code = BUZZ_ERR_CODE_FORBIDDEN;
        *err_msg = "unsupported firmware command";
        return -1;
    }
    if (req->length == 0 || req->length > BUZZ_SERVER_REQ_CAP) {
        return error_json(out, resp_cap, FW_UPDATE_ERR_BAD_REQUEST);
    }
    char json[BUZZ_SERVER_REQ_CAP + 1];
    memcpy(json, req->payload, req->length);
    json[req->length] = '\0';
    fw_update_metadata_t metadata;
    fw_update_error_t rc = parse_metadata(json, &metadata);
    if (rc == FW_UPDATE_OK) {
        rc = fw_update_begin(&s_fw, &metadata);
    }
    if (rc != FW_UPDATE_OK) {
        return error_json(out, resp_cap, rc);
    }
    return snprintf(out, resp_cap,
                    "{\"status\":\"ok\",\"state\":\"%s\",\"targetSlot\":\"%s\","
                    "\"nextOffset\":%lu,\"chunkSize\":%u}",
                    fw_update_state_name(fw_update_state(&s_fw)),
                    fw_update_target_slot(&s_fw) != NULL ? fw_update_target_slot(&s_fw) : "",
                    (unsigned long)fw_update_next_offset(&s_fw), FW_UPDATE_MAX_CHUNK);
}

int buzz_fw_chunk(void *ctx, const buzz_frame_t *req, uint8_t *resp, size_t resp_cap,
                  int *err_code, const char **err_msg)
{
    (void)ctx;
    if (resp_cap < 5) {
        *err_code = BUZZ_ERR_CODE_INTERNAL;
        *err_msg = "response too small";
        return -1;
    }
    if (!s_initialized || req->length < 5) {
        resp[0] = BUZZ_STATUS_BAD_REQUEST;
        const uint32_t next = s_initialized ? fw_update_next_offset(&s_fw) : 0;
        resp[1] = (uint8_t)next;
        resp[2] = (uint8_t)(next >> 8);
        resp[3] = (uint8_t)(next >> 16);
        resp[4] = (uint8_t)(next >> 24);
        return 5;
    }
    const uint32_t offset = (uint32_t)req->payload[0] | ((uint32_t)req->payload[1] << 8) |
                            ((uint32_t)req->payload[2] << 16) | ((uint32_t)req->payload[3] << 24);
    const fw_update_error_t rc = fw_update_write(&s_fw, offset, req->payload + 4, req->length - 4);
    resp[0] = rc == FW_UPDATE_OK ? BUZZ_STATUS_OK
             : rc == FW_UPDATE_ERR_BUSY ? BUZZ_STATUS_BUSY
             : rc == FW_UPDATE_ERR_BAD_REQUEST ? BUZZ_STATUS_BAD_REQUEST
             : rc == FW_UPDATE_ERR_STORAGE ? BUZZ_STATUS_STORAGE_ERROR : BUZZ_STATUS_INTERNAL;
    const uint32_t next = fw_update_next_offset(&s_fw);
    resp[1] = (uint8_t)next;
    resp[2] = (uint8_t)(next >> 8);
    resp[3] = (uint8_t)(next >> 16);
    resp[4] = (uint8_t)(next >> 24);
    return 5;
}

void buzz_fw_disconnect(void)
{
    if (s_initialized) {
        fw_update_pause(&s_fw);
    }
}

bool buzz_fw_busy(void)
{
    return s_initialized && fw_update_busy(&s_fw);
}

fw_update_t *buzz_fw_context(void)
{
    return s_initialized ? &s_fw : NULL;
}

esp_err_t buzz_fw_init(const buzz_fw_hooks_t *hooks)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(&s_fw, 0, sizeof(s_fw));
    s_hooks = hooks != NULL ? *hooks : (buzz_fw_hooks_t){0};
    const esp_err_t rc = fw_update_esp_init(&s_fw, business_idle, power_ready);
    if (rc != ESP_OK) {
        return rc;
    }
    s_initialized = true;
    return ESP_OK;
}
