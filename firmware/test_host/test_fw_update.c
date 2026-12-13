#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fw_update.h"
#include "test.h"

static fw_update_t s;
static fw_update_config_t cfg;
static fw_update_io_t io;
static fw_update_metadata_t image;

typedef struct {
    int prepare_count;
    int inspect_count;
    int write_count;
    int end_count;
    int apply_count;
    int abort_count;
    int checkpoint_count;
    int valid_count;
    int invalid_count;
    fw_update_error_t begin_once;
    fw_update_error_t inspect_rc;
    fw_update_error_t write_rc;
    fw_update_error_t end_rc;
    fw_update_error_t apply_rc;
    uint32_t last_begin_offset;
    uint32_t committed;
    uint32_t checkpoint_offset;
    uint8_t flash[64];
    bool business;
    bool power;
    bool pending;
} mock_t;

static mock_t mock;

static bool business_idle(void *ctx)
{
    return ((mock_t *)ctx)->business;
}

static bool power_ready(void *ctx)
{
    return ((mock_t *)ctx)->power;
}

static fw_update_error_t mock_begin(fw_update_t *s, uint32_t offset)
{
    mock_t *m = s->io.ctx;
    m->prepare_count++;
    m->last_begin_offset = offset;
    if (m->begin_once != FW_UPDATE_OK) {
        const fw_update_error_t rc = m->begin_once;
        m->begin_once = FW_UPDATE_OK;
        return rc;
    }
    m->committed = offset;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_inspect(fw_update_t *s, const uint8_t *data, size_t len)
{
    mock_t *m = s->io.ctx;
    (void)data;
    m->inspect_count++;
    CHECK_EQ_INT(len, s->config.inspect_size);
    return m->inspect_rc;
}

static fw_update_error_t mock_write(fw_update_t *s, uint32_t offset, const uint8_t *data, size_t len)
{
    mock_t *m = s->io.ctx;
    if (m->write_rc != FW_UPDATE_OK) {
        return m->write_rc;
    }
    CHECK_EQ_INT(offset, m->committed);
    CHECK(offset + len <= sizeof(m->flash));
    memcpy(m->flash + offset, data, len);
    m->write_count++;
    m->committed = offset + (uint32_t)len;
    return FW_UPDATE_OK;
}

static fw_update_error_t mock_end(fw_update_t *s)
{
    mock_t *m = s->io.ctx;
    m->end_count++;
    return m->end_rc;
}

static fw_update_error_t mock_apply(fw_update_t *s)
{
    mock_t *m = s->io.ctx;
    m->apply_count++;
    return m->apply_rc;
}

static void mock_abort(void *ctx)
{
    mock_t *m = ctx;
    m->abort_count++;
    m->committed = 0;
}

static void mock_checkpoint(fw_update_t *s, uint32_t offset)
{
    mock_t *m = s->io.ctx;
    m->checkpoint_count++;
    m->checkpoint_offset = offset;
}

static const char *active_slot(void *ctx)
{
    (void)ctx;
    return "factory";
}

static const char *target_slot(void *ctx)
{
    (void)ctx;
    return "ota_0";
}

static bool pending_verify(void *ctx)
{
    return ((mock_t *)ctx)->pending;
}

static fw_update_error_t mark_valid(void *ctx)
{
    ((mock_t *)ctx)->valid_count++;
    return FW_UPDATE_OK;
}

static fw_update_error_t mark_invalid(void *ctx)
{
    ((mock_t *)ctx)->invalid_count++;
    return FW_UPDATE_OK;
}

static void fixture(void)
{
    memset(&mock, 0, sizeof(mock));
    memset(&s, 0, sizeof(s));
    mock.business = true;
    mock.power = true;
    cfg = (fw_update_config_t){
        .supported = true,
        .board_id = "esp32_s3_touch_amoled_2_06",
        .schema = FW_UPDATE_SCHEMA_AB_V1,
        .project_name = "beecord-amoled-2.06",
        .current_build = 600,
        .max_image_size = sizeof(mock.flash),
        .inspect_size = 8,
    };
    io = (fw_update_io_t){
        .ctx = &mock,
        .business_idle = business_idle,
        .power_ready = power_ready,
        .begin = mock_begin,
        .inspect = mock_inspect,
        .write = mock_write,
        .end = mock_end,
        .apply = mock_apply,
        .abort = mock_abort,
        .checkpoint = mock_checkpoint,
        .active_slot = active_slot,
        .target_slot = target_slot,
        .pending_verify = pending_verify,
        .mark_valid = mark_valid,
        .mark_invalid = mark_invalid,
    };
    memset(&image, 0, sizeof(image));
    snprintf(image.board_id, sizeof(image.board_id), "%s", cfg.board_id);
    snprintf(image.version, sizeof(image.version), "0.6.0-m6");
    snprintf(image.schema, sizeof(image.schema), "%s", FW_UPDATE_SCHEMA_AB_V1);
    image.build = 601;
    image.size = 32;
    memset(image.sha256, 0xA5, sizeof(image.sha256));
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, NULL), FW_UPDATE_OK);
}

