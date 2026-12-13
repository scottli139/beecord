#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "buzz_fw.h"
#include "fw_update_esp.h"
#include "test.h"

static bool business_seen;
static bool power_seen;

static bool mock_business_idle(void)
{
    business_seen = true;
    return true;
}

static fw_update_error_t mock_begin(fw_update_t *s, uint32_t offset)
{
    (void)s;
    (void)offset;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_inspect(fw_update_t *s, const uint8_t *data, size_t len)
{
    (void)s;
    (void)data;
    (void)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len)
{
    (void)s;
    (void)offset;
    (void)data;
    (void)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_end(fw_update_t *s)
{
    (void)s;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_apply(fw_update_t *s)
{
    (void)s;
    return FW_UPDATE_OK;
}

static void mock_abort(void *ctx)
{
    (void)ctx;
}

esp_err_t fw_update_esp_init(fw_update_t *s,
                             bool (*business_idle)(void *ctx),
                             bool (*power_ready)(void *ctx))
{
    const fw_update_config_t config = {
        .supported = true,
        .board_id = "esp32_s3_touch_amoled_2_16",
        .schema = FW_UPDATE_SCHEMA_AB_V1,
        .project_name = "beecord-amoled-2.16",
        .current_build = 600,
        .max_image_size = 4 * 1024 * 1024,
        .inspect_size = 8,
    };
    const fw_update_io_t io = {
        .business_idle = business_idle,
        .power_ready = power_ready,
        .begin = mock_begin,
        .inspect = mock_inspect,
        .write = mock_write,
        .end = mock_end,
        .apply = mock_apply,
        .abort = mock_abort,
    };
    return fw_update_init(s, &config, &io, NULL) == FW_UPDATE_OK ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t fw_update_esp_schedule_restart(void)
{
    return ESP_OK;
}

void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs)
{
    (void)vbat_mv;
    (void)raw_pct;
    power_seen = true;
    if (smoothed_pct != NULL) {
        *smoothed_pct = 100;
    }
    if (charging != NULL) {
        *charging = true;
    }
    if (read_ok != NULL) {
        *read_ok = 1;
    }
    if (read_errs != NULL) {
        *read_errs = 0;
    }
}

static void test_init_injects_required_callbacks_before_validation(void)
{
    const buzz_fw_hooks_t hooks = {.business_idle = mock_business_idle};
    CHECK_EQ_INT(buzz_fw_init(&hooks), ESP_OK);
    CHECK_EQ_INT(fw_update_state(buzz_fw_context()), FW_UPDATE_STATE_IDLE);
    CHECK(!buzz_fw_busy());

    char json[256];
    buzz_fw_info_json(json, sizeof(json));
    CHECK(strstr(json, "\"supported\":true") != NULL);

    fw_update_metadata_t metadata;
    memset(&metadata, 0, sizeof(metadata));
    snprintf(metadata.board_id, sizeof(metadata.board_id), "%s", "esp32_s3_touch_amoled_2_16");
    snprintf(metadata.version, sizeof(metadata.version), "%s", "0.6.0-m6");
    snprintf(metadata.schema, sizeof(metadata.schema), "%s", FW_UPDATE_SCHEMA_AB_V1);
    metadata.build = 601;
    metadata.size = 1024;
    CHECK_EQ_INT(fw_update_begin(buzz_fw_context(), &metadata), FW_UPDATE_OK);
    CHECK(business_seen);
    CHECK(power_seen);
    CHECK(buzz_fw_busy());
    CHECK_EQ_INT(fw_update_abort(buzz_fw_context()), FW_UPDATE_OK);
}

int main(void)
{
    RUN_TEST(test_init_injects_required_callbacks_before_validation);
    return test_report();
}
