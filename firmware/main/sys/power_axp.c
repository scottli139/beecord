// Beecord AXP2101 实机电源适配实现（power_axp.c，M5.4 二阶段）。
//
// 寄存器依据（X-power AXP2101 数据手册 §6.11 + 官方 XPowersLib 示例）：
//   0x00 STATUS1  bit3  = 电池在位（不在位则本次样本无效；bit0 是限流状态）
//   0x01 STATUS2  bit[6:5] = 充放电态（01 充电 / 10 放电 / 00 待机）
//   0x34/0x35     VBAT ADC（高 6 位 / 低 8 位，LSB 1mV，读 H6L8；高位含调试选择）
//   0xA4          电量百分比 0~100（Fuel Gauge）
//   0x41          2.16 PWR 短／长按中断使能；0x49 bit2/3 长／短按状态（写 1 清除）
//   0x34..0x3D    VBAT/TS/VBUS/VSYS/芯片温度 ADC，周期／事件诊断采样
//   0x20..0x27    启动电源来源与保护配置；0x50..0x57 为电池温度阈值
//   2.16 的 PWR 经 AXP 中断转为 UI 单击，GPIO16 不作为按键输入
//   设备地址 0x34（与 PMIC/RTC/codec 共享总线，仅加设备不加总线）
#include "power_axp.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "keyd.h"
#include "sys/diag_esp.h"
#include "sys/lpm_service.h"
#include "sys/power_guard.h"

#include "ui/ui_task.h"
#include "ui/ui_toast.h"
#include "ui/screen_pwr.h"
#ifdef BEECORD_HAS_MED
#include "med/med_service.h"
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
#include "sys/pwrw_bridge_esp.h"
#endif

static const char *TAG = "power";

#define AXP_ADDR 0x34u
#define REG_STATUS1 0x00u
#define REG_STATUS2 0x01u
#define REG_VBAT_H 0x34u
#define REG_PERCENT 0xA4u

#define POLL_PERIOD_MS 1000u
#define POLL_TASK_PRIO 1 // 电源轮询：低于 UI(3)/按键(2)，1Hz 足够
#ifdef BOARD_UI_FORM_DESK
#define POLL_TASK_STACK 6144u // 2.16 P1b 在 1s 电源任务内执行空闲麦 close/open（codec/I2S/I2C 调用链），留足内部 SRAM 栈余量
#else
#define POLL_TASK_STACK 4096u // 与 RTC 同为 I2C + ESP 日志调用链，预留栈保护余量
#endif
#define PWR_KEY_POLL_PERIOD_MS 100u
#define PWR_KEY_TASK_PRIO 2u
#define PWR_KEY_TASK_STACK 3072u
#define FAIL_LOG_EVERY 32u // 读取失败限频日志

static i2c_master_dev_handle_t s_dev;
static power_guard_t s_guard;
static float s_vbat_mv;
static uint8_t s_raw_pct;
static uint8_t s_last_reg34;
static uint16_t s_last_vbat_mv;
static uint8_t s_last_raw_pct_full;
static bool s_charging;
static uint32_t s_read_ok;
static uint32_t s_read_errs;
static uint32_t s_irq_errs;
static uint32_t s_key_config_errs;
static bool s_key_irq_ready;
static volatile bool s_key_trace_active;
static pwr_key_fsm_t s_key_fsm;
static volatile bool s_flush_requested;
static volatile bool s_exp_pwroff_pending;
static volatile bool s_exp_pwroff_val;
static TaskHandle_t s_power_task_handle;
static bool s_battery_present;
static esp_err_t s_last_sample_err = ESP_ERR_INVALID_STATE;
static diag_pmic_config_t s_boot_config;
static bool s_boot_config_valid;

#ifdef BEECORD_HAS_PWR_WIDGET
// 只读状态缓存：写方仅 power_poll_task（含其调用的 sample_once/do_adc_repair），读者短临界区拷贝。
static portMUX_TYPE s_pwr_cache_mux = portMUX_INITIALIZER_UNLOCKED;
static power_axp_status_snapshot_t s_pwr_cache;
static uint32_t s_consec_sample_errs;
static uint32_t s_adc_repair_count;
static uint32_t s_adc_repair_fails_total;
static volatile bool s_diag_refresh_pending;

#define PWRW_DIAG_REFRESH_COOLDOWN_MS 10000u

static void cache_diag_store(const diag_power_sample_t *sample, esp_err_t err);
static void cache_1hz_store(esp_err_t sample_ret, const power_guard_out_t *gout);
#endif // BEECORD_HAS_PWR_WIDGET

// 寄存器读：先写 reg 地址再读（新驱动单 API 完成 restart）
static esp_err_t sample_once(void);

static uint32_t s_i2c_err_count;
static uint32_t s_i2c_recover_count;
static uint32_t s_i2c_resync_fail_count;

static esp_err_t read_regs_raw(uint8_t reg, uint8_t *buf, uint32_t len)
{
    ESP_RETURN_ON_FALSE(s_dev != NULL, ESP_ERR_INVALID_STATE, TAG, "axp device not ready");
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, pdMS_TO_TICKS(100));
}

// I2C 失败时间线环形插桩（只读诊断，st:1=首读失败 2=探活失败/ID不符 3=重试失败；err 存 esp_err_t 或 ID 不符标记）
#define PWR_I2C_EV_CAP 48u
static volatile uint32_t s_pwr_i2c_ev_t[PWR_I2C_EV_CAP];
static volatile int32_t s_pwr_i2c_ev_err[PWR_I2C_EV_CAP];
static volatile uint32_t s_pwr_i2c_ev_seq[PWR_I2C_EV_CAP];
static volatile uint8_t s_pwr_i2c_ev_st[PWR_I2C_EV_CAP];
static uint32_t s_pwr_i2c_ev_next;

static void pwr_i2c_ev_push(uint8_t stage, int32_t err)
{
    const uint32_t n = __atomic_fetch_add(&s_pwr_i2c_ev_next, 1u, __ATOMIC_RELAXED);
    const uint32_t slot = n % PWR_I2C_EV_CAP;
    s_pwr_i2c_ev_st[slot] = stage;
    s_pwr_i2c_ev_err[slot] = err;
    s_pwr_i2c_ev_t[slot] = (uint32_t)(esp_timer_get_time() / 1000LL);
    s_pwr_i2c_ev_seq[slot] = n + 1u;
}

void power_axp_dump_i2c_events(void)
{
    const uint32_t total = __atomic_load_n(&s_pwr_i2c_ev_next, __ATOMIC_RELAXED);
    const uint32_t start = total > PWR_I2C_EV_CAP ? total - PWR_I2C_EV_CAP : 0u;
    for (uint32_t n = start; n < total; n++) {
        for (uint32_t k = 0; k < PWR_I2C_EV_CAP; k++) {
            if (s_pwr_i2c_ev_seq[k] == n + 1u) {
                printf("i2cev seq=%lu t=%lums st=%u err=0x%lx\n",
                       (unsigned long)(n + 1u), (unsigned long)s_pwr_i2c_ev_t[k],
                       (unsigned)s_pwr_i2c_ev_st[k], (unsigned long)(uint32_t)s_pwr_i2c_ev_err[k]);
                break;
            }
        }
    }
}

static esp_err_t read_regs(uint8_t reg, uint8_t *buf, uint32_t len)
{
    const esp_err_t ret = read_regs_raw(reg, buf, len);
    if (ret == ESP_OK) {
        return ESP_OK;
    }
    __atomic_add_fetch(&s_i2c_err_count, 1u, __ATOMIC_RELAXED);
    pwr_i2c_ev_push(1u, (int32_t)ret);
    // NACK/超时后 IDF 仅复位主机侧 FSM（clear_bus=false），从机寄存器指针可能错位；
    // 100Hz tick 下 3ms 会被 pdMS_TO_TICKS 取整成 0 tick，必须给足 20ms（2 tick）真实退避，
    // 再读固定芯片 ID(0x03==0x4A) 验证地址/指针/ACK 对齐，成功后才重试一次原读。
    vTaskDelay(pdMS_TO_TICKS(20));
    uint8_t chip_id = 0;
    const esp_err_t probe_rc = read_regs_raw(0x03u, &chip_id, 1);
    if (probe_rc != ESP_OK || chip_id != 0x4Au) {
        __atomic_add_fetch(&s_i2c_resync_fail_count, 1u, __ATOMIC_RELAXED);
        pwr_i2c_ev_push(2u, probe_rc != ESP_OK ? (int32_t)probe_rc : (int32_t)(0x10000u | chip_id));
        return ret;
    }
    const esp_err_t retry = read_regs_raw(reg, buf, len);
    if (retry == ESP_OK) {
        __atomic_add_fetch(&s_i2c_recover_count, 1u, __ATOMIC_RELAXED);
    } else {
        pwr_i2c_ev_push(3u, (int32_t)retry);
    }
    return retry;
}