static void write_all(void)
{
    for (uint32_t offset = 0; offset < image.size; offset += 4) {
        const uint8_t bytes[] = {(uint8_t)offset, (uint8_t)(offset + 1),
                                 (uint8_t)(offset + 2), (uint8_t)(offset + 3)};
        CHECK_EQ_INT(fw_update_write(&s, offset, bytes, sizeof(bytes)), FW_UPDATE_OK);
    }
}

static void test_preflight_rejections(void)
{
    fixture();
    snprintf(image.board_id, sizeof(image.board_id), "esp32_s3_touch_amoled_2_16");
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_WRONG_BOARD);
    CHECK_EQ_INT(mock.prepare_count, 0);

    fixture();
    snprintf(image.schema, sizeof(image.schema), "factory-v1");
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_BAD_LAYOUT);
    CHECK_EQ_INT(mock.prepare_count, 0);

    fixture();
    image.build = 600;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_VERSION_REJECTED);
    image.allow_same_build = true;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.prepare_count, 1);

    fixture();
    image.size = 4;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_INVALID_IMAGE);

    fixture();
    mock.business = false;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_BUSY);
    mock.power = false;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_BUSY);
    mock.business = true;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_LOW_BATTERY);

    cfg.supported = false;
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, NULL), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_UNSUPPORTED);
}

static void test_header_gate_idempotence_and_apply(void)
{
    fixture();
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    const uint8_t first[] = {0, 1, 2, 3};
    CHECK_EQ_INT(fw_update_write(&s, 0, first, sizeof(first)), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_next_offset(&s), 4);
    CHECK_EQ_INT(mock.inspect_count, 0);
    CHECK_EQ_INT(mock.write_count, 0);
    const uint8_t second[] = {4, 5, 6, 7};
    CHECK_EQ_INT(fw_update_write(&s, 4, second, sizeof(second)), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.inspect_count, 1);
    CHECK_EQ_INT(mock.write_count, 1);
    CHECK_EQ_INT(fw_update_next_offset(&s), 8);
    CHECK_EQ_INT(fw_update_write(&s, 0, first, sizeof(first)), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.write_count, 1);
    CHECK_EQ_INT(fw_update_write(&s, 12, first, sizeof(first)), FW_UPDATE_ERR_BAD_REQUEST);
    CHECK_EQ_INT(fw_update_next_offset(&s), 8);
    for (uint32_t offset = 8; offset < image.size; offset += 4) {
        const uint8_t bytes[] = {(uint8_t)offset, (uint8_t)(offset + 1),
                                 (uint8_t)(offset + 2), (uint8_t)(offset + 3)};
        CHECK_EQ_INT(fw_update_write(&s, offset, bytes, sizeof(bytes)), FW_UPDATE_OK);
    }
    for (uint32_t i = 0; i < image.size; i++) {
        CHECK_EQ_INT(mock.flash[i], i);
    }
    CHECK_EQ_INT(fw_update_end(&s), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_READY);
    CHECK_EQ_INT(mock.end_count, 1);
    CHECK_EQ_INT(fw_update_apply(&s), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_PENDING_VERIFY);
    CHECK_EQ_INT(mock.apply_count, 1);
    CHECK_EQ_INT(fw_update_complete_health_check(&s, true), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.valid_count, 1);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_IDLE);
}

static void test_inspection_rejects_before_flash(void)
{
    fixture();
    mock.inspect_rc = FW_UPDATE_ERR_WRONG_BOARD;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    const uint8_t bytes[8] = {0};
    CHECK_EQ_INT(fw_update_write(&s, 0, bytes, sizeof(bytes)), FW_UPDATE_ERR_WRONG_BOARD);
    CHECK_EQ_INT(mock.write_count, 0);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_ERROR);
    CHECK_EQ_INT(fw_update_apply(&s), FW_UPDATE_ERR_NOT_READY);
    CHECK_EQ_INT(mock.apply_count, 0);
    CHECK_EQ_INT(fw_update_abort(&s), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_IDLE);
}

