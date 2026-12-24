#include "orient_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "orient_policy.h"
#include "screen_pwr.h"
#include "settings.h"

static const char *TAG = "orient";

// QMI8658A/C 共用寄存器子集（仅加速度计，陀螺仪与中断保持关闭）
#define QMI_REG_WHO_AM_I 0x00u
#define QMI_WHO_AM_I_VAL 0x05u
#define QMI_REG_CTRL1 0x02u
#define QMI_CTRL1_ADDR_AI 0x40u
#define QMI_REG_CTRL2 0x03u
#define QMI_CTRL2_4G_125HZ 0x16u // aFS=001(±4g) | aODR=0110(125Hz Normal)
#define QMI_REG_CTRL5 0x06u
#define QMI_CTRL5_ALPF 0x03u     // aLPF_EN=1, aLPF_MODE=01（与官方重力示例一致）
#define QMI_REG_CTRL7 0x08u
#define QMI_CTRL7_ACC_EN 0x01u
#define QMI_REG_AX_L 0x35u
#define QMI_REG_RST_RESULT 0x4Du
#define QMI_RST_RESULT_VAL 0x80u
#define QMI_REG_RESET 0x60u
#define QMI_RESET_CMD 0xB0u

#define IMU_I2C_SPEED_HZ CONFIG_BSP_I2C_CLK_SPEED_HZ // 跟随 BSP 总线频率（400kHz），避免设备间切频
// 与 i2cscan 一致给 200ms：共享总线 NACK/忙清理与恢复超出短超时，50ms 会把正常器件误报为 ESP_ERR_TIMEOUT
#define IMU_READ_TIMEOUT_MS 200u
#define WAKE_READ_TIMEOUT_MS 100u
#define IMU_SAMPLE_PERIOD_MS 100u

// ±4g 量程下 1g ≈ 8192 LSB：合成范数合理窗口约 0.39g~2.25g，过滤全 0/总线错位垃圾样本
#define IMU_NORM2_MIN 10000000LL
#define IMU_NORM2_MAX 340000000LL

// 锁纪律（严格偏序，无循环等待）：
// - s_imu_io_mu 保护 s_imu_dev 生命周期与所有 IMU I²C 事务；持有期间绝不拿 s_mu 或 LVGL 锁。
// - s_mu 仅保护纯内存策略/缓存字段，持有期间绝不拿任何其它锁（叶子锁）。
// - LVGL 锁（board_display_lock）内允许短暂拿 s_mu（唤醒路径），但不持 s_mu 去拿 LVGL 锁。
static SemaphoreHandle_t s_imu_io_mu;
static SemaphoreHandle_t s_mu;
static i2c_master_dev_handle_t s_imu_dev;
static uint8_t s_imu_addr;
static volatile bool s_imu_online;
static bool s_started;

static orient_policy_t s_policy;
static int16_t s_last_ax;
static int16_t s_last_ay;
static int16_t s_last_az;

static uint32_t s_i2c_errs;
static uint32_t s_imu_init_stage; // 最近一次 imu_init 阶段码（0=成功）
// 诊断快照：两个候选地址最近一次 probe 结果与 WHO_AM_I 读取结果/字节
static int32_t s_diag_probe_ret[2] = {-1, -1};
static int32_t s_diag_who_ret[2] = {-1, -1};
static uint8_t s_diag_who_id[2] = {0, 0};
static int16_t s_diag_last_xyz[3];
static int32_t s_diag_last_xyz_ret;