static esp_err_t write_reg(uint8_t reg, uint8_t value)
{
    ESP_RETURN_ON_FALSE(s_dev != NULL, ESP_ERR_INVALID_STATE, TAG, "axp device not ready");
    const uint8_t frame[] = { reg, value };
    return i2c_master_transmit(s_dev, frame, sizeof(frame), pdMS_TO_TICKS(100));
}

esp_err_t power_axp_irq_debug_read(uint8_t enable[3], uint8_t status[3])
{
    ESP_RETURN_ON_FALSE(enable != NULL && status != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "null irq debug output");
    ESP_RETURN_ON_ERROR(read_regs(0x40, enable, 3), TAG, "read INTEN");
    return read_regs(0x48, status, 3);
}

esp_err_t power_axp_raw_debug_read(uint8_t out[9])
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null raw debug output");
    memset(out, 0, 9);
    static const uint8_t regs[9] = { REG_STATUS1, REG_STATUS2, REG_VBAT_H,
                                     REG_VBAT_H + 1u, REG_PERCENT, 0x68u, 0x18u, 0x03u, 0x30u };
    esp_err_t first_err = ESP_OK;
    for (uint8_t i = 0; i < 9u; i++) {
        const esp_err_t ret = read_regs(regs[i], &out[i], 1);
        if (ret != ESP_OK && first_err == ESP_OK) {
            first_err = ret;
        }
    }
    return first_err;
}

esp_err_t power_axp_power_source_debug_read(uint8_t *on, uint8_t *off)
{
    ESP_RETURN_ON_FALSE(on != NULL && off != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "null power source output");
    *on = 0xFF;
    *off = 0xFF;
    const esp_err_t off_ret = read_regs(0x21, off, 1);
    const esp_err_t on_ret = read_regs(0x20, on, 1);
    return off_ret != ESP_OK ? off_ret : on_ret;
}

static void read_diag_group(uint8_t reg, void *out, uint32_t len, uint8_t bit,
                            int32_t *first_err, uint32_t *error_mask)
{
    const esp_err_t ret = read_regs(reg, out, len);
    if (ret != ESP_OK) {
        *error_mask |= 1u << bit;
        if (*first_err == ESP_OK) {
            *first_err = ret;
        }
    }
    // 组间留 1 tick（100Hz 下 10ms）STOP→START 间隔，避免背靠背读写诱发 PMIC 首起 NACK
    vTaskDelay(pdMS_TO_TICKS(10));
}

esp_err_t power_axp_config_diag_read(diag_pmic_config_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null pmic config output");
    memset(out, 0xFF, sizeof(*out));
    out->first_err = ESP_OK;
    out->error_mask = 0;
    read_diag_group(0x20, out->power, sizeof(out->power), 0, &out->first_err, &out->error_mask);
    read_diag_group(0x80, out->dcdc, sizeof(out->dcdc), 1, &out->first_err, &out->error_mask);
    read_diag_group(0x50, out->thermal, sizeof(out->thermal), 2, &out->first_err, &out->error_mask);
    read_diag_group(0x40, out->irq_enable, sizeof(out->irq_enable), 3,
                    &out->first_err, &out->error_mask);
    read_diag_group(0x48, out->irq_status, sizeof(out->irq_status), 4,
                    &out->first_err, &out->error_mask);
    read_diag_group(0x30, &out->adc_ctrl, 1, 5, &out->first_err, &out->error_mask);
    return out->first_err;
}

esp_err_t power_axp_get_boot_config(diag_pmic_config_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null boot config output");
    if (!s_boot_config_valid) {
        memset(out, 0xFF, sizeof(*out));
        out->first_err = ESP_ERR_INVALID_STATE;
        out->error_mask = UINT32_MAX;
        return ESP_ERR_INVALID_STATE;
    }
    *out = s_boot_config;
    return ESP_OK;
}

// 修复 ADC 测量配置：0x30 通道使能（清调试高位/多余 GPADC，保留 TS 位），
// 0x34 bit7:6 与 0x36 bit6（ch_dbg_en 调试复用位）。绝不触碰 DCDC/LDO 开关或保护阈值。
// 各寄存器独立尝试并读回校验；任一读写失败记入 out_ok_all=false。
// ADC 自修复采用 fail-fast：任一寄存器读取或写入/读回校验失败立即返回，绝不在异常总线上继续写后续寄存器。
static esp_err_t repair_adc_config(bool *out_ok_all, bool *out_wrote_any)
{
    bool wrote_any = false;
    esp_err_t err = ESP_OK;

    uint8_t reg30 = 0;
    if (read_regs(0x30, &reg30, 1) != ESP_OK) {
        err = ESP_ERR_INVALID_STATE;
        goto fail;
    }
    if (power_guard_adc_ctrl_bad(reg30)) {
        const uint8_t target = power_guard_adc_ctrl_target(reg30);
        uint8_t back = 0;
        if (write_reg(0x30, target) != ESP_OK || read_regs(0x30, &back, 1) != ESP_OK ||
            power_guard_adc_ctrl_bad(back)) {
            err = ESP_ERR_INVALID_RESPONSE;
            goto fail;
        }
        wrote_any = true;
    }

    uint8_t reg34 = 0;
    if (read_regs(REG_VBAT_H, &reg34, 1) != ESP_OK) {
        err = ESP_ERR_INVALID_STATE;
        goto fail;
    }
    if (power_guard_vbat_h_bad(reg34)) {
        uint8_t back = 0;
        if (write_reg(REG_VBAT_H, (uint8_t)(reg34 & 0x3Fu)) != ESP_OK ||
            read_regs(REG_VBAT_H, &back, 1) != ESP_OK || power_guard_vbat_h_bad(back)) {
            err = ESP_ERR_INVALID_RESPONSE;
            goto fail;
        }
        wrote_any = true;
    }

    uint8_t reg36 = 0;
    if (read_regs(0x36, &reg36, 1) != ESP_OK) {
        err = ESP_ERR_INVALID_STATE;
        goto fail;
    }
    if (power_guard_ts_h_bad(reg36)) {
        uint8_t back = 0;
        if (write_reg(0x36, (uint8_t)(reg36 & 0xBFu)) != ESP_OK ||
            read_regs(0x36, &back, 1) != ESP_OK || power_guard_ts_h_bad(back)) {
            err = ESP_ERR_INVALID_RESPONSE;
            goto fail;
        }
        wrote_any = true;
    }

    if (out_ok_all != NULL) {
        *out_ok_all = true;
    }
    if (out_wrote_any != NULL) {
        *out_wrote_any = wrote_any;
    }
    return ESP_OK;

fail:
    if (out_ok_all != NULL) {
        *out_ok_all = false;
    }
    if (out_wrote_any != NULL) {
        *out_wrote_any = wrote_any;
    }
    return err;
}

// 紧挨着重读 0x30/0x34/0x36 三项调试位：全部读成功且仍有异常才允许进入修复写。
static bool adc_cfg_still_bad_confirmed(void)
{
    uint8_t c30 = 0, c34 = 0, c36 = 0;
    if (read_regs(0x30, &c30, 1) != ESP_OK || read_regs(REG_VBAT_H, &c34, 1) != ESP_OK ||
        read_regs(0x36, &c36, 1) != ESP_OK) {
        return false;
    }
    return power_guard_adc_ctrl_bad(c30) || power_guard_vbat_h_bad(c34) ||
           power_guard_ts_h_bad(c36);
}

