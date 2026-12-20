#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../main/sys/diag_history.h"
#include "test.h"

static uint8_t s_blob[DIAG_BLOB_MAX_SIZE];
static int s_blob_len = -1;
static bool s_fail_save;

static int blob_load(void *ctx, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    if (s_blob_len < 0 || (uint32_t)s_blob_len > cap) {
        return -1;
    }
    memcpy(buf, s_blob, (size_t)s_blob_len);
    return s_blob_len;
}

static int blob_save(void *ctx, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (s_fail_save || len > sizeof(s_blob)) {
        return -1;
    }
    memcpy(s_blob, buf, len);
    s_blob_len = (int)len;
    return 0;
}

static const diag_history_store_t s_store = {.load = blob_load, .save = blob_save};

static void backend_reset(void)
{
    memset(s_blob, 0, sizeof(s_blob));
    s_blob_len = -1;
    s_fail_save = false;
}

static diag_boot_record_t make_record(uint32_t i)
{
    diag_boot_record_t r;
    memset(&r, 0, sizeof(r));
    r.reset_reason = (uint8_t)(i % 16u);
    r.pmic_on = 0x01;
    r.pmic_off = 0x20;
    r.slot = DIAG_SLOT_OTA_0;
    r.flags = DIAG_FLAG_RTC_VALID | DIAG_FLAG_BATTERY_VALID | DIAG_FLAG_PMIC_VALID;
    r.utc_offset_min = 480;
    r.rtc_local_epoch_s = 1797741779LL + (int64_t)i;
    r.last_trusted_epoch_ms = 1797741779000LL + (int64_t)i;
    r.vbat_mv = (uint16_t)(4100u + i);
    r.battery_pct = 96;
    r.board = DIAG_BOARD_AMOLED_2_16;
    r.fw_build = 614;
    snprintf(r.fw_version, sizeof(r.fw_version), "0.5.2");
    r.rtc_err = 0;
    r.power_err = 0;
    r.pmic_err = 0;
    return r;
}

static void test_empty_and_append_roundtrip(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 0);
    CHECK_EQ_INT(diag_history_next_seq(), 1);
    diag_boot_record_t r = make_record(7);
    r.flags |= DIAG_FLAG_RTC_OS | DIAG_FLAG_CHARGING | DIAG_FLAG_TIME_SYNCED;
    r.utc_offset_min = -300;
    CHECK_EQ_INT(diag_history_append(&r), 0);
    CHECK_EQ_INT(diag_history_append(&r), 0);
    CHECK_EQ_INT(diag_history_count(), 2);
    CHECK_EQ_INT(diag_history_next_seq(), 3);

    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 2);
    const diag_boot_record_t *got = diag_history_at(0);
    CHECK(got != NULL);
    CHECK_EQ_INT(got->seq, 1);
    CHECK_EQ_INT(got->reset_reason, 7);
    CHECK_EQ_INT(got->pmic_on, 0x01);
    CHECK_EQ_INT(got->pmic_off, 0x20);
    CHECK_EQ_INT(got->slot, DIAG_SLOT_OTA_0);
    CHECK_EQ_INT(got->flags, r.flags);
    CHECK_EQ_INT(got->utc_offset_min, -300);
    CHECK(got->rtc_local_epoch_s == r.rtc_local_epoch_s);
    CHECK(got->last_trusted_epoch_ms == r.last_trusted_epoch_ms);
    CHECK_EQ_INT(got->vbat_mv, 4107);
    CHECK_EQ_INT(got->battery_pct, 96);
    CHECK_EQ_INT(got->board, DIAG_BOARD_AMOLED_2_16);
    CHECK_EQ_INT(got->fw_build, 614);
    CHECK(strcmp(got->fw_version, "0.5.2") == 0);
    CHECK_EQ_INT(diag_history_at(1)->seq, 2);
    CHECK(diag_history_at(2) == NULL);
}

