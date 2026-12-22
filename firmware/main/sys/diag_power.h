#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define DIAG_POWER_HISTORY_SLOTS 4u
#define DIAG_POWER_INCIDENT_SLOT DIAG_POWER_HISTORY_SLOTS
#define DIAG_POWER_SLOT_COUNT (DIAG_POWER_HISTORY_SLOTS + 1u)
#define DIAG_POWER_CAPACITY 12u
#define DIAG_POWER_FORMAT_VERSION_2 2u
#define DIAG_POWER_FORMAT_VERSION_3 3u
#define DIAG_POWER_FORMAT_VERSION DIAG_POWER_FORMAT_VERSION_3
#define DIAG_POWER_RECORD_V2_WIRE_SIZE 80u
#define DIAG_POWER_RECORD_WIRE_SIZE 96u
#define DIAG_POWER_BLOB_HEADER_SIZE 72u
#define DIAG_POWER_BLOB_MAX_SIZE \
    (DIAG_POWER_BLOB_HEADER_SIZE + DIAG_POWER_CAPACITY * DIAG_POWER_RECORD_WIRE_SIZE)
#define DIAG_POWER_PERIODIC_SAVE_S 30u
#define DIAG_POWER_EVENT_MIN_SAVE_S 30u

enum {
    DIAG_POWER_FLAG_BASE_VALID = 1u << 0,
    DIAG_POWER_FLAG_ADC_VALID = 1u << 1,
    DIAG_POWER_FLAG_CHARGING = 1u << 2,
    DIAG_POWER_FLAG_RTC_VALID = 1u << 3,
    DIAG_POWER_FLAG_BLE_RUNNING = 1u << 4,
    DIAG_POWER_FLAG_BLE_CONNECTED = 1u << 5,
    DIAG_POWER_FLAG_BLE_SUBSCRIBED = 1u << 6,
    DIAG_POWER_FLAG_SD_MOUNTED = 1u << 7,
    DIAG_POWER_FLAG_SCREEN_OFF = 1u << 8,
    DIAG_POWER_FLAG_BATTERY_PRESENT = 1u << 9,
    DIAG_POWER_FLAG_ESP_TEMP_VALID = 1u << 10,
    DIAG_POWER_FLAG_VBUS_GOOD = 1u << 11,
    DIAG_POWER_FLAG_STATUS_VALID = 1u << 12,
    DIAG_POWER_FLAG_ADC_REPAIRED = 1u << 13,
};

enum {
    DIAG_ADC_VALID_VBAT = 1u << 0,
    DIAG_ADC_VALID_TS = 1u << 1,
    DIAG_ADC_VALID_VBUS = 1u << 2,
    DIAG_ADC_VALID_VSYS = 1u << 3,
    DIAG_ADC_VALID_DIE = 1u << 4,
    DIAG_ADC_VALID_CTRL = 1u << 5,
};

enum {
    DIAG_POWER_SAVE_PERIODIC = 0,
    DIAG_POWER_SAVE_MANUAL = 1,
    DIAG_POWER_SAVE_STATE = 2,
    DIAG_POWER_SAVE_ERROR = 3,
    DIAG_POWER_SAVE_VOLTAGE = 4,
    DIAG_POWER_SAVE_TEMPERATURE = 5,
    DIAG_POWER_SAVE_LOW_VOLT = 6,
    DIAG_POWER_SAVE_REPAIR = 7,
};

typedef struct {
    int32_t first_err;
    uint32_t error_mask;
    uint8_t power[8];
    uint8_t dcdc[7];
    uint8_t thermal[8];
    uint8_t irq_enable[3];
    uint8_t irq_status[3];
    uint8_t adc_ctrl;
} diag_pmic_config_t;

typedef struct {
    uint32_t seq;
    int64_t rtc_local_epoch_s;
    uint32_t uptime_s;
    uint16_t vbat_mv;
    uint16_t vbus_mv;
    uint16_t vsys_mv;
    uint16_t die_raw;
    uint16_t ts_raw;
    uint16_t flags;
    uint8_t battery_pct;
    uint8_t rec_state;
    uint8_t irq_status[3];
    uint8_t irq_enable[3];
    uint8_t adc_ctrl;
    int32_t sample_err;
    uint32_t read_ok;
    uint32_t read_errs;
    uint32_t internal_free;
    uint32_t internal_min;
    int16_t esp_temp_cdec;
    uint8_t adc_raw[10];
    uint32_t adc_error_mask;
    uint8_t save_reason;
    uint8_t status[2];
    uint8_t adc_valid_mask;
    uint8_t adc_debug;
    uint8_t protection[3];
    uint8_t dcdc[7];
} diag_power_sample_t;

typedef struct {
    bool valid;
    uint8_t format_version;
    uint32_t boot_seq;
    uint32_t count;
    uint32_t next_sample_seq;
    uint32_t saves;                 // 仅计成功落盘次数（写失败回滚不虚增）
    uint32_t last_saved_uptime_s;
    uint8_t last_save_reason;
} diag_power_slot_info_t;

typedef struct {
    int (*load)(void *ctx, uint8_t slot, uint8_t *buf, uint32_t cap);
    int (*save)(void *ctx, uint8_t slot, const uint8_t *buf, uint32_t len);
} diag_power_store_t;

void diag_power_init(const diag_power_store_t *store, void *ctx);
uint8_t diag_power_adc_valid_mask(const diag_power_sample_t *sample);
int diag_power_capture_poweron(uint32_t new_boot_seq);
bool diag_power_should_capture_incident(bool is_poweron_reset,
                                        bool expected_manual_poweroff);
int diag_power_start(uint32_t boot_seq, const diag_pmic_config_t *config);
int diag_power_record(const diag_power_sample_t *sample, bool force_save);
int diag_power_record_reason(const diag_power_sample_t *sample, uint8_t save_reason,
                             bool force_save);
int diag_power_flush(uint8_t reason);
bool diag_power_slot_info(uint8_t slot, diag_power_slot_info_t *out);
const diag_pmic_config_t *diag_power_config(uint8_t slot);
const diag_power_sample_t *diag_power_at(uint8_t slot, uint32_t idx);
uint8_t diag_power_current_slot(void);
uint32_t diag_power_rejected(void);
bool diag_power_last_save_ok(void);
// 本启动累计写盘失败次数（历史窗口或事故快照写失败均计入，重启重新计数；
// last_save_ok 只反映最近一次结果，二者一起看避免重启后 saveOk=1 掩盖历史失败）。
uint32_t diag_power_save_failure_count(void);

#ifdef __cplusplus
}
#endif