static esp_err_t imu_read_reg_locked(uint8_t reg, uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    if (s_imu_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_transmit_receive(s_imu_dev, &reg, 1, buf, len,
                                       pdMS_TO_TICKS(timeout_ms));
}

static esp_err_t imu_write_reg_locked(uint8_t reg, uint8_t val)
{
    if (s_imu_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t tx[2] = {reg, val};
    return i2c_master_transmit(s_imu_dev, tx, sizeof(tx), pdMS_TO_TICKS(IMU_READ_TIMEOUT_MS));
}

static bool accel_sample_plausible(int16_t ax, int16_t ay, int16_t az)
{
    const int64_t x = ax;
    const int64_t y = ay;
    const int64_t z = az;
    const int64_t norm2 = x * x + y * y + z * z;
    return norm2 >= IMU_NORM2_MIN && norm2 <= IMU_NORM2_MAX;
}

// 调用方须已持有 s_imu_io_mu（内部不再拿其它锁）
static esp_err_t imu_read_accel_locked(int16_t *ax, int16_t *ay, int16_t *az, uint32_t timeout_ms)
{
    uint8_t raw[6] = {0};
    const esp_err_t ret = imu_read_reg_locked(QMI_REG_AX_L, raw, sizeof(raw), timeout_ms);
    if (ret != ESP_OK) {
        s_diag_last_xyz_ret = (int32_t)ret;
        return ret;
    }
    const int16_t x = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
    const int16_t y = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
    const int16_t z = (int16_t)((uint16_t)raw[4] | ((uint16_t)raw[5] << 8));
    s_diag_last_xyz[0] = x;
    s_diag_last_xyz[1] = y;
    s_diag_last_xyz[2] = z;
    s_diag_last_xyz_ret = 0;
    if (!accel_sample_plausible(x, y, z)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    *ax = x;
    *ay = y;
    *az = z;
    return ESP_OK;
}

static esp_err_t read_accel_safe(int16_t *ax, int16_t *ay, int16_t *az, uint32_t timeout_ms)
{
    if (s_imu_io_mu == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_imu_io_mu, portMAX_DELAY);
    const esp_err_t ret = imu_read_accel_locked(ax, ay, az, timeout_ms);
    xSemaphoreGive(s_imu_io_mu);
    return ret;
}

// 探测与配置初始化（内部持 s_imu_io_mu，不拿 LVGL/s_mu）：
// 默认不做软复位（上电默认状态直接写配置）；with_reset=true 时按官方库给足软复位恢复时间
// （RST_RESULT 最长轮询 600ms）后再配置，避免在内部 MCU 复位/固件加载未完成时写配置。
static esp_err_t imu_init_locked(bool with_reset, int16_t *out_first_ax, int16_t *out_first_ay,
                                 int16_t *out_first_az)
{
    i2c_master_bus_handle_t bus = board_i2c_get_handle();
    if (bus == NULL) {
        s_imu_init_stage = 1;
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t candidates[] = {0x6Bu, 0x6Au}; // 2.16 已实测 0x6B，兼容 0x6A 批次
    bool found = false;
    esp_err_t last_err = ESP_ERR_NOT_FOUND;

    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        const esp_err_t pret = i2c_master_probe(bus, candidates[i], pdMS_TO_TICKS(200));
        s_diag_probe_ret[i] = (int32_t)pret;
        if (pret != ESP_OK) {
            last_err = pret;
            continue;
        }
        const i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = candidates[i],
            .scl_speed_hz = IMU_I2C_SPEED_HZ,
        };
        i2c_master_dev_handle_t dev = NULL;
        const esp_err_t aret = i2c_master_bus_add_device(bus, &cfg, &dev);
        if (aret != ESP_OK || dev == NULL) {
            s_diag_who_ret[i] = (int32_t)aret;
            last_err = aret;
            continue;
        }
        uint8_t id = 0;
        const esp_err_t rret = i2c_master_transmit_receive(dev, &(uint8_t){QMI_REG_WHO_AM_I}, 1,
                                                           &id, 1, pdMS_TO_TICKS(200));
        s_diag_who_ret[i] = (int32_t)rret;
        s_diag_who_id[i] = id;
        if (rret == ESP_OK && id == QMI_WHO_AM_I_VAL) {
            if (s_imu_dev != NULL) {
                (void)i2c_master_bus_rm_device(s_imu_dev);
            }
            s_imu_dev = dev;
            s_imu_addr = candidates[i];
            found = true;
            break;
        }
        (void)i2c_master_bus_rm_device(dev);
        last_err = (rret != ESP_OK) ? rret : ESP_ERR_INVALID_RESPONSE;
    }
    if (!found) {
        s_imu_init_stage = 2;
        return last_err;
    }

    if (with_reset) {
        esp_err_t rret = imu_write_reg_locked(QMI_REG_RESET, QMI_RESET_CMD);
        if (rret != ESP_OK) {
            s_imu_init_stage = 3;
            return rret;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
        bool rst_ok = false;
        const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(600);
        while ((int32_t)(deadline - xTaskGetTickCount()) > 0) {
            uint8_t rr = 0;
            if (imu_read_reg_locked(QMI_REG_RST_RESULT, &rr, 1, IMU_READ_TIMEOUT_MS) == ESP_OK &&
                rr == QMI_RST_RESULT_VAL) {
                rst_ok = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(15));
        }
        if (!rst_ok) {
            ESP_LOGW(TAG, "QMI8658 RST_RESULT not confirmed within budget, continue config");
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    // 显式写 0x40：bit6 SPI_AI=1 地址自增、bit5 SPI_BE=0 小端输出
    esp_err_t ret = imu_write_reg_locked(QMI_REG_CTRL1, QMI_CTRL1_ADDR_AI);
    if (ret == ESP_OK) {
        ret = imu_write_reg_locked(QMI_REG_CTRL7, 0x00);
    }
    if (ret == ESP_OK) {
        ret = imu_write_reg_locked(QMI_REG_CTRL2, QMI_CTRL2_4G_125HZ);
    }
    if (ret == ESP_OK) {
        ret = imu_write_reg_locked(QMI_REG_CTRL5, QMI_CTRL5_ALPF);
    }
    if (ret == ESP_OK) {
        ret = imu_write_reg_locked(QMI_REG_CTRL7, QMI_CTRL7_ACC_EN);
    }
    if (ret != ESP_OK) {
        s_imu_init_stage = 4;
        return ret;
    }

    // 先丢弃前 3 帧启动过渡数据（每 20ms 一读，约 60ms 建立窗口），再最多试 15 次取稳定样本
    for (int warm = 0; warm < 3; warm++) {
        int16_t ax = 0, ay = 0, az = 0;
        (void)imu_read_accel_locked(&ax, &ay, &az, IMU_READ_TIMEOUT_MS);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    for (int i = 0; i < 15; i++) {
        int16_t ax = 0, ay = 0, az = 0;
        if (imu_read_accel_locked(&ax, &ay, &az, IMU_READ_TIMEOUT_MS) == ESP_OK) {
            s_imu_init_stage = 0;
            if (out_first_ax != NULL) {
                *out_first_ax = ax;
                *out_first_ay = ay;
                *out_first_az = az;
            }
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    s_imu_init_stage = 5;
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t run_imu_init(bool with_reset)
{
    if (s_imu_io_mu == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    int16_t fx = 0, fy = 0, fz = 0;
    xSemaphoreTake(s_imu_io_mu, portMAX_DELAY);
    const esp_err_t ret = imu_init_locked(with_reset, &fx, &fy, &fz);
    xSemaphoreGive(s_imu_io_mu);
    __atomic_store_n(&s_imu_online, ret == ESP_OK, __ATOMIC_RELAXED);
    if (ret == ESP_OK) {
        xSemaphoreTake(s_mu, portMAX_DELAY);
        s_last_ax = fx;
        s_last_ay = fy;
        s_last_az = fz;
        xSemaphoreGive(s_mu);
    }
    return ret;
}

// 应用方向到显示与触摸（自己获取 LVGL 锁；用于后台任务与控制台命令上下文）
static esp_err_t apply_direction_display(bool inverted)
{
    if (!board_display_lock(200)) {
        return ESP_ERR_TIMEOUT;
    }
    const esp_err_t ret = board_display_rotation_set(inverted);
    board_display_unlock();
    return ret;
}

void orient_service_on_screen_wake(void)
{
    if (s_mu == NULL || s_imu_io_mu == NULL) {
        return;
    }
    xSemaphoreTake(s_mu, portMAX_DELAY);
    const bool need_imu = s_imu_online && s_policy.mode == ORIENT_MODE_AUTO;
    xSemaphoreGive(s_mu);

    if (need_imu) {
        int32_t sx = 0, sy = 0, sz = 0;
        int got = 0;
        for (int attempt = 0; attempt < 3 && got < 2; attempt++) {
            int16_t ax = 0, ay = 0, az = 0;
            if (read_accel_safe(&ax, &ay, &az, WAKE_READ_TIMEOUT_MS) == ESP_OK) {
                sx += ax;
                sy += ay;
                sz += az;
                got++;
            } else {
                __atomic_add_fetch(&s_i2c_errs, 1u, __ATOMIC_RELAXED);
            }
            if (got < 2 && attempt < 2) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }
        if (got > 0) {
            const int16_t mx = (int16_t)(sx / got);
            const int16_t my = (int16_t)(sy / got);
            const int16_t mz = (int16_t)(sz / got);
            xSemaphoreTake(s_mu, portMAX_DELAY);
            const int cand = orient_policy_classify(&s_policy, mx, my, mz);
            if (cand >= 0) {
                orient_policy_set_inverted_now(&s_policy, cand != 0);
            }
            s_last_ax = mx;
            s_last_ay = my;
            s_last_az = mz;
            xSemaphoreGive(s_mu);
        }
    }

    // 本函数调用方已持 LVGL 锁（且面板已唤醒/黑层保护内）：直接写 MADCTL 与触摸 flags
    bool target_inv = false;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    target_inv = s_policy.inverted;
    xSemaphoreGive(s_mu);
    const esp_err_t ret = board_display_rotation_set(target_inv);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "wake rotation apply failed: %s", esp_err_to_name(ret));
    }
}

static void orient_task(void *arg)
{
    (void)arg;
    uint32_t fail_streak = 0;
    uint32_t offline_wait_ms = 1500; // 先让开机共享 I²C 业务稳定 1.5s 再做首次探测
    uint32_t offline_elapsed_ms = 0;
    uint32_t retry_count = 0;
    for (;;) {
        if (!__atomic_load_n(&s_imu_online, __ATOMIC_RELAXED)) {
            // 离线退避重试：probe 不过绝不写总线；连续多次无复位配置失败才允许一次软复位尝试
            if (offline_elapsed_ms >= offline_wait_ms) {
                const bool with_reset = (retry_count > 0 && retry_count % 3u == 2u);
                if (run_imu_init(with_reset) == ESP_OK) {
                    ESP_LOGI(TAG, "QMI8658 online at 0x%02X (bg, rst=%d)", (unsigned)s_imu_addr,
                             (int)with_reset);
                    offline_wait_ms = 1500;
                    offline_elapsed_ms = 0;
                    retry_count = 0;
                    fail_streak = 0;
                    // 重连成功立即按当前姿态对齐方向（AUTO 模式）
                    xSemaphoreTake(s_mu, portMAX_DELAY);
                    if (s_policy.mode == ORIENT_MODE_AUTO) {
                        const int cand = orient_policy_classify(&s_policy, s_last_ax, s_last_ay,
                                                               s_last_az);
                        if (cand >= 0) {
                            orient_policy_set_inverted_now(&s_policy, cand != 0);
                        }
                    }
                    const bool inv = s_policy.inverted;
                    xSemaphoreGive(s_mu);
                    (void)apply_direction_display(inv);
                    continue;
                }
                retry_count++;
                offline_elapsed_ms = 0;
                if (offline_wait_ms < 3000u) {
                    offline_wait_ms = 3000u;
                } else if (offline_wait_ms < 10000u) {
                    offline_wait_ms = 10000u;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            offline_elapsed_ms += 100u;
            continue;
        }
        offline_wait_ms = 3000u;
        offline_elapsed_ms = 0;

        xSemaphoreTake(s_mu, portMAX_DELAY);
        const bool auto_mode = (s_policy.mode == ORIENT_MODE_AUTO);
        xSemaphoreGive(s_mu);

        if (!auto_mode || screen_pwr_is_off()) {
            xSemaphoreTake(s_mu, portMAX_DELAY);
            orient_policy_clear_candidate(&s_policy);
            xSemaphoreGive(s_mu);
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        int16_t ax = 0, ay = 0, az = 0;
        if (read_accel_safe(&ax, &ay, &az, IMU_READ_TIMEOUT_MS) == ESP_OK) {
            fail_streak = 0;
            bool inv = false;
            xSemaphoreTake(s_mu, portMAX_DELAY);
            const bool changed = orient_policy_feed(&s_policy, ax, ay, az, &inv);
            s_last_ax = ax;
            s_last_ay = ay;
            s_last_az = az;
            xSemaphoreGive(s_mu);
            if (changed) {
                const esp_err_t ret = apply_direction_display(inv);
                ESP_LOGI(TAG, "auto rotate -> %d (apply=%s)", (int)inv, esp_err_to_name(ret));
            }
            vTaskDelay(pdMS_TO_TICKS(IMU_SAMPLE_PERIOD_MS));
        } else {
            __atomic_add_fetch(&s_i2c_errs, 1u, __ATOMIC_RELAXED);
            xSemaphoreTake(s_mu, portMAX_DELAY);
            orient_policy_clear_candidate(&s_policy);
            xSemaphoreGive(s_mu);
            fail_streak++;
            // 失败只计数、清零候选并退避降速；不软复位芯片、不 reset 共享总线
            if (fail_streak <= 3u || fail_streak % 50u == 0u) {
                ESP_LOGW(TAG, "IMU accel read failed (streak=%lu, total=%lu)",
                         (unsigned long)fail_streak,
                         (unsigned long)__atomic_load_n(&s_i2c_errs, __ATOMIC_RELAXED));
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
}

static const char *mode_str(orient_mode_t m)
{
    switch (m) {
    case ORIENT_MODE_AUTO:
        return "auto";
    case ORIENT_MODE_FORCE_0:
        return "0";
    case ORIENT_MODE_FORCE_180:
        return "180";
    default:
        return "?";
    }
}

static void print_touch_point(void)
{
    if (!board_display_lock(100)) {
        return;
    }
    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev != NULL) {
        lv_point_t p = {0, 0};
        lv_indev_get_point(indev, &p);
        printf(" lv_pt=%ld,%ld lv_pressed=%d",
               (long)p.x, (long)p.y, (int)(lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED));
    }
    board_display_unlock();
}

static int cmd_orient(int argc, char **argv)
{
    if (argc >= 2) {
        if (strcmp(argv[1], "reinit") == 0) {
            const bool with_reset = (argc >= 3 && strcmp(argv[2], "reset") == 0);
            const esp_err_t ret = run_imu_init(with_reset);
            printf("orient reinit: ret=%s stage=%lu online=%d addr=0x%02X "
                   "probe=%ld,%ld who_ret=%ld,%ld who_id=0x%02X,0x%02X "
                   "last_xyz=%d,%d,%d xyz_ret=%ld\n",
                   esp_err_to_name(ret), (unsigned long)s_imu_init_stage,
                   (int)__atomic_load_n(&s_imu_online, __ATOMIC_RELAXED),
                   (unsigned)s_imu_addr, (long)s_diag_probe_ret[0], (long)s_diag_probe_ret[1],
                   (long)s_diag_who_ret[0], (long)s_diag_who_ret[1],
                   (unsigned)s_diag_who_id[0], (unsigned)s_diag_who_id[1],
                   (int)s_diag_last_xyz[0], (int)s_diag_last_xyz[1], (int)s_diag_last_xyz[2],
                   (long)s_diag_last_xyz_ret);
            if (ret == ESP_OK) {
                xSemaphoreTake(s_mu, portMAX_DELAY);
                const bool auto_mode = (s_policy.mode == ORIENT_MODE_AUTO);
                if (auto_mode) {
                    const int cand = orient_policy_classify(&s_policy, s_last_ax, s_last_ay,
                                                           s_last_az);
                    if (cand >= 0) {
                        orient_policy_set_inverted_now(&s_policy, cand != 0);
                    }
                }
                const bool inv = s_policy.inverted;
                xSemaphoreGive(s_mu);
                (void)apply_direction_display(inv);
            }
            return ret == ESP_OK ? 0 : 1;
        }
        if (strcmp(argv[1], "auto") == 0 || strcmp(argv[1], "0") == 0 ||
            strcmp(argv[1], "180") == 0) {
            orient_mode_t mode = ORIENT_MODE_AUTO;
            if (strcmp(argv[1], "0") == 0) {
                mode = ORIENT_MODE_FORCE_0;
            } else if (strcmp(argv[1], "180") == 0) {
                mode = ORIENT_MODE_FORCE_180;
            }
            xSemaphoreTake(s_mu, portMAX_DELAY);
            orient_policy_set_mode(&s_policy, mode);
            const bool inv = s_policy.inverted;
            xSemaphoreGive(s_mu);
            const esp_err_t ret = apply_direction_display(inv);
            printf("orient: mode=%s inverted=%d apply=%s\n", mode_str(mode), (int)inv,
                   esp_err_to_name(ret));
            return ret == ESP_OK ? 0 : 1;
        }
        if (strcmp(argv[1], "map") == 0) {
            if (argc < 4) {
                printf("usage: orient map <axis 0|1|2> <sign 1|-1>\n");
                return 1;
            }
            const int axis = atoi(argv[2]);
            const int sign = atoi(argv[3]);
            if (axis < 0 || axis > 2 || sign == 0) {
                printf("usage: orient map <axis 0|1|2> <sign 1|-1>\n");
                return 1;
            }
            int16_t ax = 0, ay = 0, az = 0;
            bool sampled = false;
            if (__atomic_load_n(&s_imu_online, __ATOMIC_RELAXED)) {
                sampled = (read_accel_safe(&ax, &ay, &az, IMU_READ_TIMEOUT_MS) == ESP_OK);
            }
            xSemaphoreTake(s_mu, portMAX_DELAY);
            orient_policy_set_axis_map(&s_policy, axis, sign);
            const orient_mode_t mode = s_policy.mode;
            if (mode == ORIENT_MODE_AUTO && sampled) {
                const int cand = orient_policy_classify(&s_policy, ax, ay, az);
                if (cand >= 0) {
                    orient_policy_set_inverted_now(&s_policy, cand != 0);
                }
            } else if (!sampled) {
                ax = s_last_ax;
                ay = s_last_ay;
                az = s_last_az;
            }
            const bool inv = s_policy.inverted;
            const int ma = s_policy.map.up_axis;
            const int ms = s_policy.map.up_sign;
            xSemaphoreGive(s_mu);
            const esp_err_t ret = apply_direction_display(inv);
            printf("orient: map=%d,%d mode=%s inverted=%d acc=%d,%d,%d apply=%s\n",
                   ma, ms, mode_str(mode), (int)inv, (int)ax, (int)ay, (int)az,
                   esp_err_to_name(ret));
            return ret == ESP_OK ? 0 : 1;
        }
        if (strcmp(argv[1], "status") != 0) {
            printf("usage: orient [status|reinit [reset]|auto|0|180|map <axis> <sign>]\n");
            return 1;
        }
    }

    int16_t ax = 0, ay = 0, az = 0;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    ax = s_last_ax;
    ay = s_last_ay;
    az = s_last_az;
    xSemaphoreGive(s_mu);
    if (__atomic_load_n(&s_imu_online, __ATOMIC_RELAXED)) {
        int16_t nx = 0, ny = 0, nz = 0;
        if (read_accel_safe(&nx, &ny, &nz, IMU_READ_TIMEOUT_MS) == ESP_OK) {
            ax = nx;
            ay = ny;
            az = nz;
            xSemaphoreTake(s_mu, portMAX_DELAY);
            s_last_ax = ax;
            s_last_ay = ay;
            s_last_az = az;
            xSemaphoreGive(s_mu);
        }
    }

    xSemaphoreTake(s_mu, portMAX_DELAY);
    const orient_mode_t mode = s_policy.mode;
    const bool inv = s_policy.inverted;
    const int ma = s_policy.map.up_axis;
    const int ms = s_policy.map.up_sign;
    xSemaphoreGive(s_mu);
    const int16_t raw3[3] = {ax, ay, az};
    const int32_t up = (int32_t)raw3[(ma >= 0 && ma <= 2) ? ma : 1] * (ms < 0 ? -1 : 1);

    printf("orient: mode=%s inverted=%d disp_inv=%d imu=%s addr=0x%02X map=%d,%d "
           "acc=%d,%d,%d up=%ld i2c_err=%lu scr_off=%d auto_cfg=%u",
           mode_str(mode), (int)inv, (int)board_display_rotation_get(),
           __atomic_load_n(&s_imu_online, __ATOMIC_RELAXED) ? "online" : "offline",
           (unsigned)s_imu_addr, ma, ms, (int)ax, (int)ay, (int)az, (long)up,
           (unsigned long)__atomic_load_n(&s_i2c_errs, __ATOMIC_RELAXED),
           (int)screen_pwr_is_off(), (unsigned)settings_get_u8(SETTINGS_AUTO_ROTATE));
    print_touch_point();
    printf("\n");
    return 0;
}

esp_err_t orient_service_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    if (s_mu == NULL) {
        s_mu = xSemaphoreCreateMutex();
        ESP_RETURN_ON_FALSE(s_mu != NULL, ESP_ERR_NO_MEM, TAG, "s_mu create failed");
    }
    if (s_imu_io_mu == NULL) {
        s_imu_io_mu = xSemaphoreCreateMutex();
        ESP_RETURN_ON_FALSE(s_imu_io_mu != NULL, ESP_ERR_NO_MEM, TAG,
                            "s_imu_io_mu create failed");
    }
    orient_policy_init(&s_policy, ORIENT_DEFAULT_UP_AXIS, ORIENT_DEFAULT_UP_SIGN);
    const uint8_t auto_cfg = settings_get_u8(SETTINGS_AUTO_ROTATE);
    if (auto_cfg == 0u) {
        (void)orient_policy_set_mode(&s_policy, ORIENT_MODE_FORCE_0);
    }

    // IMU 探测/初始化完全放到后台任务异步执行：不拖慢 ui_init、避开开机早期总线繁忙窗口
    if (xTaskCreate(orient_task, "orient", 4096u, NULL, tskIDLE_PRIORITY + 2u, NULL) != pdPASS) {
        ESP_LOGW(TAG, "orient task create failed");
    }

    const esp_console_cmd_t orient_cmd = {
        .command = "orient",
        .help = "屏幕方向（auto 自动 / 0、180 锁定 / map 轴与符号 / reinit 重连 IMU / 无参查状态）",
        .hint = "[status|reinit [reset]|auto|0|180|map <axis 0-2> <sign 1|-1>]",
        .func = &cmd_orient,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&orient_cmd), TAG,
                        "register orient failed");

    s_started = true;
    {
        xSemaphoreTake(s_mu, portMAX_DELAY);
        const bool inv = s_policy.inverted;
        xSemaphoreGive(s_mu);
        (void)apply_direction_display(inv);
    }
    ESP_LOGI(TAG, "orientation service started (map=%d,%d auto_cfg=%u)",
             ORIENT_DEFAULT_UP_AXIS, ORIENT_DEFAULT_UP_SIGN, (unsigned)auto_cfg);
    return ESP_OK;
}

esp_err_t orient_service_set_auto_enabled(bool enabled)
{
    if (!s_started || s_mu == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_mu, portMAX_DELAY);
    (void)orient_policy_set_mode(&s_policy,
                                 enabled ? ORIENT_MODE_AUTO : ORIENT_MODE_FORCE_0);
    const bool inv = s_policy.inverted;
    xSemaphoreGive(s_mu);
    const esp_err_t ret = apply_direction_display(inv);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "set_auto_enabled(%d) apply failed: %s", (int)enabled,
                 esp_err_to_name(ret));
    }
    return ret;
}
