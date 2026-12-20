#include "diag_history.h"

#include <stddef.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define DIAG_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define DIAG_EXT_RAM
#endif

#define DIAG_FORMAT_VERSION 1u
#define DIAG_BLOB_SIZE(count) (DIAG_BLOB_HEADER_SIZE + (count) * DIAG_RECORD_WIRE_SIZE)

static DIAG_EXT_RAM diag_boot_record_t s_records[DIAG_HISTORY_CAPACITY];
static DIAG_EXT_RAM uint8_t s_blob[DIAG_BLOB_MAX_SIZE];
static uint32_t s_count;
static uint32_t s_next_seq = 1u;
static uint32_t s_rejected;
static const diag_history_store_t *s_store;
static void *s_ctx;
static bool s_save_ok = true;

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

static void encode_record(uint8_t *out, const diag_boot_record_t *record)
{
    memset(out, 0, DIAG_RECORD_WIRE_SIZE);
    put_u32(out, record->seq);
    out[4] = record->reset_reason;
    out[5] = record->pmic_on;
    out[6] = record->pmic_off;
    out[7] = record->slot;
    put_u16(out + 8, record->flags);
    put_u16(out + 10, (uint16_t)record->utc_offset_min);
    put_u64(out + 12, (uint64_t)record->rtc_local_epoch_s);
    put_u64(out + 20, (uint64_t)record->last_trusted_epoch_ms);
    put_u16(out + 28, record->vbat_mv);
    out[30] = record->battery_pct;
    out[31] = record->board;
    put_u32(out + 32, record->fw_build);
    memcpy(out + 36, record->fw_version, DIAG_FW_VERSION_SIZE);
    put_u32(out + 44, (uint32_t)record->rtc_err);
    put_u32(out + 48, (uint32_t)record->power_err);
    put_u32(out + 52, (uint32_t)record->pmic_err);
    put_u32(out + 60, crc32(out, 60u));
}

static bool decode_record(const uint8_t *in, diag_boot_record_t *record)
{
    if (get_u32(in + 60) != crc32(in, 60u) ||
        memchr(in + 36, '\0', DIAG_FW_VERSION_SIZE) == NULL) {
        return false;
    }
    memset(record, 0, sizeof(*record));
    record->seq = get_u32(in);
    record->reset_reason = in[4];
    record->pmic_on = in[5];
    record->pmic_off = in[6];
    record->slot = in[7];
    record->flags = get_u16(in + 8);
    record->utc_offset_min = (int16_t)get_u16(in + 10);
    record->rtc_local_epoch_s = (int64_t)get_u64(in + 12);
    record->last_trusted_epoch_ms = (int64_t)get_u64(in + 20);
    record->vbat_mv = get_u16(in + 28);
    record->battery_pct = in[30];
    record->board = in[31];
    record->fw_build = get_u32(in + 32);
    memcpy(record->fw_version, in + 36, DIAG_FW_VERSION_SIZE);
    record->rtc_err = (int32_t)get_u32(in + 44);
    record->power_err = (int32_t)get_u32(in + 48);
    record->pmic_err = (int32_t)get_u32(in + 52);
    return record->seq != 0u && record->fw_version[0] != '\0';
}

static void encode_header(uint8_t *out, uint32_t count)
{
    memset(out, 0, DIAG_BLOB_HEADER_SIZE);
    memcpy(out, "BDG1", 4u);
    out[4] = DIAG_FORMAT_VERSION;
    out[5] = DIAG_BLOB_HEADER_SIZE;
    out[6] = (uint8_t)count;
    put_u32(out + 8, s_next_seq);
    put_u32(out + 12, crc32(out, 12u));
}

static bool decode_header(const uint8_t *in, uint32_t len, uint32_t *count, uint32_t *next_seq)
{
    if (len < DIAG_BLOB_HEADER_SIZE || memcmp(in, "BDG1", 4u) != 0 ||
        in[4] != DIAG_FORMAT_VERSION || in[5] != DIAG_BLOB_HEADER_SIZE ||
        in[6] > DIAG_HISTORY_CAPACITY || get_u32(in + 12) != crc32(in, 12u)) {
        return false;
    }
    *count = in[6];
    *next_seq = get_u32(in + 8);
    return len == DIAG_BLOB_SIZE(*count);
}

static int persist(void)
{
    s_save_ok = true;
    if (s_store == NULL || s_store->save == NULL) {
        return 0;
    }
    encode_header(s_blob, s_count);
    for (uint32_t i = 0; i < s_count; ++i) {
        encode_record(s_blob + DIAG_BLOB_HEADER_SIZE + i * DIAG_RECORD_WIRE_SIZE, &s_records[i]);
    }
    if (s_store->save(s_ctx, s_blob, DIAG_BLOB_SIZE(s_count)) < 0) {
        s_save_ok = false;
        return -2;
    }
    return 0;
}

void diag_history_init(const diag_history_store_t *store, void *ctx)
{
    s_store = store;
    s_ctx = ctx;
    s_count = 0;
    s_next_seq = 1u;
    s_rejected = 0;
    s_save_ok = true;
    if (store == NULL || store->load == NULL) {
        return;
    }
    const int n = store->load(ctx, s_blob, sizeof(s_blob));
    if (n < 0) {
        return;
    }
    uint32_t count = 0;
    uint32_t next_seq = 1u;
    if (!decode_header(s_blob, (uint32_t)n, &count, &next_seq)) {
        s_rejected = 1u;
        return;
    }
    s_next_seq = next_seq;
    for (uint32_t i = 0; i < count; ++i) {
        diag_boot_record_t record;
        const uint8_t *wire = s_blob + DIAG_BLOB_HEADER_SIZE + i * DIAG_RECORD_WIRE_SIZE;
        if (!decode_record(wire, &record)) {
            s_rejected++;
            continue;
        }
        s_records[s_count++] = record;
        if (record.seq >= s_next_seq) {
            s_next_seq = record.seq + 1u;
        }
    }
}

int diag_history_append(const diag_boot_record_t *record)
{
    if (record == NULL || record->fw_version[0] == '\0' ||
        memchr(record->fw_version, '\0', DIAG_FW_VERSION_SIZE) == NULL) {
        return -1;
    }
    if (s_count == DIAG_HISTORY_CAPACITY) {
        memmove(&s_records[0], &s_records[1],
                (DIAG_HISTORY_CAPACITY - 1u) * sizeof(s_records[0]));
        s_count--;
    }
    s_records[s_count] = *record;
    s_records[s_count].seq = s_next_seq++;
    s_count++;
    return persist();
}

int diag_history_clear(void)
{
    s_count = 0;
    s_next_seq = 1u;
    s_rejected = 0;
    return persist();
}

uint32_t diag_history_count(void)
{
    return s_count;
}

uint32_t diag_history_next_seq(void)
{
    return s_next_seq;
}

uint32_t diag_history_rejected(void)
{
    return s_rejected;
}

const diag_boot_record_t *diag_history_at(uint32_t idx)
{
    return idx < s_count ? &s_records[idx] : NULL;
}

bool diag_history_last_save_ok(void)
{
    return s_save_ok;
}
