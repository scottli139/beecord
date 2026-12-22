#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../main/sys/diag_power.h"
#include "test.h"

static uint8_t s_blob[DIAG_POWER_SLOT_COUNT][DIAG_POWER_BLOB_MAX_SIZE];
static int s_blob_len[DIAG_POWER_SLOT_COUNT];
static bool s_fail_save;

static int blob_load(void *ctx, uint8_t slot, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    if (slot >= DIAG_POWER_SLOT_COUNT || s_blob_len[slot] < 0 ||
        (uint32_t)s_blob_len[slot] > cap) {
        return -1;
    }
    memcpy(buf, s_blob[slot], (size_t)s_blob_len[slot]);
    return s_blob_len[slot];
}

static int blob_save(void *ctx, uint8_t slot, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (slot >= DIAG_POWER_SLOT_COUNT || s_fail_save || len > sizeof(s_blob[slot])) {
        return -1;
    }
    memcpy(s_blob[slot], buf, len);
    s_blob_len[slot] = (int)len;
    return 0;
}

static const diag_power_store_t s_store = {.load = blob_load, .save = blob_save};

static void backend_reset(void)
{
    memset(s_blob, 0, sizeof(s_blob));
    for (uint8_t i = 0; i < DIAG_POWER_SLOT_COUNT; ++i) {
        s_blob_len[i] = -1;
    }
    s_fail_save = false;
}

static diag_pmic_config_t make_config(uint8_t seed)
{
    diag_pmic_config_t config;
    memset(&config, 0, sizeof(config));
    config.first_err = 0;
    config.error_mask = 0;
    for (uint8_t i = 0; i < sizeof(config.power); ++i) {
        config.power[i] = (uint8_t)(seed + i);
    }
    for (uint8_t i = 0; i < sizeof(config.dcdc); ++i) {
        config.dcdc[i] = (uint8_t)(0x80u + i);
    }
    for (uint8_t i = 0; i < sizeof(config.thermal); ++i) {
        config.thermal[i] = (uint8_t)(0x50u + i);
    }
    config.irq_enable[0] = 0xFF;
    config.irq_enable[1] = 0xFC;
    config.irq_enable[2] = 0x5F;
    config.irq_status[0] = seed;
    config.irq_status[1] = 0x08;
    config.irq_status[2] = 0;
    config.adc_ctrl = 0x1F;
    return config;
}

static diag_power_sample_t make_sample(uint32_t uptime_s)
{
    diag_power_sample_t sample;
    memset(&sample, 0, sizeof(sample));
    sample.rtc_local_epoch_s = 1797894350LL + uptime_s;
    sample.uptime_s = uptime_s;
    sample.vbat_mv = 4157;
    sample.vbus_mv = 5000;
    sample.vsys_mv = 4400;
    sample.die_raw = 6600;
    sample.ts_raw = 2000;
    sample.flags = DIAG_POWER_FLAG_BASE_VALID | DIAG_POWER_FLAG_ADC_VALID |
                   DIAG_POWER_FLAG_RTC_VALID | DIAG_POWER_FLAG_SD_MOUNTED |
                   DIAG_POWER_FLAG_BATTERY_PRESENT | DIAG_POWER_FLAG_ESP_TEMP_VALID |
                   DIAG_POWER_FLAG_VBUS_GOOD | DIAG_POWER_FLAG_STATUS_VALID;
    sample.battery_pct = 100;
    sample.rec_state = 0;
    sample.irq_status[1] = 0;
    sample.irq_enable[0] = 0xFF;
    sample.irq_enable[1] = 0xFC;
    sample.irq_enable[2] = 0x5F;
    sample.adc_ctrl = 0x1F;
    sample.read_ok = uptime_s + 1u;
    sample.read_errs = 0;
    sample.internal_free = 127000;
    sample.internal_min = 126000;
    sample.esp_temp_cdec = 250;
    for (uint8_t i = 0; i < sizeof(sample.adc_raw); ++i) {
        sample.adc_raw[i] = i;
    }
    sample.adc_error_mask = 0;
    sample.status[0] = 0x38;
    sample.status[1] = 0x10;
    sample.protection[0] = 0x06;
    sample.protection[1] = 0x3F;
    sample.protection[2] = 0;
    sample.dcdc[0] = 0x0F;
    sample.dcdc[1] = 0;
    sample.dcdc[2] = 0x12;
    sample.dcdc[3] = 0x28;
    sample.dcdc[4] = 0x46;
    sample.dcdc[5] = 0x64;
    sample.dcdc[6] = 0;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    return sample;
}