static void test_ring_wraps_at_capacity(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    for (uint32_t i = 1; i <= 20; ++i) {
        const diag_boot_record_t r = make_record(i);
        CHECK_EQ_INT(diag_history_append(&r), 0);
    }
    CHECK_EQ_INT(diag_history_count(), DIAG_HISTORY_CAPACITY);
    CHECK_EQ_INT(diag_history_at(0)->seq, 5);
    CHECK_EQ_INT(diag_history_at(15)->seq, 20);
    CHECK_EQ_INT(diag_history_next_seq(), 21);

    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), DIAG_HISTORY_CAPACITY);
    CHECK_EQ_INT(diag_history_at(0)->seq, 5);
    CHECK_EQ_INT(diag_history_at(15)->seq, 20);
    CHECK_EQ_INT(diag_history_next_seq(), 21);
}

static void test_save_failure_keeps_runtime(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    const diag_boot_record_t r = make_record(1);
    CHECK_EQ_INT(diag_history_append(&r), 0);
    s_fail_save = true;
    CHECK_EQ_INT(diag_history_append(&r), -2);
    CHECK_EQ_INT(diag_history_count(), 2);
    CHECK(!diag_history_last_save_ok());

    s_fail_save = false;
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 1);
    CHECK_EQ_INT(diag_history_at(0)->seq, 1);
    CHECK_EQ_INT(diag_history_next_seq(), 2);
}

static void test_corrupt_record_is_skipped(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    const diag_boot_record_t r = make_record(1);
    diag_history_append(&r);
    diag_history_append(&r);
    diag_history_append(&r);
    s_blob[DIAG_BLOB_HEADER_SIZE + DIAG_RECORD_WIRE_SIZE + 32] ^= 0x01;
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 2);
    CHECK_EQ_INT(diag_history_rejected(), 1);
    CHECK_EQ_INT(diag_history_at(0)->seq, 1);
    CHECK_EQ_INT(diag_history_at(1)->seq, 3);
    CHECK_EQ_INT(diag_history_next_seq(), 4);
}

static void test_bad_header_and_truncation_reset_history(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    const diag_boot_record_t r = make_record(1);
    diag_history_append(&r);
    s_blob[4]++;
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 0);
    CHECK_EQ_INT(diag_history_rejected(), 1);

    backend_reset();
    diag_history_init(&s_store, NULL);
    diag_history_append(&r);
    s_blob_len = DIAG_BLOB_HEADER_SIZE + DIAG_RECORD_WIRE_SIZE - 1;
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 0);
    CHECK_EQ_INT(diag_history_rejected(), 1);
}

static void test_clear_persists_empty_history(void)
{
    backend_reset();
    diag_history_init(&s_store, NULL);
    const diag_boot_record_t r = make_record(1);
    diag_history_append(&r);
    diag_history_append(&r);
    CHECK_EQ_INT(diag_history_clear(), 0);
    CHECK_EQ_INT(diag_history_count(), 0);
    CHECK_EQ_INT(diag_history_next_seq(), 1);
    diag_history_init(&s_store, NULL);
    CHECK_EQ_INT(diag_history_count(), 0);
    CHECK_EQ_INT(diag_history_next_seq(), 1);
}

static void test_invalid_record_and_runtime_only(void)
{
    backend_reset();
    diag_history_init(NULL, NULL);
    diag_boot_record_t r = make_record(1);
    memset(r.fw_version, 'x', sizeof(r.fw_version));
    CHECK_EQ_INT(diag_history_append(&r), -1);
    r = make_record(1);
    r.fw_version[0] = '\0';
    CHECK_EQ_INT(diag_history_append(&r), -1);
    r = make_record(1);
    CHECK_EQ_INT(diag_history_append(&r), 0);
    CHECK_EQ_INT(diag_history_count(), 1);
    diag_history_init(NULL, NULL);
    CHECK_EQ_INT(diag_history_count(), 0);
}

int main(void)
{
    RUN_TEST(test_empty_and_append_roundtrip);
    RUN_TEST(test_ring_wraps_at_capacity);
    RUN_TEST(test_save_failure_keeps_runtime);
    RUN_TEST(test_corrupt_record_is_skipped);
    RUN_TEST(test_bad_header_and_truncation_reset_history);
    RUN_TEST(test_clear_persists_empty_history);
    RUN_TEST(test_invalid_record_and_runtime_only);
    return test_report();
}