// 完整执行一次带前后现场取证的 ADC 自恢复；返回是否实际写入了寄存器。
static bool do_adc_repair(const diag_power_sample_t *pre_sample, uint32_t now_s)
{
    if (!adc_cfg_still_bad_confirmed()) {
        ESP_LOGW(TAG, "PMIC ADC repair skipped: unconfirmed by immediate re-read");
        power_guard_note_repair_result(&s_guard, now_s, true);
        return false;
    }

    diag_power_sample_t before;
    if (pre_sample != NULL) {
        before = *pre_sample;
    } else {
        (void)power_axp_diag_sample(&before);
    }
    // before 仅追加到 RAM 环形窗口，由 after 一次性 persist 落盘，减少异常期 NVS flash 写入。
    (void)diag_esp_record_power_reason(&before, DIAG_POWER_SAVE_REPAIR, false);

    bool ok_all = false;
    bool wrote_any = false;
    const esp_err_t err = repair_adc_config(&ok_all, &wrote_any);
    power_guard_note_repair_result(&s_guard, now_s, ok_all);
#ifdef BEECORD_HAS_PWR_WIDGET
    if (ok_all && wrote_any) {
        __atomic_add_fetch(&s_adc_repair_count, 1u, __ATOMIC_RELAXED);
    }
    if (!ok_all) {
        __atomic_add_fetch(&s_adc_repair_fails_total, 1u, __ATOMIC_RELAXED);
    }
#endif

    (void)sample_once(); // 刷新基础电压/电量缓存（内部仅接纳有效值）
    diag_power_sample_t after;
    (void)power_axp_diag_sample(&after);
    if (wrote_any) {
        after.flags |= DIAG_POWER_FLAG_ADC_REPAIRED;
    }
    (void)diag_esp_record_power_reason(&after, DIAG_POWER_SAVE_REPAIR, true);
    ESP_LOGW(TAG, "PMIC ADC repair okAll=%d wrote=%d err=%s reg30=%02X vbat=%u pct=%u",
             ok_all ? 1 : 0, wrote_any ? 1 : 0, esp_err_to_name(err), after.adc_ctrl,
             (unsigned)after.vbat_mv, (unsigned)after.battery_pct);
    return wrote_any;
}

esp_err_t power_axp_diag_sample(diag_power_sample_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "null power diag output");
    memset(out, 0, sizeof(*out));
    out->rtc_local_epoch_s = -1;
    out->adc_ctrl = 0xFF;
    out->adc_debug = 0xFF;
    memset(out->irq_enable, 0xFF, sizeof(out->irq_enable));
    memset(out->irq_status, 0xFF, sizeof(out->irq_status));
    memset(out->adc_raw, 0xFF, sizeof(out->adc_raw));
    memset(out->status, 0xFF, sizeof(out->status));
    memset(out->protection, 0xFF, sizeof(out->protection));
    memset(out->dcdc, 0xFF, sizeof(out->dcdc));

    float vbat_mv = 0.0f;
    uint8_t smoothed_pct = 0xFF;
    bool charging = false;
    power_axp_get_debug(&vbat_mv, &out->battery_pct, &smoothed_pct, &charging,
                        &out->read_ok, &out->read_errs);
    out->vbat_mv = vbat_mv > 0.0f ? (uint16_t)(vbat_mv + 0.5f) : 0;
    if (s_last_sample_err == ESP_OK) {
        out->flags |= DIAG_POWER_FLAG_BASE_VALID;
    }
    if (s_battery_present) {
        out->flags |= DIAG_POWER_FLAG_BATTERY_PRESENT;
    }
    if (charging) {
        out->flags |= DIAG_POWER_FLAG_CHARGING;
    }

    int32_t first_err = ESP_OK;
    uint32_t error_mask = 0;
    read_diag_group(0x30, &out->adc_ctrl, 1, 0, &first_err, &error_mask);
    read_diag_group(0x34, out->adc_raw, sizeof(out->adc_raw), 1, &first_err, &error_mask);
    read_diag_group(0x40, out->irq_enable, sizeof(out->irq_enable), 2, &first_err, &error_mask);
    read_diag_group(0x48, out->irq_status, sizeof(out->irq_status), 3, &first_err, &error_mask);
    read_diag_group(0x00, out->status, sizeof(out->status), 4, &first_err, &error_mask);
    read_diag_group(0x22, out->protection, sizeof(out->protection), 5, &first_err, &error_mask);
    read_diag_group(0x80, out->dcdc, sizeof(out->dcdc), 6, &first_err, &error_mask);
    out->adc_error_mask = error_mask;
    if ((error_mask & (1u << 1)) == 0u) {
        out->vbat_mv = (uint16_t)(((uint16_t)(out->adc_raw[0] & 0x3Fu) << 8) |
                                  out->adc_raw[1]);
        out->ts_raw = (uint16_t)(((uint16_t)(out->adc_raw[2] & 0x3Fu) << 8) |
                                 out->adc_raw[3]);
        out->vbus_mv = (uint16_t)(((uint16_t)(out->adc_raw[4] & 0x3Fu) << 8) |
                                  out->adc_raw[5]);
        out->vsys_mv = (uint16_t)(((uint16_t)(out->adc_raw[6] & 0x3Fu) << 8) |
                                  out->adc_raw[7]);
        out->die_raw = (uint16_t)(((uint16_t)(out->adc_raw[8] & 0x3Fu) << 8) |
                                  out->adc_raw[9]);
        out->adc_debug = (uint8_t)((out->adc_raw[0] >> 6) | ((out->adc_raw[2] & 0x40u) >> 4));
        out->flags |= DIAG_POWER_FLAG_ADC_VALID;
    }
    if ((error_mask & (1u << 4)) == 0u && (out->status[0] & 0xC0u) == 0u &&
        (out->status[1] & 0x90u) == 0x10u) {
        out->flags |= DIAG_POWER_FLAG_STATUS_VALID;
        out->flags &= ~(DIAG_POWER_FLAG_BATTERY_PRESENT | DIAG_POWER_FLAG_CHARGING);
        if ((out->status[0] & 0x08u) != 0u) {
            out->flags |= DIAG_POWER_FLAG_BATTERY_PRESENT;
        }
        if ((out->status[0] & 0x20u) != 0u) {
            out->flags |= DIAG_POWER_FLAG_VBUS_GOOD;
        }
        if (((out->status[1] >> 5) & 0x03u) == 0x01u) {
            out->flags |= DIAG_POWER_FLAG_CHARGING;
        }
    }
    out->adc_valid_mask = diag_power_adc_valid_mask(out);
    out->sample_err = s_last_sample_err != ESP_OK ? s_last_sample_err : first_err;
    return first_err;
}

static esp_err_t config_pwr_key(void)
{
    uint8_t reg = 0;
    ESP_RETURN_ON_ERROR(read_regs(0x41, &reg, 1), TAG, "read INTEN2");
    ESP_RETURN_ON_ERROR(write_reg(0x41, reg | 0x0Cu), TAG, "write INTEN2");
    ESP_RETURN_ON_ERROR(read_regs(0x41, &reg, 1), TAG, "read back INTEN2");
    ESP_RETURN_ON_FALSE((reg & 0x0Cu) == 0x0Cu, ESP_ERR_INVALID_STATE, TAG,
                        "INTEN2 readback mismatch");
    ESP_RETURN_ON_ERROR(write_reg(0x49, 0x0Fu), TAG, "clear PWR INTSTS");
    pwr_key_fsm_init(&s_key_fsm);
    return ESP_OK;
}

esp_err_t power_axp_key_debug_enable(void)
{
    return config_pwr_key();
}

// 只读按键中断原始序列采样：采样期间暂停后台 PWR IRQ 清除与按键消息投递，
// 按 50ms 间隔读 0x49 并输出全部原始点，用于核实 PMIC 长/短按状态位真实时序。
esp_err_t power_axp_debug_read_regs(uint8_t reg, uint8_t *buf, uint32_t len)
{
    if (buf == NULL || len == 0u || len > 32u) {
        return ESP_ERR_INVALID_ARG;
    }
    return read_regs(reg, buf, len);
}

static uint32_t s_next_rail_check_s;
static uint32_t s_rail_drift_events;
static uint32_t s_rail_fix_ok;
static uint32_t s_rail_fix_fail;