static uint32_t test_crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8u; ++bit) {
            const uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static void test_put_u32(uint8_t *out, uint32_t value)
{
    for (uint8_t i = 0; i < 4u; ++i) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
}

static void test_first_save_roundtrip_and_config(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(3);
    CHECK_EQ_INT(diag_power_start(61, &config), 0);
    diag_power_sample_t sample = make_sample(0);
    sample.rec_state = 1;
    sample.flags |= DIAG_POWER_FLAG_CHARGING | DIAG_POWER_FLAG_BLE_CONNECTED;
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.boot_seq, 61);
    CHECK_EQ_INT(info.format_version, DIAG_POWER_FORMAT_VERSION_3);
    CHECK_EQ_INT(info.count, 1);
    CHECK_EQ_INT(info.saves, 1);
    CHECK_EQ_INT(diag_power_current_slot(), 0);

    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.count, 1);
    CHECK_EQ_INT(info.next_sample_seq, 2);
    const diag_power_sample_t *got = diag_power_at(0, 0);
    CHECK(got != NULL);
    CHECK_EQ_INT(got->seq, 1);
    CHECK(got->rtc_local_epoch_s == sample.rtc_local_epoch_s);
    CHECK_EQ_INT(got->vbat_mv, 4157);
    CHECK_EQ_INT(got->vbus_mv, 5000);
    CHECK_EQ_INT(got->vsys_mv, 4400);
    CHECK_EQ_INT(got->die_raw, 6600);
    CHECK_EQ_INT(got->ts_raw, 2000);
    CHECK_EQ_INT(got->flags, sample.flags);
    CHECK_EQ_INT(got->rec_state, 1);
    CHECK(memcmp(got->irq_enable, sample.irq_enable, sizeof(sample.irq_enable)) == 0);
    CHECK_EQ_INT(got->internal_free, 127000);
    CHECK_EQ_INT(got->internal_min, 126000);
    CHECK_EQ_INT(got->esp_temp_cdec, 250);
    CHECK(memcmp(got->adc_raw, sample.adc_raw, sizeof(sample.adc_raw)) == 0);
    CHECK_EQ_INT(got->adc_error_mask, 0);
    CHECK(memcmp(got->status, sample.status, sizeof(sample.status)) == 0);
    CHECK(memcmp(got->protection, sample.protection, sizeof(sample.protection)) == 0);
    CHECK(memcmp(got->dcdc, sample.dcdc, sizeof(sample.dcdc)) == 0);
    CHECK_EQ_INT(got->adc_valid_mask, 0x3F);
    CHECK_EQ_INT(got->adc_debug, 0);
    const diag_pmic_config_t *stored_config = diag_power_config(0);
    CHECK(stored_config != NULL);
    CHECK(memcmp(stored_config, &config, sizeof(config)) == 0);
}

static void test_periodic_event_and_manual_policy(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(1);
    diag_power_start(70, &config);
    diag_power_sample_t sample = make_sample(0);
    diag_power_record(&sample, false);
    diag_power_slot_info_t info;

    sample = make_sample(10);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 1);
    sample = make_sample(29);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 1);
    sample = make_sample(30);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 2);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_STATE);

    sample = make_sample(60);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 3);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_PERIODIC);

    sample = make_sample(89);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 3);
    sample = make_sample(90);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 4);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_VOLTAGE);

    sample = make_sample(119);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw++;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 4);
    sample = make_sample(120);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw++;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 5);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_PERIODIC);

    sample = make_sample(149);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 5);
    sample = make_sample(150);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 6);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_TEMPERATURE);

    sample = make_sample(179);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    sample.sample_err = 259;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 6);
    sample = make_sample(180);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    sample.sample_err = 259;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 7);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_ERROR);

    sample = make_sample(209);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    sample.sample_err = 259;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 7);
    sample = make_sample(210);
    sample.flags |= DIAG_POWER_FLAG_CHARGING;
    sample.vbat_mv = 4000;
    sample.die_raw = 6560;
    sample.sample_err = 259;
    diag_power_record(&sample, false);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 8);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_PERIODIC);

    sample = make_sample(211);
    CHECK_EQ_INT(diag_power_record(&sample, true), 0);
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 9);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_MANUAL);
    CHECK_EQ_INT(info.last_saved_uptime_s, 211);
}