static void test_write_and_hash_failures_cannot_apply(void)
{
    fixture();
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    mock.write_rc = FW_UPDATE_ERR_STORAGE;
    CHECK_EQ_INT(fw_update_write(&s, 0, (const uint8_t[]){0, 1, 2, 3, 4, 5, 6, 7}, 8),
                 FW_UPDATE_ERR_STORAGE);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_ERROR);
    CHECK_EQ_INT(fw_update_apply(&s), FW_UPDATE_ERR_NOT_READY);

    fixture();
    mock.end_rc = FW_UPDATE_ERR_HASH_MISMATCH;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    write_all();
    CHECK_EQ_INT(fw_update_end(&s), FW_UPDATE_ERR_HASH_MISMATCH);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_ERROR);
    CHECK_EQ_INT(fw_update_apply(&s), FW_UPDATE_ERR_NOT_READY);
    CHECK_EQ_INT(mock.apply_count, 0);
}

static void test_disconnect_and_reboot_resume(void)
{
    fixture();
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_write(&s, 0, (const uint8_t[]){0, 1, 2, 3, 4, 5, 6, 7}, 8),
                 FW_UPDATE_OK);
    fw_update_pause(&s);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_PAUSED);
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.prepare_count, 1);
    CHECK_EQ_INT(fw_update_next_offset(&s), 8);

    const fw_update_restore_t restore = {
        .available = true,
        .metadata = image,
        .next_offset = 8,
        .target_slot = "ota_0",
    };
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, &restore), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_PAUSED);
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.last_begin_offset, 8);
    for (uint32_t offset = 8; offset < image.size; offset += 4) {
        const uint8_t bytes[] = {(uint8_t)offset, (uint8_t)(offset + 1),
                                 (uint8_t)(offset + 2), (uint8_t)(offset + 3)};
        CHECK_EQ_INT(fw_update_write(&s, offset, bytes, sizeof(bytes)), FW_UPDATE_OK);
    }
    CHECK_EQ_INT(fw_update_end(&s), FW_UPDATE_OK);
}

static void test_resume_failure_restarts_from_zero(void)
{
    fixture();
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_write(&s, 0, (const uint8_t[]){0, 1, 2, 3, 4, 5, 6, 7}, 8),
                 FW_UPDATE_OK);
    const fw_update_restore_t restore = {
        .available = true,
        .metadata = image,
        .next_offset = 8,
        .target_slot = "ota_0",
    };
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, &restore), FW_UPDATE_OK);
    mock.begin_once = FW_UPDATE_ERR_RESUME;
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.abort_count, 1);
    CHECK_EQ_INT(mock.last_begin_offset, 0);
    CHECK_EQ_INT(fw_update_next_offset(&s), 0);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_RECEIVING);
}

static void test_health_failure_rolls_back(void)
{
    fixture();
    mock.pending = true;
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, NULL), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_PENDING_VERIFY);
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_ERR_INVALID_STATE);
    CHECK_EQ_INT(fw_update_complete_health_check(&s, false), FW_UPDATE_ERR_SELF_TEST);
    CHECK_EQ_INT(mock.invalid_count, 1);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_ROLLED_BACK);
    CHECK_EQ_INT(fw_update_begin(&s, &image), FW_UPDATE_OK);
    CHECK_EQ_INT(mock.abort_count, 1);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_RECEIVING);
    CHECK_EQ_INT(fw_update_abort(&s), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_IDLE);
    CHECK_EQ_INT(mock.abort_count, 2);
}

static void test_restore_requires_matching_identity(void)
{
    fixture();
    fw_update_restore_t restore = {
        .available = true,
        .metadata = image,
        .next_offset = 8,
        .target_slot = "ota_0",
    };
    snprintf(restore.metadata.board_id, sizeof(restore.metadata.board_id), "other-board");
    CHECK_EQ_INT(fw_update_init(&s, &cfg, &io, &restore), FW_UPDATE_OK);
    CHECK_EQ_INT(fw_update_state(&s), FW_UPDATE_STATE_IDLE);
    CHECK_EQ_INT(fw_update_next_offset(&s), 0);
}

int main(void)
{
    RUN_TEST(test_preflight_rejections);
    RUN_TEST(test_header_gate_idempotence_and_apply);
    RUN_TEST(test_inspection_rejects_before_flash);
    RUN_TEST(test_write_and_hash_failures_cannot_apply);
    RUN_TEST(test_disconnect_and_reboot_resume);
    RUN_TEST(test_resume_failure_restarts_from_zero);
    RUN_TEST(test_health_failure_rolls_back);
    RUN_TEST(test_restore_requires_matching_identity);
    return test_report();
}