// DCDC 配置守护：读 0x80..0x85 与干净基线比对；发现差异须隔 20ms 二次读值完全一致且 STATUS1 正常
// 才认定为真实漂移（排除 I2C 读毛刺/指针错位）。恢复时只写差异项并逐项读回校验、任一步失败即停。
static bool dcdc_rails_guard_impl(bool do_fix, bool verbose)
{
    uint8_t cur[POWER_GUARD_DCDC_CFG_LEN] = { 0 };
    if (read_regs(0x80, cur, sizeof(cur)) != ESP_OK) {
        if (verbose) {
            printf("rails read 0x80..0x85 failed\n");
        }
        return false;
    }
    if (!power_guard_dcdc_cfg_bad(cur)) {
        if (verbose) {
            printf("rails OK: 0x80..85=%02X%02X%02X%02X%02X%02X drift=%lu fixOk=%lu fixFail=%lu\n",
                   cur[0], cur[1], cur[2], cur[3], cur[4], cur[5],
                   (unsigned long)__atomic_load_n(&s_rail_drift_events, __ATOMIC_RELAXED),
                   (unsigned long)__atomic_load_n(&s_rail_fix_ok, __ATOMIC_RELAXED),
                   (unsigned long)__atomic_load_n(&s_rail_fix_fail, __ATOMIC_RELAXED));
        }
        return true;
    }

    vTaskDelay(pdMS_TO_TICKS(20));
    uint8_t cfm[POWER_GUARD_DCDC_CFG_LEN] = { 0 };
    uint8_t st1 = 0;
    if (read_regs(0x80, cfm, sizeof(cfm)) != ESP_OK ||
        memcmp(cur, cfm, sizeof(cur)) != 0 || power_guard_dcdc_cfg_bad(cfm) == false ||
        read_regs(REG_STATUS1, &st1, 1) != ESP_OK || (st1 & 0x90u) != 0x10u) {
        ESP_LOGW(TAG, "PMIC DCDC cfg mismatch unconfirmed or STATUS1 bad, skip writes");
        if (verbose) {
            printf("rails drift UNCONFIRMED, no writes\n");
        }
        return false;
    }

    __atomic_add_fetch(&s_rail_drift_events, 1u, __ATOMIC_RELAXED);
    uint8_t exp[POWER_GUARD_DCDC_CFG_LEN];
    power_guard_dcdc_cfg_expected(exp);
    ESP_LOGW(TAG, "PMIC DCDC cfg drift %02X%02X%02X%02X%02X%02X -> expected %02X%02X%02X%02X%02X%02X (fix=%d)",
             cfm[0], cfm[1], cfm[2], cfm[3], cfm[4], cfm[5],
             exp[0], exp[1], exp[2], exp[3], exp[4], exp[5], (int)do_fix);
    if (verbose) {
        printf("rails DRIFT: %02X %02X %02X %02X %02X %02X\n", cfm[0], cfm[1], cfm[2],
               cfm[3], cfm[4], cfm[5]);
    }
    if (!do_fix) {
        if (verbose) {
            printf("rails read-only, fix not requested\n");
        }
        return false;
    }

    bool ok = true;
    for (size_t i = 0; i < POWER_GUARD_DCDC_CFG_LEN; ++i) {
        if (cfm[i] == exp[i]) {
            continue;
        }
        const uint8_t reg = (uint8_t)(0x80u + i);
        uint8_t back = 0xFFu;
        if (write_reg(reg, exp[i]) != ESP_OK || read_regs(reg, &back, 1) != ESP_OK ||
            back != exp[i]) {
            ok = false;
            break;
        }
    }
    if (ok) {
        __atomic_add_fetch(&s_rail_fix_ok, 1u, __ATOMIC_RELAXED);
    } else {
        __atomic_add_fetch(&s_rail_fix_fail, 1u, __ATOMIC_RELAXED);
    }
    ESP_LOGW(TAG, "PMIC DCDC cfg restore ok=%d", (int)ok);

    // 由内部 SRAM 栈任务调用（启动 power_axp_start / power_poll_task / console），落一条现场留证。
    diag_power_sample_t sample;
    (void)power_axp_diag_sample(&sample);
    (void)diag_esp_record_power_reason(&sample, DIAG_POWER_SAVE_STATE, true);

    if (verbose) {
        uint8_t after[POWER_GUARD_DCDC_CFG_LEN] = { 0 };
        if (read_regs(0x80, after, sizeof(after)) == ESP_OK) {
            printf("rails AFTER: %02X %02X %02X %02X %02X %02X ok=%d\n", after[0], after[1],
                   after[2], after[3], after[4], after[5], (int)ok);
        }
    }
    return ok;
}

int power_axp_dcdc_rails_cmd(bool do_fix)
{
    return dcdc_rails_guard_impl(do_fix, true) ? 0 : 1;
}

void power_axp_get_i2c_diag(uint32_t out[3])
{
    if (out == NULL) {
        return;
    }
    out[0] = __atomic_load_n(&s_i2c_err_count, __ATOMIC_RELAXED);
    out[1] = __atomic_load_n(&s_i2c_recover_count, __ATOMIC_RELAXED);
    out[2] = __atomic_load_n(&s_i2c_resync_fail_count, __ATOMIC_RELAXED);
}

static TaskHandle_t s_mon_task_handle;
static volatile bool s_mon_stop_req;
static uint32_t s_mon_period_ms;
static uint32_t s_mon_duration_ms;

static void pwr_mon_task(void *arg)
{
    (void)arg;
    const uint32_t period_ms = s_mon_period_ms;
    const uint32_t duration_ms = s_mon_duration_ms;
    printf("# PMON t_ms vbat_mv vbus_mv vsys_mv st1 st2 reg34 err\n");
    fflush(stdout);
    const int64_t start_us = esp_timer_get_time();
    const TickType_t step_ticks = pdMS_TO_TICKS(period_ms) > 0u ? pdMS_TO_TICKS(period_ms) : 1u;
    TickType_t next_wake = xTaskGetTickCount();
    uint32_t min_vbat = UINT32_MAX, min_vbus = UINT32_MAX, min_vsys = UINT32_MAX;
    uint32_t n = 0, errs = 0;
    while (!s_mon_stop_req &&
           (uint32_t)((esp_timer_get_time() - start_us) / 1000LL) < duration_ms) {
        uint8_t adc[10] = { 0 };
        uint8_t st[2] = { 0xFFu, 0xFFu };
        const esp_err_t r_adc = read_regs(0x34, adc, sizeof(adc));
        const esp_err_t r_st = read_regs(0x00, st, sizeof(st));
        const unsigned err_mask = (r_adc != ESP_OK ? 1u : 0u) | (r_st != ESP_OK ? 2u : 0u);
        const uint32_t vbat = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[0] & 0x3Fu) << 8) | adc[1]) : 0u;
        const uint32_t vbus = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[4] & 0x3Fu) << 8) | adc[5]) : 0u;
        const uint32_t vsys = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[6] & 0x3Fu) << 8) | adc[7]) : 0u;
        if (r_adc == ESP_OK) {
            if (vbat < min_vbat) min_vbat = vbat;
            if (vbus < min_vbus) min_vbus = vbus;
            if (vsys < min_vsys) min_vsys = vsys;
        } else {
            errs++;
        }
        const uint32_t t_ms = (uint32_t)((esp_timer_get_time() - start_us) / 1000LL);
        printf("PMON %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %02X %02X %02X %u\n",
               t_ms, vbat, vbus, vsys, st[0], st[1], adc[0], err_mask);
        fflush(stdout);
        n++;
        vTaskDelayUntil(&next_wake, step_ticks);
    }
    printf("PMON_SUM n=%" PRIu32 " errs=%" PRIu32 " min_vbat=%" PRIu32 " min_vbus=%" PRIu32
           " min_vsys=%" PRIu32 " i2cErr=%lu rec=%lu resyncFail=%lu\n",
           n, errs, n == errs ? 0u : min_vbat, n == errs ? 0u : min_vbus,
           n == errs ? 0u : min_vsys,
           (unsigned long)__atomic_load_n(&s_i2c_err_count, __ATOMIC_RELAXED),
           (unsigned long)__atomic_load_n(&s_i2c_recover_count, __ATOMIC_RELAXED),
           (unsigned long)__atomic_load_n(&s_i2c_resync_fail_count, __ATOMIC_RELAXED));
    fflush(stdout);
    s_mon_task_handle = NULL;
    vTaskDelete(NULL);
}

int power_axp_mon_start(uint32_t period_ms, uint32_t duration_ms)
{
    if (period_ms < 5u || period_ms > 1000u || duration_ms < 100u || duration_ms > 300000u) {
        printf("mon range: period 5..1000 ms, duration 0.1..300 s\n");
        return 1;
    }
    if (s_mon_task_handle != NULL) {
        printf("mon already running\n");
        return 1;
    }
    s_mon_stop_req = false;
    s_mon_period_ms = period_ms;
    s_mon_duration_ms = duration_ms;
    // 栈在内部 SRAM（xTaskCreate 默认），低优先级避免抢占 UI/按键/音频
    if (xTaskCreate(pwr_mon_task, "pwr_mon", 4096u, NULL, tskIDLE_PRIORITY + 1u,
                    &s_mon_task_handle) != pdPASS) {
        s_mon_task_handle = NULL;
        printf("mon task create failed\n");
        return 1;
    }
    printf("mon started period=%lu ms duration=%lu s (stop: pwr mon stop)\n",
           (unsigned long)period_ms, (unsigned long)(duration_ms / 1000u));
    return 0;
}