static void test_four_windows_survive_new_boots(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    diag_power_sample_t sample = make_sample(0);
    for (uint32_t boot = 80; boot <= 83; ++boot) {
        diag_power_init(&s_store, NULL);
        const diag_pmic_config_t config = make_config((uint8_t)boot);
        diag_power_start(boot, &config);
        sample.vbat_mv = (uint16_t)(4000u + boot);
        sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
        diag_power_record(&sample, false);
        CHECK_EQ_INT(diag_power_current_slot(), boot - 80u);
    }
    diag_power_init(&s_store, NULL);
    diag_power_slot_info_t info;
    for (uint8_t slot = 0; slot < DIAG_POWER_HISTORY_SLOTS; ++slot) {
        CHECK(diag_power_slot_info(slot, &info));
        CHECK_EQ_INT(info.boot_seq, 80u + slot);
        CHECK_EQ_INT(info.count, 1);
        CHECK_EQ_INT(diag_power_at(slot, 0)->vbat_mv, 4080u + slot);
    }
    CHECK(!diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));

    const diag_pmic_config_t config = make_config(84);
    diag_power_start(84, &config);
    CHECK_EQ_INT(diag_power_current_slot(), 0);
    sample = make_sample(0);
    diag_power_record(&sample, false);
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.boot_seq, 84);
    for (uint8_t slot = 1; slot < DIAG_POWER_HISTORY_SLOTS; ++slot) {
        CHECK(diag_power_slot_info(slot, &info));
        CHECK_EQ_INT(info.boot_seq, 80u + slot);
    }
}

static void test_poweron_incident_survives_usb_boots(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(12);
    diag_power_start(200, &config);
    diag_power_sample_t sample = make_sample(0);
    sample.vbat_mv = 4100;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    diag_power_record(&sample, false);

    diag_power_init(&s_store, NULL);
    CHECK_EQ_INT(diag_power_capture_poweron(201), 1);
    CHECK_EQ_INT(diag_power_capture_poweron(201), 0);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));
    CHECK_EQ_INT(info.boot_seq, 200);
    CHECK_EQ_INT(info.format_version, DIAG_POWER_FORMAT_VERSION_3);
    CHECK_EQ_INT(info.count, 1);
    CHECK_EQ_INT(diag_power_at(DIAG_POWER_INCIDENT_SLOT, 0)->vbat_mv, 4100);

    for (uint32_t boot = 201; boot <= 204; ++boot) {
        diag_power_init(&s_store, NULL);
        diag_power_start(boot, &config);
        sample = make_sample(0);
        diag_power_record(&sample, false);
    }
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.boot_seq, 204);
    CHECK(diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));
    CHECK_EQ_INT(info.boot_seq, 200);
    CHECK_EQ_INT(info.count, 1);
    CHECK_EQ_INT(diag_power_at(DIAG_POWER_INCIDENT_SLOT, 0)->vbat_mv, 4100);
    CHECK(memcmp(diag_power_config(DIAG_POWER_INCIDENT_SLOT), &config, sizeof(config)) == 0);
}

static void test_incident_save_failure_keeps_previous(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(13);
    diag_power_sample_t sample = make_sample(0);
    diag_power_start(300, &config);
    diag_power_record(&sample, false);
    diag_power_init(&s_store, NULL);
    CHECK_EQ_INT(diag_power_capture_poweron(301), 1);

    diag_power_start(302, &config);
    diag_power_record(&sample, false);
    s_fail_save = true;
    CHECK_EQ_INT(diag_power_capture_poweron(303), -2);
    CHECK(!diag_power_last_save_ok());
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));
    CHECK_EQ_INT(info.boot_seq, 300);
    s_fail_save = false;
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));
    CHECK_EQ_INT(info.boot_seq, 300);
}

