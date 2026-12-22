#include "diag_power.h"

#include <stddef.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define DIAG_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define DIAG_EXT_RAM
#endif

#define DIAG_POWER_NONE 0xFFu
#define DIAG_POWER_V2_CRC_OFFSET 76u
#define DIAG_POWER_V3_CRC_OFFSET 92u
#define DIAG_POWER_VBAT_DELTA_MV 80u
#define DIAG_POWER_VSYS_DELTA_MV 100u
#define DIAG_POWER_VBUS_DELTA_MV 250u
#define DIAG_POWER_DIE_DELTA_RAW 40u
#define DIAG_POWER_TS_DELTA_RAW 100u
#define DIAG_POWER_ESP_TEMP_DELTA_CDEC 20

typedef struct {
    diag_power_slot_info_t info;
    diag_pmic_config_t config;
    diag_power_sample_t samples[DIAG_POWER_CAPACITY];
} diag_power_slot_t;

static DIAG_EXT_RAM diag_power_slot_t s_slots[DIAG_POWER_SLOT_COUNT];
static DIAG_EXT_RAM uint8_t s_blob[DIAG_POWER_BLOB_MAX_SIZE];
static const diag_power_store_t *s_store;
static void *s_ctx;
static uint8_t s_current;
static uint32_t s_rejected;
static bool s_save_ok;
static uint32_t s_save_failures;
static bool s_have_saved_sample;
static diag_power_sample_t s_last_saved;

static void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *out, uint32_t value)
{
    for (uint8_t i = 0; i < 4u; ++i) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
}