int power_axp_mon_stop(void)
{
    if (s_mon_task_handle == NULL) {
        printf("mon not running\n");
        return 1;
    }
    s_mon_stop_req = true;
    printf("mon stop requested\n");
    return 0;
}

static TaskHandle_t s_pslog_task_handle;
static volatile bool s_pslog_stop_req;
static volatile bool s_pslog_running;
static FILE *s_pslog_file;
static uint32_t s_pslog_lines;
static uint32_t s_pslog_duration_ms;
static uint32_t s_pslog_generation;
static power_axp_pslog_stop_reason_t s_pslog_stop_reason;
static char s_pslog_name[24];
static bool s_slog_prev_med_suppress;
static bool s_pslog_did_suppress;

#ifdef BEECORD_HAS_MED
static bool slog_med_suppress_get(void)
{
    return med_service_diag_suppressed();
}
static void slog_med_suppress_set(bool on)
{
    med_service_diag_set_suppress(on);
}
#else
static bool slog_med_suppress_get(void)
{
    return false;
}
static void slog_med_suppress_set(bool on)
{
    (void)on;
}
#endif

static bool pslog_flush_check(FILE *f)
{
    if (fflush(f) != 0 || ferror(f)) {
        return false;
    }
    return fsync(fileno(f)) == 0;
}

static void pwr_slog_task(void *arg)
{
    (void)arg;
    FILE *f = s_pslog_file;
    const uint32_t duration_ms = s_pslog_duration_ms;
    bool io_err = false;
    if (f != NULL) {
        if (fprintf(f, "t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err\n") < 0 ||
            !pslog_flush_check(f)) {
            io_err = true;
        }
    }
    const int64_t start_us = esp_timer_get_time();
    const TickType_t step_ticks = pdMS_TO_TICKS(1000u) > 0u ? pdMS_TO_TICKS(1000u) : 1u;
    TickType_t next_wake = xTaskGetTickCount();
    while (f != NULL && !io_err && !s_pslog_stop_req &&
           (uint32_t)((esp_timer_get_time() - start_us) / 1000LL) < duration_ms) {
        uint8_t adc[10] = { 0 };
        uint8_t st[2] = { 0xFFu, 0xFFu };
        const esp_err_t r_adc = read_regs(0x34, adc, sizeof(adc));
        const esp_err_t r_st = read_regs(0x00, st, sizeof(st));
        const unsigned err_mask = (r_adc != ESP_OK ? 1u : 0u) | (r_st != ESP_OK ? 2u : 0u);
        const uint32_t vbat = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[0] & 0x3Fu) << 8) | adc[1]) : 0u;
        const uint32_t vbus = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[4] & 0x3Fu) << 8) | adc[5]) : 0u;
        const uint32_t vsys = r_adc == ESP_OK ?
            (uint32_t)(((uint16_t)(adc[6] & 0x3Fu) << 8) | adc[7]) : 0u;
        const uint32_t t_ms = (uint32_t)((esp_timer_get_time() - start_us) / 1000LL);
        const uint32_t up_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (fprintf(f, "%" PRIu32 ",%" PRIu32 ",%02X,%02X,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%02X,%u,%u\n",
                    t_ms, up_ms, st[0], st[1], vbat, vbus, vsys, adc[0],
                    (unsigned)(screen_pwr_is_off() ? 1u : 0u), err_mask) < 0 ||
            !pslog_flush_check(f)) {
            io_err = true;
            break;
        }
        __atomic_add_fetch(&s_pslog_lines, 1u, __ATOMIC_RELAXED);
        vTaskDelayUntil(&next_wake, step_ticks);
    }
    if (f != NULL) {
        fclose(f);
    }
    if (s_pslog_did_suppress) {
        slog_med_suppress_set(s_slog_prev_med_suppress);
        s_pslog_did_suppress = false;
    }
    s_pslog_file = NULL;
    power_axp_pslog_stop_reason_t reason = POWER_AXP_PSLOG_STOP_DURATION;
    if (io_err) {
        reason = POWER_AXP_PSLOG_STOP_IO_ERROR;
    } else if (s_pslog_stop_req) {
        reason = POWER_AXP_PSLOG_STOP_REQUESTED;
    }
    __atomic_store_n(&s_pslog_stop_reason, (int)reason, __ATOMIC_RELAXED);
    __atomic_store_n(&s_pslog_running, false, __ATOMIC_RELEASE);
    printf("PSLOG_DONE name=%s lines=%lu\n", s_pslog_name, (unsigned long)s_pslog_lines);
    fflush(stdout);
    s_pslog_task_handle = NULL;
    vTaskDelete(NULL);
}

int power_axp_pslog_start(const char *name, uint32_t duration_s)
{
    return power_axp_pslog_start_ex(name, duration_s, true);
}

int power_axp_pslog_start_ex(const char *name, uint32_t duration_s, bool suppress_med)
{
    if (name == NULL) {
        return 1;
    }
    const size_t len = strlen(name);
    if (len == 0u || len >= sizeof(s_pslog_name)) {
        printf("slog name length must be 1..%u\n", (unsigned)(sizeof(s_pslog_name) - 1u));
        return 1;
    }
    for (size_t i = 0; i < len; ++i) {
        const char c = name[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            printf("slog name only allows [A-Za-z0-9_-]\n");
            return 1;
        }
    }
    if (duration_s < 10u || duration_s > 1200u) {
        printf("slog duration must be 10..1200 s\n");
        return 1;
    }
    if (s_pslog_task_handle != NULL || __atomic_load_n(&s_pslog_running, __ATOMIC_ACQUIRE)) {
        printf("slog already running\n");
        return 1;
    }
    char path[80];
    snprintf(path, sizeof(path), "%s/PL_%s.CSV", BOARD_SD_MOUNT_POINT, name);
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        printf("slog fopen failed: %s (TF card mounted?)\n", path);
        return 1;
    }
    s_pslog_file = f;
    s_pslog_duration_ms = duration_s * 1000u;
    s_pslog_lines = 0u;
    s_pslog_stop_req = false;
    __atomic_store_n(&s_pslog_stop_reason, (int)POWER_AXP_PSLOG_STOP_NONE, __ATOMIC_RELAXED);
    memset(s_pslog_name, 0, sizeof(s_pslog_name));
    memcpy(s_pslog_name, name, len);
    if (suppress_med) {
        s_slog_prev_med_suppress = slog_med_suppress_get();
        slog_med_suppress_set(true);
        s_pslog_did_suppress = true;
    } else {
        s_pslog_did_suppress = false;
    }
    __atomic_store_n(&s_pslog_running, true, __ATOMIC_RELEASE);
    // 栈在内部 SRAM（xTaskCreate 默认），写 FATFS/SDMMC 不关闭内部 SPI flash cache
    if (xTaskCreate(pwr_slog_task, "pwr_slog", 6144u, NULL, tskIDLE_PRIORITY + 1u,
                    &s_pslog_task_handle) != pdPASS) {
        __atomic_store_n(&s_pslog_running, false, __ATOMIC_RELEASE);
        if (s_pslog_did_suppress) {
            slog_med_suppress_set(s_slog_prev_med_suppress);
            s_pslog_did_suppress = false;
        }
        fclose(f);
        s_pslog_file = NULL;
        s_pslog_task_handle = NULL;
        printf("slog task create failed\n");
        return 1;
    }
    __atomic_add_fetch(&s_pslog_generation, 1u, __ATOMIC_RELAXED);
    printf("slog started file=%s period=1s duration=%lu s med_suppress=%d(RAM)\n", path,
           (unsigned long)duration_s, suppress_med ? 1 : 0);
    return 0;
}

#ifdef BEECORD_HAS_PWR_WIDGET
void power_axp_pslog_request_stop_quiet(void)
{
    s_pslog_stop_req = true;
}
#endif

int power_axp_pslog_stop(void)
{
    if (s_pslog_task_handle == NULL) {
        printf("slog not running\n");
        return 1;
    }
    s_pslog_stop_req = true;
    printf("slog stop requested\n");
    return 0;
}

void power_axp_pslog_status(void)
{
    printf("slog running=%d lines=%lu name=%s\n", power_axp_pslog_running() ? 1 : 0,
           (unsigned long)__atomic_load_n(&s_pslog_lines, __ATOMIC_RELAXED), s_pslog_name);
}