static void test_v2_migration_and_incident_upgrade(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(14);
    diag_power_start(400, &config);
    diag_power_sample_t sample = make_sample(0);
    diag_power_record(&sample, false);
    sample = make_sample(30);
    diag_power_record(&sample, false);

    uint8_t old[DIAG_POWER_BLOB_HEADER_SIZE + 2 * DIAG_POWER_RECORD_V2_WIRE_SIZE];
    memcpy(old, s_blob[0], DIAG_POWER_BLOB_HEADER_SIZE);
    old[4] = DIAG_POWER_FORMAT_VERSION_2;
    for (uint32_t i = 0; i < 2; ++i) {
        uint8_t *record = old + DIAG_POWER_BLOB_HEADER_SIZE + i * DIAG_POWER_RECORD_V2_WIRE_SIZE;
        memcpy(record, s_blob[0] + DIAG_POWER_BLOB_HEADER_SIZE + i * DIAG_POWER_RECORD_WIRE_SIZE,
               76u);
        test_put_u32(record + 76, test_crc32(record, 76));
    }
    test_put_u32(old + 68, test_crc32(old, 68));
    memcpy(s_blob[0], old, sizeof(old));
    s_blob_len[0] = sizeof(old);

    diag_power_init(&s_store, NULL);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.format_version, DIAG_POWER_FORMAT_VERSION_2);
    CHECK_EQ_INT(info.count, 2);
    CHECK_EQ_INT(diag_power_at(0, 1)->seq, 2);
    CHECK_EQ_INT(diag_power_at(0, 0)->status[0], 0xFF);
    CHECK_EQ_INT(diag_power_at(0, 0)->adc_valid_mask, 0x3F);
    CHECK_EQ_INT(diag_power_capture_poweron(401), 1);
    CHECK(diag_power_slot_info(DIAG_POWER_INCIDENT_SLOT, &info));
    CHECK_EQ_INT(info.format_version, DIAG_POWER_FORMAT_VERSION_3);
    CHECK_EQ_INT(info.count, 2);
    CHECK_EQ_INT(s_blob_len[DIAG_POWER_INCIDENT_SLOT],
                 DIAG_POWER_BLOB_HEADER_SIZE + 2 * DIAG_POWER_RECORD_WIRE_SIZE);
    CHECK_EQ_INT(diag_power_at(DIAG_POWER_INCIDENT_SLOT, 1)->seq, 2);
}

static void test_adc_plausibility_and_invalid_deltas(void)
{
    diag_power_sample_t sample = make_sample(0);
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3F);
    sample.adc_ctrl = 0xFF;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0);
    sample = make_sample(0);
    sample.adc_ctrl = 0x1D;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3D);
    sample = make_sample(0);
    sample.vbus_mv = 16376;
    sample.adc_raw[4] = 0x3F;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3B);
    sample = make_sample(0);
    sample.vsys_mv = 0;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x37);
    sample = make_sample(0);
    sample.die_raw = 0;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x2F);
    sample = make_sample(0);
    sample.ts_raw = 8191;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3D);
    sample = make_sample(0);
    sample.vbat_mv = 8192;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3E);
    sample = make_sample(0);
    sample.flags &= ~DIAG_POWER_FLAG_STATUS_VALID;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0x3B);
    sample = make_sample(0);
    sample.flags &= ~DIAG_POWER_FLAG_ADC_VALID;
    CHECK_EQ_INT(diag_power_adc_valid_mask(&sample), 0);

    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(15);
    diag_power_start(500, &config);
    sample = make_sample(0);
    sample.adc_ctrl = 0xFF;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    diag_power_record(&sample, false);
    sample = make_sample(30);
    sample.adc_ctrl = 0xFF;
    sample.vbus_mv = 16376;
    sample.vsys_mv = 0;
    sample.die_raw = 0;
    sample.ts_raw = 8191;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    diag_power_record(&sample, false);
    diag_power_slot_info_t info;
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.saves, 2);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_PERIODIC);
}