static void put_u64(uint8_t *out, uint64_t value)
{
    for (uint8_t i = 0; i < 8u; ++i) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint16_t get_u16(const uint8_t *in)
{
    return (uint16_t)in[0] | ((uint16_t)in[1] << 8);
}

static uint32_t get_u32(const uint8_t *in)
{
    uint32_t value = 0;
    for (uint8_t i = 0; i < 4u; ++i) {
        value |= (uint32_t)in[i] << (8u * i);
    }
    return value;
}

static uint64_t get_u64(const uint8_t *in)
{
    uint64_t value = 0;
    for (uint8_t i = 0; i < 8u; ++i) {
        value |= (uint64_t)in[i] << (8u * i);
    }
    return value;
}

static uint32_t crc32(const uint8_t *data, uint32_t len)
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

static void encode_record(uint8_t *out, const diag_power_sample_t *sample)
{
    memset(out, 0, DIAG_POWER_RECORD_WIRE_SIZE);
    put_u32(out, sample->seq);
    put_u64(out + 4, (uint64_t)sample->rtc_local_epoch_s);
    put_u32(out + 12, sample->uptime_s);
    put_u16(out + 16, sample->vbat_mv);
    put_u16(out + 18, sample->vbus_mv);
    put_u16(out + 20, sample->vsys_mv);
    put_u16(out + 22, sample->die_raw);
    put_u16(out + 24, sample->ts_raw);
    put_u16(out + 26, sample->flags);
    out[28] = sample->battery_pct;
    out[29] = sample->rec_state;
    memcpy(out + 30, sample->irq_status, sizeof(sample->irq_status));
    out[33] = sample->adc_ctrl;
    put_u32(out + 34, (uint32_t)sample->sample_err);
    put_u32(out + 38, sample->read_ok);
    put_u32(out + 42, sample->read_errs);
    put_u32(out + 46, sample->internal_free);
    put_u32(out + 50, sample->internal_min);
    out[54] = sample->save_reason;
    memcpy(out + 55, sample->irq_enable, sizeof(sample->irq_enable));
    put_u16(out + 58, (uint16_t)sample->esp_temp_cdec);
    memcpy(out + 60, sample->adc_raw, sizeof(sample->adc_raw));
    put_u32(out + 70, sample->adc_error_mask);
    memcpy(out + 76, sample->status, sizeof(sample->status));
    out[78] = sample->adc_valid_mask;
    out[79] = sample->adc_debug;
    memcpy(out + 80, sample->protection, sizeof(sample->protection));
    memcpy(out + 83, sample->dcdc, sizeof(sample->dcdc));
    put_u32(out + DIAG_POWER_V3_CRC_OFFSET, crc32(out, DIAG_POWER_V3_CRC_OFFSET));
}

static bool decode_record(const uint8_t *in, uint8_t version, diag_power_sample_t *sample)
{
    const uint32_t crc_offset = version == DIAG_POWER_FORMAT_VERSION_2
                                    ? DIAG_POWER_V2_CRC_OFFSET
                                    : DIAG_POWER_V3_CRC_OFFSET;
    if (get_u32(in + crc_offset) != crc32(in, crc_offset)) {
        return false;
    }
    memset(sample, 0, sizeof(*sample));
    memset(sample->status, 0xFF, sizeof(sample->status));
    memset(sample->protection, 0xFF, sizeof(sample->protection));
    memset(sample->dcdc, 0xFF, sizeof(sample->dcdc));
    sample->seq = get_u32(in);
    sample->rtc_local_epoch_s = (int64_t)get_u64(in + 4);
    sample->uptime_s = get_u32(in + 12);
    sample->vbat_mv = get_u16(in + 16);
    sample->vbus_mv = get_u16(in + 18);
    sample->vsys_mv = get_u16(in + 20);
    sample->die_raw = get_u16(in + 22);
    sample->ts_raw = get_u16(in + 24);
    sample->flags = get_u16(in + 26);
    sample->battery_pct = in[28];
    sample->rec_state = in[29];
    memcpy(sample->irq_status, in + 30, sizeof(sample->irq_status));
    sample->adc_ctrl = in[33];
    sample->sample_err = (int32_t)get_u32(in + 34);
    sample->read_ok = get_u32(in + 38);
    sample->read_errs = get_u32(in + 42);
    sample->internal_free = get_u32(in + 46);
    sample->internal_min = get_u32(in + 50);
    sample->save_reason = in[54];
    memcpy(sample->irq_enable, in + 55, sizeof(sample->irq_enable));
    sample->esp_temp_cdec = (int16_t)get_u16(in + 58);
    memcpy(sample->adc_raw, in + 60, sizeof(sample->adc_raw));
    sample->adc_error_mask = get_u32(in + 70);
    if (version >= DIAG_POWER_FORMAT_VERSION_3) {
        memcpy(sample->status, in + 76, sizeof(sample->status));
        sample->adc_valid_mask = in[78];
        sample->adc_debug = in[79];
        memcpy(sample->protection, in + 80, sizeof(sample->protection));
        memcpy(sample->dcdc, in + 83, sizeof(sample->dcdc));
    }
    sample->adc_debug = (sample->adc_error_mask & (1u << 1)) == 0u
                            ? (uint8_t)((sample->adc_raw[0] >> 6) |
                                        ((sample->adc_raw[2] & 0x40u) >> 4))
                            : 0xFFu;
    return sample->seq != 0u;
}

static void encode_header(uint8_t *out, const diag_power_slot_t *slot)
{
    memset(out, 0, DIAG_POWER_BLOB_HEADER_SIZE);
    memcpy(out, "BDP1", 4u);
    out[4] = DIAG_POWER_FORMAT_VERSION;
    out[5] = DIAG_POWER_BLOB_HEADER_SIZE;
    out[7] = (uint8_t)slot->info.count;
    put_u32(out + 8, slot->info.boot_seq);
    put_u32(out + 12, slot->info.next_sample_seq);
    put_u32(out + 16, slot->info.saves);
    out[20] = slot->info.last_save_reason;
    put_u32(out + 24, slot->info.last_saved_uptime_s);
    put_u32(out + 28, (uint32_t)slot->config.first_err);
    put_u32(out + 32, slot->config.error_mask);
    memcpy(out + 36, slot->config.power, sizeof(slot->config.power));
    memcpy(out + 44, slot->config.dcdc, sizeof(slot->config.dcdc));
    memcpy(out + 51, slot->config.thermal, sizeof(slot->config.thermal));
    memcpy(out + 59, slot->config.irq_enable, sizeof(slot->config.irq_enable));
    memcpy(out + 62, slot->config.irq_status, sizeof(slot->config.irq_status));
    out[65] = slot->config.adc_ctrl;
    put_u32(out + 68, crc32(out, 68u));
}

static bool decode_header(const uint8_t *in, uint32_t len, diag_power_slot_t *slot)
{
    if (len < DIAG_POWER_BLOB_HEADER_SIZE || memcmp(in, "BDP1", 4u) != 0 ||
        (in[4] != DIAG_POWER_FORMAT_VERSION_2 && in[4] != DIAG_POWER_FORMAT_VERSION_3) ||
        in[5] != DIAG_POWER_BLOB_HEADER_SIZE || in[7] > DIAG_POWER_CAPACITY ||
        get_u32(in + 68) != crc32(in, 68u)) {
        return false;
    }
    const uint8_t version = in[4];
    const uint32_t record_size = version == DIAG_POWER_FORMAT_VERSION_2
                                     ? DIAG_POWER_RECORD_V2_WIRE_SIZE
                                     : DIAG_POWER_RECORD_WIRE_SIZE;
    if (len != DIAG_POWER_BLOB_HEADER_SIZE + in[7] * record_size) {
        return false;
    }
    memset(&slot->info, 0, sizeof(slot->info));
    slot->info.valid = true;
    slot->info.format_version = version;
    slot->info.count = in[7];
    slot->info.boot_seq = get_u32(in + 8);
    slot->info.next_sample_seq = get_u32(in + 12);
    slot->info.saves = get_u32(in + 16);
    slot->info.last_save_reason = in[20];
    slot->info.last_saved_uptime_s = get_u32(in + 24);
    slot->config.first_err = (int32_t)get_u32(in + 28);
    slot->config.error_mask = get_u32(in + 32);
    memcpy(slot->config.power, in + 36, sizeof(slot->config.power));
    memcpy(slot->config.dcdc, in + 44, sizeof(slot->config.dcdc));
    memcpy(slot->config.thermal, in + 51, sizeof(slot->config.thermal));
    memcpy(slot->config.irq_enable, in + 59, sizeof(slot->config.irq_enable));
    memcpy(slot->config.irq_status, in + 62, sizeof(slot->config.irq_status));
    slot->config.adc_ctrl = in[65];
    return slot->info.boot_seq != 0u && slot->info.next_sample_seq != 0u;
}

static int write_slot(uint8_t index, const diag_power_slot_t *slot)
{
    if (index >= DIAG_POWER_SLOT_COUNT || !slot->info.valid) {
        return -1;
    }
    if (s_store == NULL || s_store->save == NULL) {
        return 0;
    }
    encode_header(s_blob, slot);
    for (uint32_t i = 0; i < slot->info.count; ++i) {
        encode_record(s_blob + DIAG_POWER_BLOB_HEADER_SIZE + i * DIAG_POWER_RECORD_WIRE_SIZE,
                      &slot->samples[i]);
    }
    const uint32_t len = DIAG_POWER_BLOB_HEADER_SIZE +
                         slot->info.count * DIAG_POWER_RECORD_WIRE_SIZE;
    return s_store->save(s_ctx, index, s_blob, len) < 0 ? -2 : 0;
}

static int persist(uint8_t reason)
{
    if (s_current >= DIAG_POWER_HISTORY_SLOTS || !s_slots[s_current].info.valid) {
        return -1;
    }
    diag_power_slot_t *slot = &s_slots[s_current];
    const uint32_t prev_saves = slot->info.saves;
    const uint32_t prev_up = slot->info.last_saved_uptime_s;
    const uint8_t prev_reason = slot->info.last_save_reason;
    slot->info.saves = prev_saves + 1u;
    slot->info.last_save_reason = reason;
    if (slot->info.count > 0u) {
        slot->info.last_saved_uptime_s = slot->samples[slot->info.count - 1u].uptime_s;
    }
    const int rc = write_slot(s_current, slot);
    if (rc != 0) {
        // 写失败回滚元数据到上次成功快照：saves 不虚增，且后续样本仍按“距上次成功落盘”的
        // 间隔判定到期而立即重试（不在失败后空等 30s）；一旦成功整窗 blob 补齐中间样本。
        slot->info.saves = prev_saves;
        slot->info.last_saved_uptime_s = prev_up;
        slot->info.last_save_reason = prev_reason;
        s_save_ok = false;
        s_save_failures++;
        return rc;
    }
    s_save_ok = true;
    return rc;
}

static bool delta_at_least(uint16_t a, uint16_t b, uint16_t threshold)
{
    return a >= b ? (uint16_t)(a - b) >= threshold : (uint16_t)(b - a) >= threshold;
}

uint8_t diag_power_adc_valid_mask(const diag_power_sample_t *sample)
{
    if (sample == NULL || (sample->flags & DIAG_POWER_FLAG_ADC_VALID) == 0u ||
        (sample->adc_ctrl & 0xC0u) != 0u || (sample->adc_ctrl & 0x1Du) != 0x1Du) {
        return 0;
    }
    uint8_t valid = DIAG_ADC_VALID_CTRL;
    if ((sample->adc_ctrl & 0x01u) != 0u && (sample->adc_raw[0] & 0xC0u) == 0u &&
        sample->vbat_mv > 0u && sample->vbat_mv <= 8191u) {
        valid |= DIAG_ADC_VALID_VBAT;
    }
    if ((sample->adc_ctrl & 0x02u) != 0u && (sample->adc_raw[2] & 0x40u) == 0u &&
        sample->ts_raw > 0u && sample->ts_raw < 8191u) {
        valid |= DIAG_ADC_VALID_TS;
    }
    if ((sample->adc_ctrl & 0x04u) != 0u && (sample->adc_raw[4] & 0xC0u) == 0u &&
        (sample->flags & DIAG_POWER_FLAG_STATUS_VALID) != 0u && sample->vbus_mv <= 8191u &&
        ((sample->flags & DIAG_POWER_FLAG_VBUS_GOOD) == 0u || sample->vbus_mv > 0u)) {
        valid |= DIAG_ADC_VALID_VBUS;
    }
    if ((sample->adc_ctrl & 0x08u) != 0u && (sample->adc_raw[6] & 0xC0u) == 0u &&
        sample->vsys_mv > 0u && sample->vsys_mv <= 8191u) {
        valid |= DIAG_ADC_VALID_VSYS;
    }
    if ((sample->adc_ctrl & 0x10u) != 0u && (sample->adc_raw[8] & 0xC0u) == 0u &&
        sample->die_raw >= 4374u && sample->die_raw <= 8514u) {
        valid |= DIAG_ADC_VALID_DIE;
    }
    return valid;
}

static uint8_t change_reason(const diag_power_sample_t *sample)
{
    const diag_power_sample_t *old = &s_last_saved;
    if (sample->sample_err != old->sample_err || sample->adc_error_mask != old->adc_error_mask) {
        return DIAG_POWER_SAVE_ERROR;
    }
    if (sample->flags != old->flags || sample->battery_pct != old->battery_pct ||
        sample->rec_state != old->rec_state || sample->adc_ctrl != old->adc_ctrl ||
        sample->adc_valid_mask != old->adc_valid_mask || sample->adc_debug != old->adc_debug ||
        memcmp(sample->irq_status, old->irq_status, sizeof(sample->irq_status)) != 0 ||
        memcmp(sample->irq_enable, old->irq_enable, sizeof(sample->irq_enable)) != 0 ||
        memcmp(sample->status, old->status, sizeof(sample->status)) != 0 ||
        memcmp(sample->protection, old->protection, sizeof(sample->protection)) != 0 ||
        memcmp(sample->dcdc, old->dcdc, sizeof(sample->dcdc)) != 0) {
        return DIAG_POWER_SAVE_STATE;
    }
    const uint8_t both_adc = sample->adc_valid_mask & old->adc_valid_mask;
    if (((both_adc & DIAG_ADC_VALID_VSYS) != 0u &&
         delta_at_least(sample->vsys_mv, old->vsys_mv, DIAG_POWER_VSYS_DELTA_MV)) ||
        ((both_adc & DIAG_ADC_VALID_VBUS) != 0u &&
         delta_at_least(sample->vbus_mv, old->vbus_mv, DIAG_POWER_VBUS_DELTA_MV)) ||
        ((both_adc & DIAG_ADC_VALID_VBAT) != 0u &&
         (sample->flags & old->flags & DIAG_POWER_FLAG_BASE_VALID) != 0u &&
         delta_at_least(sample->vbat_mv, old->vbat_mv, DIAG_POWER_VBAT_DELTA_MV))) {
        return DIAG_POWER_SAVE_VOLTAGE;
    }
    if (((both_adc & DIAG_ADC_VALID_DIE) != 0u &&
         delta_at_least(sample->die_raw, old->die_raw, DIAG_POWER_DIE_DELTA_RAW)) ||
        ((both_adc & DIAG_ADC_VALID_TS) != 0u &&
         delta_at_least(sample->ts_raw, old->ts_raw, DIAG_POWER_TS_DELTA_RAW))) {
        return DIAG_POWER_SAVE_TEMPERATURE;
    }
    if ((sample->flags & old->flags & DIAG_POWER_FLAG_ESP_TEMP_VALID) != 0u) {
        const int32_t delta = (int32_t)sample->esp_temp_cdec - old->esp_temp_cdec;
        if (delta >= DIAG_POWER_ESP_TEMP_DELTA_CDEC || delta <= -DIAG_POWER_ESP_TEMP_DELTA_CDEC) {
            return DIAG_POWER_SAVE_TEMPERATURE;
        }
    }
    return DIAG_POWER_SAVE_PERIODIC;
}

void diag_power_init(const diag_power_store_t *store, void *ctx)
{
    memset(s_slots, 0, sizeof(s_slots));
    s_store = store;
    s_ctx = ctx;
    s_current = DIAG_POWER_NONE;
    s_rejected = 0;
    s_save_ok = true;
    s_save_failures = 0u;
    s_have_saved_sample = false;
    memset(&s_last_saved, 0, sizeof(s_last_saved));
    if (store == NULL || store->load == NULL) {
        return;
    }
    for (uint8_t i = 0; i < DIAG_POWER_SLOT_COUNT; ++i) {
        const int n = store->load(ctx, i, s_blob, sizeof(s_blob));
        if (n < 0) {
            continue;
        }
        if (!decode_header(s_blob, (uint32_t)n, &s_slots[i])) {
            memset(&s_slots[i], 0, sizeof(s_slots[i]));
            s_rejected++;
            continue;
        }
        diag_power_slot_t *slot = &s_slots[i];
        const uint32_t stored_count = slot->info.count;
        const uint32_t record_size = slot->info.format_version == DIAG_POWER_FORMAT_VERSION_2
                                         ? DIAG_POWER_RECORD_V2_WIRE_SIZE
                                         : DIAG_POWER_RECORD_WIRE_SIZE;
        uint32_t max_seq = 0;
        slot->info.count = 0;
        for (uint32_t j = 0; j < stored_count; ++j) {
            diag_power_sample_t sample;
            const uint8_t *wire = s_blob + DIAG_POWER_BLOB_HEADER_SIZE + j * record_size;
            if (!decode_record(wire, slot->info.format_version, &sample)) {
                s_rejected++;
                continue;
            }
            sample.adc_valid_mask = diag_power_adc_valid_mask(&sample);
            slot->samples[slot->info.count++] = sample;
            if (sample.seq > max_seq) {
                max_seq = sample.seq;
            }
        }
        if (max_seq >= slot->info.next_sample_seq) {
            slot->info.next_sample_seq = max_seq + 1u;
        }
    }
}

bool diag_power_should_capture_incident(bool is_poweron_reset,
                                        bool expected_manual_poweroff)
{
    // 仅靠 PMIC 0x21（POR 域历史位）无法区分人为关机：BOD／瞬态欠压掉电不会刷新该寄存器，
    // 可能残留人为关机的 0x01。改为仅凭固件在长按关机流程中写入的一次性 NVS 预期标记判定。
    return is_poweron_reset && !expected_manual_poweroff;
}

int diag_power_capture_poweron(uint32_t new_boot_seq)
{
    if (new_boot_seq == 0u) {
        return -1;
    }
    const diag_power_slot_t *latest = NULL;
    for (uint8_t i = 0; i < DIAG_POWER_HISTORY_SLOTS; ++i) {
        if (s_slots[i].info.valid && s_slots[i].info.boot_seq < new_boot_seq &&
            (latest == NULL || s_slots[i].info.boot_seq > latest->info.boot_seq)) {
            latest = &s_slots[i];
        }
    }
    if (latest == NULL ||
        (s_slots[DIAG_POWER_INCIDENT_SLOT].info.valid &&
         s_slots[DIAG_POWER_INCIDENT_SLOT].info.boot_seq == latest->info.boot_seq)) {
        return 0;
    }
    const int rc = write_slot(DIAG_POWER_INCIDENT_SLOT, latest);
    s_save_ok = rc == 0;
    if (rc < 0) {
        s_save_failures++;
        return rc;
    }
    s_slots[DIAG_POWER_INCIDENT_SLOT] = *latest;
    s_slots[DIAG_POWER_INCIDENT_SLOT].info.format_version = DIAG_POWER_FORMAT_VERSION;
    return 1;
}

int diag_power_start(uint32_t boot_seq, const diag_pmic_config_t *config)
{
    if (boot_seq == 0u) {
        return -1;
    }
    if (s_current < DIAG_POWER_HISTORY_SLOTS && s_slots[s_current].info.valid &&
        s_slots[s_current].info.boot_seq == boot_seq) {
        return 0;
    }
    uint8_t selected = DIAG_POWER_NONE;
    for (uint8_t i = 0; i < DIAG_POWER_HISTORY_SLOTS; ++i) {
        if (!s_slots[i].info.valid) {
            selected = i;
            break;
        }
    }
    if (selected == DIAG_POWER_NONE) {
        selected = 0;
        for (uint8_t i = 1; i < DIAG_POWER_HISTORY_SLOTS; ++i) {
            if (s_slots[i].info.boot_seq < s_slots[selected].info.boot_seq) {
                selected = i;
            }
        }
    }
    diag_power_slot_t *slot = &s_slots[selected];
    memset(slot, 0, sizeof(*slot));
    slot->info.valid = true;
    slot->info.format_version = DIAG_POWER_FORMAT_VERSION;
    slot->info.boot_seq = boot_seq;
    slot->info.next_sample_seq = 1u;
    if (config != NULL) {
        slot->config = *config;
    } else {
        memset(&slot->config, 0xFF, sizeof(slot->config));
        slot->config.first_err = -1;
        slot->config.error_mask = UINT32_MAX;
    }
    s_current = selected;
    s_have_saved_sample = false;
    memset(&s_last_saved, 0, sizeof(s_last_saved));
    return 0;
}

int diag_power_record(const diag_power_sample_t *sample, bool force_save)
{
    return diag_power_record_reason(sample, DIAG_POWER_SAVE_MANUAL, force_save);
}

int diag_power_record_reason(const diag_power_sample_t *sample, uint8_t save_reason,
                             bool force_save)
{
    if (sample == NULL || s_current >= DIAG_POWER_HISTORY_SLOTS ||
        save_reason >= 8u) {
        return -1;
    }
    diag_power_slot_t *slot = &s_slots[s_current];
    diag_power_sample_t copy = *sample;
    copy.seq = slot->info.next_sample_seq++;
    copy.save_reason = force_save ? save_reason : change_reason(&copy);
    if (slot->info.count == DIAG_POWER_CAPACITY) {
        memmove(&slot->samples[0], &slot->samples[1],
                (DIAG_POWER_CAPACITY - 1u) * sizeof(slot->samples[0]));
        slot->info.count--;
    }
    slot->samples[slot->info.count++] = copy;

    const uint32_t elapsed = copy.uptime_s - slot->info.last_saved_uptime_s;
    const bool periodic = !s_have_saved_sample || copy.uptime_s < slot->info.last_saved_uptime_s ||
                          elapsed >= DIAG_POWER_PERIODIC_SAVE_S;
    const bool event = copy.save_reason != DIAG_POWER_SAVE_PERIODIC &&
                       (copy.uptime_s < slot->info.last_saved_uptime_s ||
                        elapsed >= DIAG_POWER_EVENT_MIN_SAVE_S);
    if (!force_save && !periodic && !event) {
        return 0;
    }
    const uint8_t reason = force_save ? save_reason :
                           (event ? copy.save_reason : DIAG_POWER_SAVE_PERIODIC);
    slot->samples[slot->info.count - 1u].save_reason = reason;
    const int rc = persist(reason);
    if (rc == 0) {
        s_last_saved = slot->samples[slot->info.count - 1u];
        s_have_saved_sample = true;
    }
    return rc;
}

int diag_power_flush(uint8_t reason)
{
    if (s_current < DIAG_POWER_HISTORY_SLOTS && s_slots[s_current].info.valid &&
        s_slots[s_current].info.count > 0u) {
        diag_power_slot_t *slot = &s_slots[s_current];
        slot->samples[slot->info.count - 1u].save_reason = reason;
    }
    const int rc = persist(reason);
    if (rc == 0 && s_current < DIAG_POWER_HISTORY_SLOTS && s_slots[s_current].info.count > 0u) {
        diag_power_slot_t *slot = &s_slots[s_current];
        s_last_saved = slot->samples[slot->info.count - 1u];
        s_have_saved_sample = true;
    }
    return rc;
}

bool diag_power_slot_info(uint8_t slot, diag_power_slot_info_t *out)
{
    if (slot >= DIAG_POWER_SLOT_COUNT || !s_slots[slot].info.valid) {
        return false;
    }
    if (out != NULL) {
        *out = s_slots[slot].info;
    }
    return true;
}

const diag_pmic_config_t *diag_power_config(uint8_t slot)
{
    return slot < DIAG_POWER_SLOT_COUNT && s_slots[slot].info.valid ? &s_slots[slot].config : NULL;
}

const diag_power_sample_t *diag_power_at(uint8_t slot, uint32_t idx)
{
    return slot < DIAG_POWER_SLOT_COUNT && s_slots[slot].info.valid &&
                   idx < s_slots[slot].info.count
               ? &s_slots[slot].samples[idx]
               : NULL;
}

uint8_t diag_power_current_slot(void)
{
    return s_current;
}

uint32_t diag_power_rejected(void)
{
    return s_rejected;
}

bool diag_power_last_save_ok(void)
{
    return s_save_ok;
}

uint32_t diag_power_save_failure_count(void)
{
    return s_save_failures;
}