bool power_axp_pslog_running(void)
{
    return __atomic_load_n(&s_pslog_running, __ATOMIC_ACQUIRE);
}

uint32_t power_axp_pslog_lines_written(void)
{
    return __atomic_load_n(&s_pslog_lines, __ATOMIC_RELAXED);
}

uint32_t power_axp_pslog_generation(void)
{
    return __atomic_load_n(&s_pslog_generation, __ATOMIC_RELAXED);
}

power_axp_pslog_stop_reason_t power_axp_pslog_stop_reason(void)
{
    return (power_axp_pslog_stop_reason_t)__atomic_load_n(&s_pslog_stop_reason, __ATOMIC_RELAXED);
}

void power_axp_pslog_get_name(char *out, uint32_t cap)
{
    if (out == NULL || cap == 0u) {
        return;
    }
    uint32_t i = 0u;
    for (; i + 1u < cap && s_pslog_name[i] != '\0'; ++i) {
        out[i] = s_pslog_name[i];
    }
    out[i] = '\0';
}

int power_axp_key_trace(uint32_t duration_ms)
{
    if (duration_ms < 2000u || duration_ms > 30000u) {
        printf("keytrace duration out of range (2000..30000 ms)\n");
        return 1;
    }
    typedef struct {
        uint16_t t_ms;
        uint8_t val;
        uint8_t err;
    } trace_pt_t;
    const uint32_t max_pts = duration_ms / 50u + 4u;
    trace_pt_t *pts = malloc((size_t)max_pts * sizeof(trace_pt_t));
    if (pts == NULL) {
        printf("keytrace no mem\n");
        return 1;
    }

    s_key_trace_active = true;
    // 设备端视觉同步信号：点亮屏幕并弹重要 toast（3s 自动消退），操作者看到提示后再按键
    ui_toast_show("按键采样中", true);
    vTaskDelay(pdMS_TO_TICKS(30));
    const int64_t start_us = esp_timer_get_time();
    TickType_t next_wake = xTaskGetTickCount();
    const TickType_t step_ticks = pdMS_TO_TICKS(50) > 0u ? pdMS_TO_TICKS(50) : 1u;
    uint32_t n = 0;
    uint32_t errs = 0;
    while (n < max_pts) {
        const uint32_t t_ms = (uint32_t)((esp_timer_get_time() - start_us) / 1000LL);
        if (t_ms > duration_ms) {
            break;
        }
        uint8_t val = 0;
        const esp_err_t err = read_regs(0x49, &val, 1);
        if (err != ESP_OK) {
            errs++;
            val = 0;
        } else if ((val & 0x0Fu) != 0u) {
            // 读后立即写 1 清除低 4 位锁存中断，使下一拍读到的是 50ms 内新产生的事件增量
            (void)write_reg(0x49, (uint8_t)(val & 0x0Fu));
        }
        pts[n++] = (trace_pt_t){.t_ms = (uint16_t)t_ms, .val = val, .err = err == ESP_OK ? 0u : 1u};
        if (n % 20u == 1u) {
            // 每 1 秒重弹一次重要 toast（每次重置 3s 计时），让整个采样期提示持续可见且屏幕常亮
            ui_toast_show("按键采样中", true);
        }
        vTaskDelayUntil(&next_wake, step_ticks);
    }
    s_key_trace_active = false;

    // 清掉 trace 期间积累的按键状态位并复位 FSM，避免恢复轮询后补发误触事件
    pwr_key_fsm_init(&s_key_fsm);
    (void)write_reg(0x49, 0x0Fu);

    printf("keytrace begin count=%lu\n", (unsigned long)n);
    for (uint32_t i = 0; i < n; ++i) {
        printf("kt,%u,%u,%u\n", (unsigned)pts[i].t_ms, (unsigned)pts[i].val,
               (unsigned)pts[i].err);
    }
    printf("keytrace end errors=%lu\n", (unsigned long)errs);
    free(pts);
    return errs == 0u ? 0 : 1;
}

// 100ms 轻量轮询 AXP2101 0x49：按实测脉冲（按下 0x02、1.5s 长按 0x04、松手 0x01、短按 0x08）
// 跟踪按键状态机，投递 CLICK 或 LONG_PRESS_4_5S；每次清掉读到的低 4 位状态位防历史残留累积。
static void pwr_key_task(void *arg)
{
    (void)arg;
    uint32_t key_retry_ticks = 0;
    for (;;) {
        // 相对延时：总线异常时不追赶补拍，避免无间隔连读共享 I2C
        vTaskDelay(pdMS_TO_TICKS(PWR_KEY_POLL_PERIOD_MS));
        if (!BOARD_PWR_KEY_IRQ_ENABLED || s_key_trace_active) {
            continue;
        }
        if (!s_key_irq_ready) {
            if (key_retry_ticks > 0u) {
                key_retry_ticks--;
            } else {
                const esp_err_t ret = config_pwr_key();
                if (ret == ESP_OK) {
                    s_key_irq_ready = true;
                    ESP_LOGI(TAG, "PWR key IRQ configured");
                } else {
                    s_key_config_errs++;
                    // 100ms tick 单位：前两次失败后冷却 4s（40 tick），其后 29s（290 tick）
                    key_retry_ticks = s_key_config_errs < 3u ? 40u : 290u;
                    ESP_LOGW(TAG, "PWR key config retry failed: %s",
                             esp_err_to_name(ret));
                }
            }
        }

        uint8_t status = 0;
        const esp_err_t ret = read_regs(0x49, &status, 1);
        const bool ok = (ret == ESP_OK);
        if (!ok) {
            s_irq_errs++;
            if (s_irq_errs % FAIL_LOG_EVERY == 1u) {
                ESP_LOGW(TAG, "PWR IRQ read failed %" PRIu32 " times", s_irq_errs);
            }
        }
        const int64_t now_ms = esp_timer_get_time() / 1000LL;
        uint8_t clear_mask = 0;
        const uint8_t act = pwr_key_fsm_step(&s_key_fsm, ok, status, now_ms, &clear_mask);
        if (ok && clear_mask != 0u) {
            (void)write_reg(0x49, clear_mask);
        }
        if (act == PWR_KEY_FSM_ACT_CLICK) {
            ESP_LOGI(TAG, "PWR short press IRQ");
            const ui_msg_t msg = {
                .src = UI_MSG_SRC_KEY,
                .code = KEYD_KEY_PWR,
                .value = KEYD_EVENT_CLICK,
            };
            (void)ui_msg_post(&msg);
        } else if (act == PWR_KEY_FSM_ACT_LONG_WARN) {
            ESP_LOGI(TAG, "PWR long press 2.5s warning");
            const ui_msg_t msg = {
                .src = UI_MSG_SRC_KEY,
                .code = KEYD_KEY_PWR,
                .value = KEYD_EVENT_LONG_PRESS_4_5S,
            };
            (void)ui_msg_post(&msg);
        } else if (act == PWR_KEY_FSM_ACT_CANCEL_WARN) {
            ESP_LOGI(TAG, "PWR warning cancel on release");
            const ui_msg_t msg = {
                .src = UI_MSG_SRC_KEY,
                .code = KEYD_KEY_PWR,
                .value = KEYD_EVENT_WARN_CANCEL,
            };
            (void)ui_msg_post(&msg);
        }
    }
}

// 单次采样：任意一步失败即返回错误（降级跳过本次，不 abort）
static esp_err_t sample_once(void)
{
    uint8_t st1 = 0;
    uint8_t st2 = 0;
    uint8_t vbat[2] = { 0 };
    uint8_t pct = 0;

    ESP_RETURN_ON_ERROR(read_regs(REG_STATUS1, &st1, 1), TAG, "read STATUS1");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(read_regs(REG_STATUS2, &st2, 1), TAG, "read STATUS2");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(read_regs(REG_VBAT_H, vbat, 2), TAG, "read VBAT");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(read_regs(REG_PERCENT, &pct, 1), TAG, "read PERCENT");

#ifdef BEECORD_HAS_PWR_WIDGET
    portENTER_CRITICAL(&s_pwr_cache_mux);
    s_pwr_cache.vbus_present = (st1 & 0x20u) != 0u;
    s_pwr_cache.vbus_valid = true;
    portEXIT_CRITICAL(&s_pwr_cache_mux);
#endif
    s_battery_present = (st1 & 0x08u) != 0u;
    if (!s_battery_present) {
        return ESP_ERR_NOT_FOUND; // STATUS1 bit3 电池不在位：按无效样本处理
    }
    s_last_reg34 = vbat[0];
    s_last_vbat_mv = (uint16_t)(((uint16_t)(vbat[0] & 0x3Fu) << 8) | vbat[1]);
    s_last_raw_pct_full = pct;
    s_charging = ((st2 >> 5) & 0x03u) == 0x01u;
    // 电压/电量值不可信（含 ch_dbg_en 调试位非 0）时不覆盖最近有效基础值，也不喂平滑/低电状态机
    if (power_guard_values_valid(s_last_reg34, s_last_vbat_mv, s_last_raw_pct_full)) {
        s_vbat_mv = (float)s_last_vbat_mv;
        s_raw_pct = s_last_raw_pct_full;
    }
    return ESP_OK;
}