static void test_ring_wrap_and_flush(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(2);
    diag_power_start(90, &config);
    for (uint32_t i = 0; i < 15; ++i) {
        diag_power_sample_t sample = make_sample(i * 30u);
        diag_power_record(&sample, false);
    }
    diag_power_slot_info_t info;
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.count, DIAG_POWER_CAPACITY);
    CHECK_EQ_INT(diag_power_at(0, 0)->seq, 4);
    CHECK_EQ_INT(diag_power_at(0, DIAG_POWER_CAPACITY - 1u)->seq, 15);
    CHECK_EQ_INT(diag_power_flush(DIAG_POWER_SAVE_MANUAL), 0);

    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.count, DIAG_POWER_CAPACITY);
    CHECK_EQ_INT(info.next_sample_seq, 16);
    CHECK_EQ_INT(diag_power_at(0, 0)->seq, 4);
    CHECK_EQ_INT(diag_power_at(0, DIAG_POWER_CAPACITY - 1u)->seq, 15);
    CHECK(diag_power_at(0, DIAG_POWER_CAPACITY) == NULL);
}

static void test_save_failure_and_corruption_isolation(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(4);
    diag_power_start(100, &config);
    diag_power_sample_t sample = make_sample(0);
    diag_power_record(&sample, false);
    sample = make_sample(300);
    s_fail_save = true;
    CHECK_EQ_INT(diag_power_record(&sample, false), -2);
    CHECK(!diag_power_last_save_ok());
    diag_power_slot_info_t info;
    diag_power_slot_info(0, &info);
    CHECK_EQ_INT(info.count, 2);
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.count, 1);

    s_fail_save = false;
    diag_power_start(101, &config);
    sample = make_sample(30);
    diag_power_record(&sample, true);
    sample = make_sample(60);
    diag_power_record(&sample, true);
    sample = make_sample(90);
    diag_power_record(&sample, true);
    const uint8_t slot = diag_power_current_slot();
    s_blob[slot][DIAG_POWER_BLOB_HEADER_SIZE + DIAG_POWER_RECORD_WIRE_SIZE + 16] ^= 0x01;
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(slot, &info));
    CHECK_EQ_INT(info.count, 2);
    CHECK_EQ_INT(diag_power_at(slot, 0)->seq, 1);
    CHECK_EQ_INT(diag_power_at(slot, 1)->seq, 3);
    CHECK_EQ_INT(diag_power_rejected(), 1);

    s_blob[slot][36] ^= 0x01;
    diag_power_init(&s_store, NULL);
    CHECK(!diag_power_slot_info(slot, &info));
    CHECK_EQ_INT(diag_power_rejected(), 1);
}

static void test_persist_failure_rollback_and_immediate_retry(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(5);
    diag_power_start(800, &config);
    diag_power_sample_t sample = make_sample(0);
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);

    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 1);
    CHECK_EQ_INT(info.last_saved_uptime_s, 0);
    CHECK_EQ_INT(diag_power_save_failure_count(), 0);

    // 首次周期落盘失败：RAM 的 saves/last_saved_uptime_s 不虚增，RAM 样本仍保留
    s_fail_save = true;
    sample = make_sample(40);
    CHECK_EQ_INT(diag_power_record(&sample, false), -2);
    CHECK(!diag_power_last_save_ok());
    CHECK_EQ_INT(diag_power_save_failure_count(), 1);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 1);
    CHECK_EQ_INT(info.last_saved_uptime_s, 0);
    CHECK_EQ_INT(info.count, 2);

    // 距上次成功落盘早已 >=30s：失败 1s 后下一条样本立即重试（不空等 30s）
    sample = make_sample(41);
    CHECK_EQ_INT(diag_power_record(&sample, false), -2);
    CHECK_EQ_INT(diag_power_save_failure_count(), 2);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 1);

    // 恢复后下一条立即写成功：整窗 blob 一次性补齐失败期间未落盘的样本
    s_fail_save = false;
    sample = make_sample(42);
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);
    CHECK(diag_power_last_save_ok());
    CHECK_EQ_INT(diag_power_save_failure_count(), 2); // 累计失败次数保留作历史痕迹
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 2);
    CHECK_EQ_INT(info.last_saved_uptime_s, 42);

    // 重新从存储加载模拟重启：t=40/41 样本也已持久化，不丢在 RAM 里
    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.format_version, DIAG_POWER_FORMAT_VERSION);
    CHECK_EQ_INT(info.saves, 2);
    CHECK_EQ_INT(info.count, 4);
    CHECK_EQ_INT(s_blob_len[0],
                 (int)(DIAG_POWER_BLOB_HEADER_SIZE + 4u * DIAG_POWER_RECORD_WIRE_SIZE));
    CHECK_EQ_INT(diag_power_at(0, info.count - 1u)->uptime_s, 42);
    CHECK_EQ_INT(diag_power_save_failure_count(), 0); // 重启后本启动计数清零，但 NVS 样本已完整

    // 事故快照写失败同样计入 saveErrors
    s_fail_save = true;
    CHECK_EQ_INT(diag_power_capture_poweron(801), -2);
    CHECK(!diag_power_last_save_ok());
    CHECK_EQ_INT(diag_power_save_failure_count(), 1);
}

