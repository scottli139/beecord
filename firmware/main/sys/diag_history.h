#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define DIAG_HISTORY_CAPACITY 16u
#define DIAG_FW_VERSION_SIZE 8u
#define DIAG_RECORD_WIRE_SIZE 64u
#define DIAG_BLOB_HEADER_SIZE 16u
#define DIAG_BLOB_MAX_SIZE (DIAG_BLOB_HEADER_SIZE + DIAG_HISTORY_CAPACITY * DIAG_RECORD_WIRE_SIZE)

enum {
    DIAG_FLAG_RTC_VALID = 1u << 0,
    DIAG_FLAG_RTC_OS = 1u << 1,
    DIAG_FLAG_BATTERY_VALID = 1u << 2,
    DIAG_FLAG_CHARGING = 1u << 3,
    DIAG_FLAG_PMIC_VALID = 1u << 4,
    DIAG_FLAG_TIME_SYNCED = 1u << 5,
};

enum {
    DIAG_SLOT_UNKNOWN = 0,
    DIAG_SLOT_FACTORY = 1,
    DIAG_SLOT_OTA_0 = 2,
    DIAG_SLOT_OTA_1 = 3,
};

enum {
    DIAG_BOARD_UNKNOWN = 0,
    DIAG_BOARD_AMOLED_2_06 = 1,
    DIAG_BOARD_AMOLED_2_16 = 2,
};

typedef struct {
    uint32_t seq;
    uint8_t reset_reason;
    uint8_t pmic_on;
    uint8_t pmic_off;
    uint8_t slot;
    uint16_t flags;
    int16_t utc_offset_min;
    int64_t rtc_local_epoch_s;
    int64_t last_trusted_epoch_ms;
    uint16_t vbat_mv;
    uint8_t battery_pct;
    uint8_t board;
    uint32_t fw_build;
    char fw_version[DIAG_FW_VERSION_SIZE];
    int32_t rtc_err;
    int32_t power_err;
    int32_t pmic_err;
} diag_boot_record_t;

typedef struct {
    int (*load)(void *ctx, uint8_t *buf, uint32_t cap);
    int (*save)(void *ctx, const uint8_t *buf, uint32_t len);
} diag_history_store_t;

void diag_history_init(const diag_history_store_t *store, void *ctx);
int diag_history_append(const diag_boot_record_t *record);
int diag_history_clear(void);
uint32_t diag_history_count(void);
uint32_t diag_history_next_seq(void);
uint32_t diag_history_rejected(void);
const diag_boot_record_t *diag_history_at(uint32_t idx);
bool diag_history_last_save_ok(void);

#ifdef __cplusplus
}
#endif