static void power_poll_task(void *arg)
{
    (void)arg;
    for (;;) {
        // 通知等待超时即 1Hz 周期；收到 flush 请求立即唤醒提前处理
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(POLL_PERIOD_MS));
        if (s_exp_pwroff_pending) {
            const bool val = s_exp_pwroff_val;
            s_exp_pwroff_pending = false;
            const esp_err_t er = diag_esp_set_expected_poweroff(val);
            if (er != ESP_OK) {
                ESP_LOGW(TAG, "set expected poweroff (%d) failed: %s", (int)val,
                         esp_err_to_name(er));
            }
        }
        if (s_flush_requested) {
            s_flush_requested = false;
            // 本任务栈位于内部 SRAM（非 LVGL PSRAM 栈），可安全执行 NVS 写入
            (void)diag_esp_flush_power();
        }
        const uint32_t rail_now_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
        if (rail_now_s >= s_next_rail_check_s) {
            const bool rails_ok = dcdc_rails_guard_impl(true, false);
            s_next_rail_check_s = rail_now_s + (rails_ok ? 10u : 30u);
        }
        // 复用既有 1s 节拍刷新纯策略与 LVGL 允许位（不含麦 I2C 事务，不新建周期任务）
        lpm_service_background_tick();
        const esp_err_t sample_ret = sample_once();
        s_last_sample_err = sample_ret;
        if (sample_ret != ESP_OK) {
            s_read_errs++;
#ifdef BEECORD_HAS_PWR_WIDGET
            s_consec_sample_errs++;
#endif
            if (s_read_errs % FAIL_LOG_EVERY == 1u) {
                ESP_LOGW(TAG, "AXP read failed %" PRIu32 " times（共 %" PRIu32
                             " 次），跳过本次采样",
                         s_read_errs, s_read_ok + s_read_errs);
            }
        } else {
            s_read_ok++;
#ifdef BEECORD_HAS_PWR_WIDGET
            s_consec_sample_errs = 0u;
#endif
        }

        const uint32_t now_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
        power_guard_out_t gout;
        power_guard_feed(&s_guard, now_s, sample_ret == ESP_OK, s_last_reg34, s_last_vbat_mv,
                         s_last_raw_pct_full, s_charging, &gout);
        if (sample_ret == ESP_OK) {
            // 通知 UI：code=显示百分比（0xFF=未知），value=充电位 | 事件位<<1
            // 事件已合并百分比低电确认沿与 3.45V 电压兜底低电确认沿
            ui_msg_t msg = {
                .src = UI_MSG_SRC_PWR,
                .code = (int32_t)gout.ui_pct,
                .value = (int32_t)(s_charging ? 1u : 0u) | ((int32_t)gout.ui_events << 1),
            };
            ui_msg_post(&msg); // 队列满丢弃：1Hz 低采样，下一拍自然恢复
        }

#ifdef BEECORD_HAS_PWR_WIDGET
        cache_1hz_store(sample_ret, &gout);
#endif

        diag_power_sample_t sample;
        bool have_sample = false;
#ifdef BEECORD_HAS_PWR_WIDGET
        esp_err_t diag_err = ESP_OK;
#endif
        if ((gout.actions & POWER_GUARD_ACT_SAMPLE) != 0u) {
#ifdef BEECORD_HAS_PWR_WIDGET
            diag_err = power_axp_diag_sample(&sample);
#else
            (void)power_axp_diag_sample(&sample);
#endif
            have_sample = true;
        }

        bool need_repair = (gout.actions & POWER_GUARD_ACT_REPAIR_ADC) != 0u;
        if (!need_repair && have_sample) {
            const bool ctrl_bad = (sample.adc_error_mask & (1u << 0)) == 0u &&
                                  power_guard_adc_ctrl_bad(sample.adc_ctrl);
            const bool ts_dbg_bad = (sample.adc_error_mask & (1u << 1)) == 0u &&
                                    power_guard_ts_h_bad(sample.adc_raw[2]);
            if ((ctrl_bad || ts_dbg_bad) && power_guard_request_repair(&s_guard, now_s)) {
                need_repair = true;
            }
        }

        bool did_repair = false;
        if (need_repair) {
            did_repair = do_adc_repair(have_sample ? &sample : NULL, now_s);
        }

        if (!did_repair && have_sample) {
            if ((gout.actions & POWER_GUARD_ACT_FORCE_SAVE) != 0u) {
                (void)diag_esp_record_power_reason(&sample, gout.save_reason, true);
            } else {
                (void)diag_esp_record_power(&sample);
            }
            // PWR 中断使能巡检：组读成功但 bit2/3 被异常清掉时交回既有冷却重配流程
            if (BOARD_PWR_KEY_IRQ_ENABLED && s_key_irq_ready &&
                (sample.adc_error_mask & (1u << 2)) == 0u &&
                (sample.irq_enable[1] & 0x0Cu) != 0x0Cu) {
                s_key_irq_ready = false;
                ESP_LOGW(TAG, "PWR IRQ enable lost (%02X), schedule reconfig", sample.irq_enable[1]);
            }
        }
#ifdef BEECORD_HAS_PWR_WIDGET
        if (have_sample) {
            __atomic_store_n(&s_diag_refresh_pending, false, __ATOMIC_RELAXED);
            diag_esp_fill_power_sample(&sample);
            cache_diag_store(&sample, diag_err);
        } else if (__atomic_exchange_n(&s_diag_refresh_pending, false, __ATOMIC_RELAXED)) {
            const uint32_t ref_now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
            const uint32_t ref_age_ms = s_pwr_cache.diag_valid
                                            ? (uint32_t)(ref_now_ms - s_pwr_cache.diag_uptime_ms)
                                            : UINT32_MAX;
            if (ref_age_ms >= PWRW_DIAG_REFRESH_COOLDOWN_MS) {
                diag_power_sample_t ref_sample;
                const esp_err_t ref_err = power_axp_diag_sample(&ref_sample);
                diag_esp_fill_power_sample(&ref_sample);
                cache_diag_store(&ref_sample, ref_err);
            }
        }
#endif
        // 麦空闲关/开的 ES7210 I2C 序列放在本轮 PMIC 采样/守护/落盘完成之后执行，避免 ES7210
        // 电源/时钟切换窗口紧贴本任务下一笔 PMIC 读；发生切换后给共享总线 60ms 静置恢复窗口。
        if (lpm_service_mic_actuator_tick()) {
            vTaskDelay(pdMS_TO_TICKS(60));
        }
#ifdef BEECORD_HAS_PWR_WIDGET
        // W2 只读快照桥 1Hz 发布与 NVS 小 KV 持久化（本任务内部 SRAM 栈上下文）
        pwrw_bridge_tick_1hz();
#endif
    }
}