static void test_invalid_arguments_and_runtime_only(void)
{
    backend_reset();
    diag_power_init(NULL, NULL);
    CHECK_EQ_INT(diag_power_start(0, NULL), -1);
    diag_power_sample_t sample = make_sample(0);
    CHECK_EQ_INT(diag_power_record(&sample, false), -1);
    CHECK_EQ_INT(diag_power_start(110, NULL), 0);
    CHECK_EQ_INT(diag_power_start(110, NULL), 0);
    CHECK_EQ_INT(diag_power_record(NULL, false), -1);
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);
    CHECK(diag_power_last_save_ok());
    CHECK_EQ_INT(diag_power_flush(DIAG_POWER_SAVE_MANUAL), 0);
    CHECK(diag_power_config(DIAG_POWER_SLOT_COUNT) == NULL);
    CHECK(diag_power_at(0, 99) == NULL);
    CHECK_EQ_INT(diag_power_capture_poweron(0), -1);
    CHECK_EQ_INT(diag_power_capture_poweron(111), 1);
}

static void test_adc_debug_bits_mask_vbat_ts(void)
{
    diag_power_sample_t sample = make_sample(0);
    sample.adc_raw[0] = 0xD0;
    sample.vbat_mv = 4157;
    uint8_t mask = diag_power_adc_valid_mask(&sample);
    CHECK_EQ_INT(mask & DIAG_ADC_VALID_VBAT, 0);
    CHECK_EQ_INT(mask & DIAG_ADC_VALID_VBUS, DIAG_ADC_VALID_VBUS);

    sample = make_sample(0);
    sample.adc_raw[2] = 0x40;
    sample.ts_raw = 2000;
    mask = diag_power_adc_valid_mask(&sample);
    CHECK_EQ_INT(mask & DIAG_ADC_VALID_TS, 0);
    CHECK_EQ_INT(mask & DIAG_ADC_VALID_VBAT, DIAG_ADC_VALID_VBAT);

    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(9);
    diag_power_start(700, &config);
    sample.flags |= DIAG_POWER_FLAG_ADC_REPAIRED;
    diag_power_record(&sample, true);
    diag_power_init(&s_store, NULL);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    const diag_power_sample_t *stored = diag_power_at(0, info.count - 1u);
    CHECK(stored != NULL);
    if (stored != NULL) {
        CHECK((stored->flags & DIAG_POWER_FLAG_ADC_REPAIRED) != 0u);
    }
}

static void test_record_reason_forces_immediate_persist(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(3);
    diag_power_start(701, &config);
    diag_power_sample_t sample = make_sample(10);
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 1);

    sample = make_sample(11);
    sample.vbat_mv = 3600;
    CHECK_EQ_INT(diag_power_record_reason(&sample, DIAG_POWER_SAVE_LOW_VOLT, true), 0);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 2);
    CHECK_EQ_INT(info.last_save_reason, DIAG_POWER_SAVE_LOW_VOLT);

    sample = make_sample(12);
    CHECK_EQ_INT(diag_power_record_reason(&sample, 8u, true), -1);
    CHECK(diag_power_slot_info(0, &info));
    CHECK_EQ_INT(info.saves, 2);

    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(0, &info));
    const diag_power_sample_t *stored = diag_power_at(0, info.count - 1u);
    CHECK(stored != NULL);
    if (stored != NULL) {
        CHECK_EQ_INT(stored->save_reason, DIAG_POWER_SAVE_LOW_VOLT);
        CHECK_EQ_INT(stored->vbat_mv, 3600);
    }
}