esp_err_t power_axp_start(void)
{
    i2c_master_bus_handle_t bus = board_i2c_get_handle();
    ESP_RETURN_ON_FALSE(bus != NULL, ESP_ERR_INVALID_STATE, TAG,
                        "board i2c not ready（须在音频/触控初始化之后）");
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP_ADDR,
        .scl_speed_hz = 100000, // 电源低频轮询，100k 足够且对共享总线友好
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &s_dev), TAG,
                        "axp device add failed");
    s_key_irq_ready = false;
    s_battery_present = false;
    s_last_sample_err = ESP_ERR_INVALID_STATE;
    // 启动先检查 DCDC 配置是否被此前总线错写漂移（System Reset 域跨热复位残留），必要时先恢复 3.3V 基线。
    (void)dcdc_rails_guard_impl(true, false);
    const esp_err_t config_ret = power_axp_config_diag_read(&s_boot_config);
    s_boot_config_valid = true;
    if (config_ret != ESP_OK) {
        ESP_LOGW(TAG, "PMIC boot config partial: %s mask=0x%02lX", esp_err_to_name(config_ret),
                 (unsigned long)s_boot_config.error_mask);
    }
    // s_boot_config 保留启动瞬间原始寄存器快照（不改写），另执行 ADC 调试位/使能自恢复
    bool adc_ok_all = false;
    bool adc_wrote = false;
    const esp_err_t adc_ret = repair_adc_config(&adc_ok_all, &adc_wrote);
    if (adc_ret != ESP_OK || !adc_ok_all) {
        s_boot_config.error_mask |= 1u << 6;
        if (s_boot_config.first_err == ESP_OK) {
            s_boot_config.first_err = adc_ret != ESP_OK ? adc_ret : ESP_ERR_INVALID_STATE;
        }
        ESP_LOGW(TAG, "power ADC setup failed: %s", esp_err_to_name(adc_ret));
    }
    uint8_t adc_now = 0xFF;
    (void)read_regs(0x30, &adc_now, 1);
    ESP_LOGI(TAG,
             "PMIC boot on=%02X off=%02X offEn=%02X dcdcUv=%02X voff=%02X adc=%02X irq=%02X%02X%02X",
             s_boot_config.power[0], s_boot_config.power[1], s_boot_config.power[2],
             s_boot_config.power[3], s_boot_config.power[4], s_boot_config.adc_ctrl,
             s_boot_config.irq_status[0], s_boot_config.irq_status[1],
             s_boot_config.irq_status[2]);
    ESP_LOGI(TAG, "PMIC ADC boot repair ok=%d wrote=%d ctrlNow=%02X", adc_ok_all ? 1 : 0,
             adc_wrote ? 1 : 0, adc_now);
    if (BOARD_PWR_KEY_IRQ_ENABLED) {
        const esp_err_t ret = config_pwr_key();
        if (ret == ESP_OK) {
            s_key_irq_ready = true;
        } else {
            // 单次总线失败不能永久禁用电池与 PWR；任务内间隔重试配置。
            ESP_LOGW(TAG, "power key IRQ setup deferred: %s", esp_err_to_name(ret));
        }
    }
    power_guard_init(&s_guard);
    pwr_key_fsm_init(&s_key_fsm);

    BaseType_t ok = xTaskCreate(power_poll_task, "power", POLL_TASK_STACK, NULL,
                                POLL_TASK_PRIO, &s_power_task_handle);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "power task create failed");
    if (BOARD_PWR_KEY_IRQ_ENABLED) {
        const BaseType_t key_ok = xTaskCreate(pwr_key_task, "pwr_key", PWR_KEY_TASK_STACK,
                                              NULL, PWR_KEY_TASK_PRIO, NULL);
        ESP_RETURN_ON_FALSE(key_ok == pdPASS, ESP_ERR_NO_MEM, TAG, "pwr key task create failed");
    }
    ESP_LOGI(TAG, "AXP2101 power polling up (1Hz), PWR key FSM up");
    return ESP_OK;
}

void power_axp_request_power_flush(void)
{
    s_flush_requested = true;
    if (s_power_task_handle != NULL) {
        xTaskNotifyGive(s_power_task_handle);
    }
}

void power_axp_request_expected_poweroff(bool expected)
{
    s_exp_pwroff_val = expected;
    s_exp_pwroff_pending = true;
    if (s_power_task_handle != NULL) {
        xTaskNotifyGive(s_power_task_handle);
    }
}

void power_axp_get_debug(float *vbat_mv, uint8_t *raw_pct, uint8_t *smoothed_pct,
                         bool *charging, uint32_t *read_ok, uint32_t *read_errs)
{
    if (vbat_mv != NULL) {
        *vbat_mv = s_vbat_mv;
    }
    if (raw_pct != NULL) {
        *raw_pct = s_raw_pct;
    }
    if (smoothed_pct != NULL) {
        *smoothed_pct = power_display_pct(&s_guard.power);
    }
    if (charging != NULL) {
        *charging = s_charging;
    }
    if (read_ok != NULL) {
        *read_ok = s_read_ok;
    }
    if (read_errs != NULL) {
        *read_errs = s_read_errs;
    }
}

#ifdef BEECORD_HAS_PWR_WIDGET
static void cache_diag_store(const diag_power_sample_t *sample, esp_err_t err)
{
    if (sample == NULL) {
        return;
    }
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    portENTER_CRITICAL(&s_pwr_cache_mux);
    s_pwr_cache.diag = *sample;
    s_pwr_cache.diag_valid = true;
    s_pwr_cache.diag_uptime_ms = now_ms;
    s_pwr_cache.diag_seq++;
    s_pwr_cache.diag_last_err = (int32_t)err;
    portEXIT_CRITICAL(&s_pwr_cache_mux);
}

static void cache_1hz_store(esp_err_t sample_ret, const power_guard_out_t *gout)
{
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    const uint32_t rail_drift = __atomic_load_n(&s_rail_drift_events, __ATOMIC_RELAXED);
    const uint32_t rail_ok = __atomic_load_n(&s_rail_fix_ok, __ATOMIC_RELAXED);
    const uint32_t rail_fail = __atomic_load_n(&s_rail_fix_fail, __ATOMIC_RELAXED);
    const uint32_t adc_rep = __atomic_load_n(&s_adc_repair_count, __ATOMIC_RELAXED);
    const uint32_t adc_fail = __atomic_load_n(&s_adc_repair_fails_total, __ATOMIC_RELAXED);
    uint32_t i2c_d[3] = { 0 };
    power_axp_get_i2c_diag(i2c_d);
    portENTER_CRITICAL(&s_pwr_cache_mux);
    s_pwr_cache.sample_ok = (sample_ret == ESP_OK);
    s_pwr_cache.sample_uptime_ms = now_ms;
    s_pwr_cache.vbat_mv = (uint16_t)(s_vbat_mv > 0.0f ? (s_vbat_mv + 0.5f) : 0.0f);
    s_pwr_cache.last_raw_vbat_mv = s_last_vbat_mv;
    s_pwr_cache.last_reg34 = s_last_reg34;
    s_pwr_cache.raw_pct = s_raw_pct;
    s_pwr_cache.ui_pct = gout->ui_pct;
    s_pwr_cache.smoothed_pct = power_display_pct(&s_guard.power);
    s_pwr_cache.pct_known = (gout->ui_pct != POWER_PCT_UNKNOWN);
    s_pwr_cache.charging = s_charging;
    s_pwr_cache.battery_present = s_battery_present;
    s_pwr_cache.read_ok = s_read_ok;
    s_pwr_cache.read_errs = s_read_errs;
    s_pwr_cache.consec_sample_errs = s_consec_sample_errs;
    s_pwr_cache.low_pct_confirmed = power_is_low(&s_guard.power);
    s_pwr_cache.vlow_confirmed = s_guard.vlow_confirmed;
    s_pwr_cache.low_track = s_guard.low_track;
    s_pwr_cache.low_count = s_guard.power.low_count;
    s_pwr_cache.rail_drift_events = rail_drift;
    s_pwr_cache.rail_fix_ok = rail_ok;
    s_pwr_cache.rail_fix_fail = rail_fail;
    s_pwr_cache.adc_repair_count = adc_rep;
    s_pwr_cache.adc_repair_fails_total = adc_fail;
    s_pwr_cache.i2c_first_err = i2c_d[0];
    s_pwr_cache.i2c_recover_ok = i2c_d[1];
    s_pwr_cache.i2c_resync_fail = i2c_d[2];
    portEXIT_CRITICAL(&s_pwr_cache_mux);
}

void power_axp_get_status_snapshot(power_axp_status_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    portENTER_CRITICAL(&s_pwr_cache_mux);
    *out = s_pwr_cache;
    portEXIT_CRITICAL(&s_pwr_cache_mux);
    out->sample_age_ms = out->sample_uptime_ms != 0u ? (uint32_t)(now_ms - out->sample_uptime_ms)
                                                    : UINT32_MAX;
    out->diag_age_ms = out->diag_valid ? (uint32_t)(now_ms - out->diag_uptime_ms) : UINT32_MAX;
}

void power_axp_request_diag_sample_refresh(void)
{
    __atomic_store_n(&s_diag_refresh_pending, true, __ATOMIC_RELEASE);
    if (s_power_task_handle != NULL) {
        xTaskNotifyGive(s_power_task_handle);
    }
}
#endif // BEECORD_HAS_PWR_WIDGET