static void test_should_capture_incident_skips_manual_pwr_off(void)
{
    // 非 POWERON（USB 复位等）不封存
    CHECK(!diag_power_should_capture_incident(false, false));
    CHECK(!diag_power_should_capture_incident(false, true));
    // 一次性预期人为关机标记存在：跳过覆盖
    CHECK(!diag_power_should_capture_incident(true, true));
    // 无预期标记的一切 POWERON（含 BOD／欠压残留旧 pmicOff 的情况）一律封存事故快照
    CHECK(diag_power_should_capture_incident(true, false));
}

static void test_adc_debug_unknown_and_flush_reason(void)
{
    backend_reset();
    diag_power_init(&s_store, NULL);
    const diag_pmic_config_t config = make_config(5);
    diag_power_start(799, &config);

    diag_power_sample_t sample = make_sample(10);
    sample.adc_error_mask = 1u << 1;
    sample.adc_raw[0] = 0xFF;
    sample.adc_raw[2] = 0xFF;
    sample.adc_debug = 0xFF;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    CHECK_EQ_INT(diag_power_record_reason(&sample, DIAG_POWER_SAVE_ERROR, true), 0);

    diag_power_init(&s_store, NULL);
    diag_power_slot_info_t info;
    CHECK(diag_power_slot_info(0, &info));
    const diag_power_sample_t *stored = diag_power_at(0, info.count - 1u);
    CHECK(stored != NULL);
    if (stored != NULL) {
        CHECK_EQ_INT(stored->adc_debug, 0xFF);
    }

    diag_power_init(&s_store, NULL);
    diag_power_start(799, &config);
    const uint8_t cur = diag_power_current_slot();
    CHECK(cur < DIAG_POWER_HISTORY_SLOTS);
    sample = make_sample(40);
    sample.adc_error_mask = 0;
    sample.adc_raw[0] = 0x0D;
    sample.adc_raw[2] = 0xBF;
    sample.adc_debug = 0;
    sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
    CHECK_EQ_INT(diag_power_record(&sample, false), 0);
    CHECK_EQ_INT(diag_power_flush(DIAG_POWER_SAVE_MANUAL), 0);

    diag_power_init(&s_store, NULL);
    CHECK(diag_power_slot_info(cur, &info));
    stored = diag_power_at(cur, info.count - 1u);
    CHECK(stored != NULL);
    if (stored != NULL) {
        CHECK_EQ_INT(stored->save_reason, DIAG_POWER_SAVE_MANUAL);
        CHECK_EQ_INT(stored->adc_debug, 0);
    }
}

int main(void)
{
    RUN_TEST(test_first_save_roundtrip_and_config);
    RUN_TEST(test_periodic_event_and_manual_policy);
    RUN_TEST(test_four_windows_survive_new_boots);
    RUN_TEST(test_poweron_incident_survives_usb_boots);
    RUN_TEST(test_incident_save_failure_keeps_previous);
    RUN_TEST(test_v2_migration_and_incident_upgrade);
    RUN_TEST(test_adc_plausibility_and_invalid_deltas);
    RUN_TEST(test_ring_wrap_and_flush);
    RUN_TEST(test_save_failure_and_corruption_isolation);
    RUN_TEST(test_persist_failure_rollback_and_immediate_retry);
    RUN_TEST(test_invalid_arguments_and_runtime_only);
    RUN_TEST(test_adc_debug_bits_mask_vbat_ts);
    RUN_TEST(test_record_reason_forces_immediate_persist);
    RUN_TEST(test_should_capture_incident_skips_manual_pwr_off);
    RUN_TEST(test_adc_debug_unknown_and_flush_reason);
    return test_report();
}
