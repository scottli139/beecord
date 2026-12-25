// Beecord USB 串口 REPL 实现（M2）：rec start/stop、ls 命令与 REPL 启动。
#include "console_cmd.h"

#include <dirent.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_console.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio/buzz_audio.h"
#include "audio/buzz_recorder.h"
#include "audio/rec_pipe.h"
#include "ble/buzz_ble.h"
#include "ble/buzz_cmds.h"
#include "ota/buzz_fw.h"
#include "storage/file_index.h"
#include "rec_meta_esp.h"
#include "sys/diag_esp.h"
#include "sys/diag_history.h"
#include "sys/keyd_gpio.h"
#include "sys/power_axp.h"
#include "sys/rtc.h"
#include "sys/rtc_pcf.h"
#include "sys/beep_play.h"
#include "sys/lpm_service.h"
#include "sys/beep.h"
#include "sys/settings.h"
#include "ui/device_model.h"
#include "ui/screen_pwr.h"
#include "ui/ui_rec.h"
#ifdef BEECORD_HAS_MED
#include "med_service.h"
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
#include "sys/pwrw_bridge_esp.h"
#include "sys/pwrw_export.h"
#include "sys/pwrw_export_esp.h"
#include "sys/pwrw_test_esp.h"
#include "sys/pwrw_log_ring_esp.h"
#endif

static const char *TAG = "console";

static bool s_repl_started;

// ---------- rec ----------

static void print_rec_usage(void)
{
    printf("Usage:\n  rec start [ogg|wav]  开始录音（缺省 ogg）\n  rec stop   停止录音\n  rec toggle  功能键同路径（含提示音）\n");
}

static int cmd_rec(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "toggle") == 0) {
        const esp_err_t ret = ui_rec_request_toggle();
        if (ret != ESP_OK) {
            printf("toggle 请求失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("toggle 已提交（功能键同路径）\n");
        return 0;
    }
    if (argc < 2 || (strcmp(argv[1], "start") != 0 && strcmp(argv[1], "stop") != 0)) {
        print_rec_usage();
        return 1;
    }

    if (strcmp(argv[1], "start") == 0) {
        buzz_rec_fmt_t fmt = BUZZ_REC_FMT_OGG;
        if (argc >= 3) {
            if (strcasecmp(argv[2], "ogg") == 0) {
                fmt = BUZZ_REC_FMT_OGG;
            } else if (strcasecmp(argv[2], "wav") == 0) {
                fmt = BUZZ_REC_FMT_WAV;
            } else {
                printf("未知格式: %s\n", argv[2]);
                print_rec_usage();
                return 1;
            }
        }
        if (buzz_recorder_state() == BUZZ_REC_STATE_RECORDING) {
            printf("已在录音中，先 rec stop 再 start\n");
            return 1;
        }
        if (buzz_fw_busy()) {
            printf("固件更新中，禁止开始录音\n");
            return 1;
        }
        esp_err_t ret = buzz_recorder_start(fmt);
        if (ret != ESP_OK) {
            printf("rec start 失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("录音中\n");
        return 0;
    }

    // rec stop
    if (buzz_recorder_state() != BUZZ_REC_STATE_RECORDING) {
        printf("当前没有进行中的录音\n");
        return 1;
    }
    esp_err_t ret = buzz_recorder_stop();
    if (ret != ESP_OK) {
        printf("rec stop 失败: %s\n", esp_err_to_name(ret));
        return 1;
    }
    printf("已停止\n");
    return 0;
}

// ---------- fileinfo（冷／热 FILE_INFO 耗时对照；persist 显式迁移已有 sidecar） ----------

static int cmd_fileinfo(int argc, char **argv)
{
    if ((argc != 2 && argc != 3) || !buzz_file_index_id_match(argv[1]) ||
        (argc == 3 && strcmp(argv[2], "persist") != 0)) {
        printf("用法: fileinfo <REC_...OGG|WAV> [persist]\n");
        return 1;
    }
    buzz_file_info_t info;
    const int64_t start_us = esp_timer_get_time();
    const int rc = buzz_file_index_info(argv[1], &info);
    const uint32_t elapsed_ms = (uint32_t)((esp_timer_get_time() - start_us) / 1000);
    printf("fileinfo: rc=%d elapsed=%" PRIu32 "ms size=%" PRIu32
           " crc16=%u durationMs=%" PRIu32 "\n",
           rc, elapsed_ms, info.size, info.crc16, info.durationMs);
    if (rc != BUZZ_OK || argc == 2) {
        return rc == BUZZ_OK ? 0 : 1;
    }
    if (!rec_meta_id_valid(info.recording_id)) {
        printf("persist 需要已有有效录音身份；不补造 sidecar\n");
        return 1;
    }
    rec_meta_t meta = {
        .started_at_epoch_ms = info.started_at_epoch_ms,
        .started_at_utc_offset_min = info.started_at_utc_offset_min,
        .time_quality = info.time_quality,
        .has_started_at = info.has_started_at,
        .audio_size = info.size,
        .audio_crc16 = info.crc16,
        .has_audio_crc = true,
    };
    strncpy(meta.recording_id, info.recording_id, REC_META_ID_LEN);
    const esp_err_t save_rc = rec_meta_save(argv[1], &meta);
    printf("persist: %s（UUID/起录时间保留，音频未改动）\n", esp_err_to_name(save_rc));
    return save_rc == ESP_OK ? 0 : 1;
}

// ---------- ls ----------

static int cmd_ls(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    DIR *dir = opendir(BOARD_SD_MOUNT_POINT);
    if (dir == NULL) {
        printf("无法打开 %s（TF 卡未挂载？）\n", BOARD_SD_MOUNT_POINT);
        return 1;
    }
    printf("%s:\n", BOARD_SD_MOUNT_POINT);
    uint32_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        char full[280]; // 挂载点 + '/' + NAME_MAX(255) + NUL，避免 -Wformat-truncation
        snprintf(full, sizeof(full), "%s/%s", BOARD_SD_MOUNT_POINT, ent->d_name);
        struct stat st;
        uint32_t size = 0;
        if (stat(full, &st) == 0) {
            size = (uint32_t)st.st_size;
        }
        printf("  %-32s %8" PRIu32 "\n", ent->d_name, size);
        count++;
    }
    closedir(dir);
    if (count == 0) {
        printf("  (empty)\n");
    }

    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    if (esp_vfs_fat_info(BOARD_SD_MOUNT_POINT, &total_bytes, &free_bytes) == ESP_OK) {
        printf("%" PRIu32 " 个文件，共 %" PRIu64 " MB / 剩余 %" PRIu64 " MB\n", count,
               total_bytes / (1024u * 1024u), free_bytes / (1024u * 1024u));
    }
    return 0;
}

// ---------- gain（运行期调麦克风增益） ----------

static int cmd_gain(int argc, char **argv)
{
    if (argc < 2) {
        printf("当前增益: %.1f dB\n",
               (double)settings_get_float(SETTINGS_MIC_GAIN_DB));
        printf("Usage:\n  gain <dB>  设置麦克风增益（0~37.5，3dB 步进就近取档，持久化）\n");
        return 1;
    }
    char *end = NULL;
    float db = strtof(argv[1], &end);
    if (end == argv[1]) {
        printf("参数须为数字\n");
        return 1;
    }
    esp_err_t ret = buzz_audio_set_in_gain(db);
    if (ret != ESP_OK) {
        printf("gain 设置失败: %s\n", esp_err_to_name(ret));
        return 1;
    }
    settings_set_float(SETTINGS_MIC_GAIN_DB, db); // M5.4：持久化（写失败仅告警）
    if (!settings_last_save_ok()) {
        printf("警告: 增益持久化失败（运行值已生效；重启回上次成功保存值）\n");
    }
    printf("增益已设为 %.1f dB\n", (double)db);
    return 0;
}

// ---------- get（base64 串口导出，免读卡器取文件） ----------

// 行宽 76 字符的标准 base64 分块：57 字节原始数据 → 76 字符一行。
// 输出经 vfs 会做 \n→\r\n 转换，base64 字母表不受影响，宿主端剥离空白即可
#define GET_CHUNK_RAW 57u
#define GET_B64_LINE 76u

static const char s_b64_tab[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// in[0..len) → out[0..4*ceil(len/3))，标准 base64（含 '=' 填充），不附加 NUL
static void b64_encode(const uint8_t *in, size_t len, char *out)
{
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        int rem = (int)(len - i);
        if (rem > 1) {
            v |= (uint32_t)in[i + 1] << 8;
        }
        if (rem > 2) {
            v |= in[i + 2];
        }
        out[o++] = s_b64_tab[(v >> 18) & 0x3f];
        out[o++] = s_b64_tab[(v >> 12) & 0x3f];
        out[o++] = rem > 1 ? s_b64_tab[(v >> 6) & 0x3f] : '=';
        out[o++] = rem > 2 ? s_b64_tab[v & 0x3f] : '=';
    }
}

static int cmd_get(int argc, char **argv)
{
    if (argc < 2 || strchr(argv[1], '/') != NULL || strchr(argv[1], '.') == NULL) {
        printf("Usage:\n  get <文件名> [最大字节数]  base64 导出 /sdcard 根目录文件\n");
        return 1;
    }
    long max_bytes = LONG_MAX;
    if (argc >= 3) {
        char *end = NULL;
        max_bytes = strtol(argv[2], &end, 10);
        if (end == argv[2] || max_bytes <= 0) {
            printf("最大字节数须为正整数\n");
            return 1;
        }
    }
    char full[280];
    snprintf(full, sizeof(full), "%s/%s", BOARD_SD_MOUNT_POINT, argv[1]);
    struct stat st;
    if (stat(full, &st) != 0) {
        printf("文件不存在: %s\n", full);
        return 1;
    }
    FILE *f = fopen(full, "rb");
    if (f == NULL) {
        printf("无法打开: %s\n", full);
        return 1;
    }
    long to_send = (long)st.st_size < max_bytes ? (long)st.st_size : max_bytes;
    printf("-----BEGIN %s size=%ld send=%ld-----\n", argv[1], (long)st.st_size, to_send);
    fflush(stdout);

    static uint8_t raw[GET_CHUNK_RAW];   // 静态缓冲：不占 REPL 任务栈
    static uint8_t b64[GET_B64_LINE];
    long sent = 0;
    while (sent < to_send) {
        size_t want = (size_t)(to_send - sent);
        if (want > sizeof(raw)) {
            want = sizeof(raw);
        }
        size_t n = fread(raw, 1, want, f);
        if (n == 0) {
            break;
        }
        b64_encode(raw, n, (char *)b64);
        size_t olen = 4 * ((n + 2) / 3);
        fwrite(b64, 1, olen, stdout);
        fputc('\n', stdout);
        fflush(stdout);
        sent += (long)n;
    }
    fclose(f);
    printf("-----END %s sent=%ld-----\n", argv[1], sent);
    fflush(stdout);
    return sent == to_send ? 0 : 1;
}

// ---------- ble（BLE 状态查询） ----------

static int cmd_ble(int argc, char **argv)
{
    if (argc >= 2) {
        const bool on = strcmp(argv[1], "on") == 0;
        const bool off = strcmp(argv[1], "off") == 0;
        if (!on && !off) {
            printf("Usage:\n  ble         查询状态\n  ble on|off  异步开启/关闭 BLE\n");
            return 1;
        }
        const esp_err_t ret = buzz_cmds_set_ble(on);
        if (ret != ESP_OK) {
            printf("BLE 请求失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("BLE %s 请求已提交\n", on ? "on" : "off");
        return 0;
    }
    device_snapshot_t snapshot;
    device_model_snapshot(&snapshot);
    static const char *const states[] = {
        [BUZZ_BLE_STATE_OFF] = "off",
        [BUZZ_BLE_STATE_STARTING] = "starting",
        [BUZZ_BLE_STATE_DISCOVERABLE] = "discoverable",
        [BUZZ_BLE_STATE_CONNECTED] = "connected",
        [BUZZ_BLE_STATE_STOPPING] = "stopping",
        [BUZZ_BLE_STATE_ERROR] = "error",
    };
    const unsigned state = (unsigned)snapshot.ble_state;
    printf("device:   %s\n", buzz_ble_device_name());
    printf("mode:     %s\n", snapshot.ble_mode == BUZZ_BLE_MODE_ALWAYS_ON ? "always-on" : "on-demand");
    printf("state:    %s\n", state < sizeof(states) / sizeof(states[0]) && states[state] != NULL
                               ? states[state] : "unknown");
    printf("running:  %s\n", buzz_ble_is_running() ? "yes" : "no");
    printf("window:   %us\n", (unsigned)snapshot.ble_window_remaining_s);
    printf("connected: %s\n", buzz_ble_is_connected() ? "yes" : "no");
    if (buzz_ble_is_connected()) {
        printf("conn_handle: %u\n", (unsigned)buzz_ble_conn_handle());
    }
    printf("mtu:      %u\n", (unsigned)buzz_ble_mtu());
    printf("notify subscribed: %s\n", buzz_ble_notify_subscribed() ? "yes" : "no");
    return 0;
}

// ---------- am（PR0 音频实例与句柄生命周期诊断） ----------

static void print_am_status(void)
{
    buzz_audio_diag_t md;
    beep_play_diag_t sd;
    buzz_audio_get_diag(&md);
    beep_play_get_diag(&sd);
    printf("mic: hwOpen=%d gain=%.1f create=%lu/%lufail open=%lu/%lufail close=%lu\n",
           (int)md.hw_open, (double)md.gain_db,
           (unsigned long)md.create_calls, (unsigned long)md.create_failures,
           (unsigned long)md.open_calls, (unsigned long)md.open_failures,
           (unsigned long)md.close_calls);
    printf("spk: cached=%d open=%lu/%lufail playErr=%lu busy=%d\n",
           (int)sd.cached, (unsigned long)sd.open_calls,
           (unsigned long)sd.open_failures, (unsigned long)sd.play_errors,
           (int)beep_is_busy());
    printf("internal free=%lu min=%lu\n",
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
}

static int cmd_am(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        print_am_status();
        return 0;
    }
    if (strcmp(argv[1], "i2c") == 0) {
        buzz_audio_dump_mic_events();
        power_axp_dump_i2c_events();
        return 0;
    }
    if (strcmp(argv[1], "miccycle") == 0 && argc == 3) {
        char *end = NULL;
        const long n = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || n < 1 || n > 2000) {
            printf("用法: am miccycle <1..2000>（仅录音空闲时执行）\n");
            return 1;
        }
        if (buzz_recorder_state() != BUZZ_REC_STATE_IDLE || buzz_fw_busy()) {
            printf("录音中或固件忙，拒绝 miccycle\n");
            return 1;
        }
        esp_codec_dev_handle_t mic = NULL;
        if (buzz_audio_open_mic(&mic) != ESP_OK) {
            printf("mic 初始打开失败\n");
            return 1;
        }
        long ok_cnt = 0;
        long fail_cnt = 0;
        long abort_cnt = 0;
        for (long i = 0; i < n; i++) {
            if (buzz_recorder_state() != BUZZ_REC_STATE_IDLE) {
                abort_cnt = n - i;
                break;
            }
            if (buzz_audio_close_mic(mic) == ESP_OK &&
                buzz_audio_open_mic(&mic) == ESP_OK) {
                ok_cnt++;
            } else {
                fail_cnt++;
            }
        }
        (void)buzz_audio_open_mic(&mic);
        printf("miccycle ok=%ld fail=%ld aborted=%ld\n", ok_cnt, fail_cnt, abort_cnt);
        print_am_status();
        return (fail_cnt == 0 && abort_cnt == 0) ? 0 : 1;
    }
    printf("Usage:\n  am [status]            麦/扬声器句柄计数与内部堆\n"
           "  am miccycle <1..2000>  空闲态麦 close/open 循环压力测试\n");
    return 1;
}

static int cmd_pm(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        lpm_service_print_status();
        return 0;
    }
    if (strcmp(argv[1], "summary") == 0) {
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "mode") == 0 && argc == 3) {
        char *end = NULL;
        const long mode = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || mode < 0 || mode > 2) {
            printf("用法: pm mode <0|1|2>（纯内存，不持久化）\n");
            return 1;
        }
        if (lpm_service_set_mode((uint8_t)mode) != ESP_OK) {
            printf("pm mode 设置失败\n");
            return 1;
        }
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "mask") == 0 && argc == 3) {
        char *end = NULL;
        const unsigned long raw = strtoul(argv[2], &end, 0);
        if (end == argv[2] || *end != '\0' || raw > 0xfffffffful) {
            printf("用法: pm mask <0x0..0x7>（纯内存，不持久化）\n");
            return 1;
        }
        (void)lpm_service_set_mask((uint32_t)raw);
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "trace") == 0) {
        screen_pwr_dump_lvgl_lp_trace();
        return 0;
    }
    if (strcmp(argv[1], "locks") == 0) {
        lpm_service_dump_pm_locks();
        return 0;
    }
    if (strcmp(argv[1], "timers") == 0) {
        lpm_service_dump_timers();
        return 0;
    }
    if (strcmp(argv[1], "idlestat") == 0) {
        lpm_service_print_idle_stat();
        return 0;
    }
    if (strcmp(argv[1], "minfreq") == 0 && argc == 3) {
        char *end = NULL;
        const long mhz = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || lpm_service_set_min_freq((int)mhz) != ESP_OK) {
            printf("用法: pm minfreq <80|160>（RAM 档，需 mode 2 才生效于轻睡配置）\n");
            return 1;
        }
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "autotest") == 0 && argc == 3) {
        char *end = NULL;
        const long sec = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || sec < 5 || sec > 600) {
            printf("用法: pm autotest <5..600>（设 mode 2 并到时自动回 mode 1，出错熔断提前回退）\n");
            return 1;
        }
        if (lpm_service_start_p2_autotest((uint32_t)sec) != ESP_OK) {
            printf("P2 autotest 启动失败（本固件 cap 未含 bit2 或参数非法）\n");
            return 1;
        }
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "clearfuse") == 0) {
        lpm_service_clear_mic_fuse();
        lpm_service_print_summary();
        return 0;
    }
    if (strcmp(argv[1], "ping") == 0) {
        long n = 50;
        if (argc == 3) {
            char *end = NULL;
            n = strtol(argv[2], &end, 10);
            if (end == argv[2] || *end != '\0' || n < 1 || n > 500) {
                printf("用法: pm ping [1..500]（需 pm mode 1 且 LVGL 暂停开启）\n");
                return 1;
            }
        } else if (argc > 3) {
            printf("用法: pm ping [1..500]\n");
            return 1;
        }
        return lpm_service_test_lvgl_kick((uint32_t)n) == ESP_OK ? 0 : 1;
    }
    printf("Usage:\n  pm [status]           电源策略状态与计数\n"
           "  pm mode <0|1|2>       RAM 档位（0 硬回退 / 1 P1；mode 2 受 cap 门禁限制同 mode 1，不轻睡）\n"
           "  pm mask <hex>         RAM 位掩码（bit0 LVGL 暂停 / bit1 关麦；bit2 轻睡已被门禁从 cap 关闭）\n"
           "  pm clearfuse          清除空闲关麦失败熔断\n"
           "  pm ping [n]           熄屏暂停态 N 次唤醒-再暂停往返延迟测试\n"
           "  pm locks              esp_pm_dump_locks 锁与 Mode/Sleep stats（需 PM_ENABLE）\n"
           "  pm timers             esp_timer_dump 定时器周期/下次触发（排查轻睡唤醒源）\n"
           "  pm idlestat           --wrap 统计 vApplicationSleep 与 esp_light_sleep_start 实测次数/时长\n"
           "  pm minfreq <80|160>   P2 预留 min_freq_mhz RAM 目标（bit2 门禁关闭期间不改变运行频率配置）\n"
           "  pm autotest <5..600>  P2 灰度窗口测试（bit2 门禁关闭期间安全拒绝、不进入 mode 2 轻睡）\n");
    return 1;
}

static int cmd_heap(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("internal free: %" PRIu32 " B\n", esp_get_free_internal_heap_size());
    printf("total free:    %" PRIu32 " B (含 PSRAM)\n", esp_get_free_heap_size());
    printf("min internal:  %" PRIu32 " B\n",
           (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    printf("largest internal: %u B\n",
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    return 0;
}

// ---------- tasks（M5.6 性能内存审计：任务栈水位 + 分域堆余量，只读） ----------
// 依赖 CONFIG_FREERTOS_USE_TRACE_FACILITY（uxTaskGetSystemState）；未开启时
// 命令不注册，产品默认构建行为不变。诊断构建在 sdkconfig 追加
// CONFIG_FREERTOS_USE_TRACE_FACILITY=y 后可用。

#if CONFIG_FREERTOS_USE_TRACE_FACILITY
static int cmd_tasks(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const uint32_t count = uxTaskGetNumberOfTasks();
    TaskStatus_t *stats = calloc(count, sizeof(*stats));
    if (stats == NULL) {
        printf("任务快照分配失败（%u 项）\n", (unsigned)count);
        return 1;
    }
    uint32_t total_runtime = 0;
    const uint32_t n = uxTaskGetSystemState(stats, count, &total_runtime);
    static const char *const states[] = {"run", "rdy", "blk", "sus", "del", "inv"};
    printf("%-16s %-4s %4s %8s\n", "name", "stat", "prio", "hwm(B)");
    for (uint32_t i = 0; i < n; i++) {
        const unsigned st = (unsigned)stats[i].eCurrentState;
        printf("%-16s %-4s %4u %8u\n",
               stats[i].pcTaskName,
               st < sizeof(states) / sizeof(states[0]) ? states[st] : "?",
               (unsigned)stats[i].uxCurrentPriority,
               (unsigned)(stats[i].usStackHighWaterMark * sizeof(StackType_t)));
    }
    free(stats);
    printf("tasks: %u\n", (unsigned)n);
    printf("internal: free=%" PRIu32 " min=%" PRIu32 "\n",
           (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    printf("psram:    free=%" PRIu32 " min=%" PRIu32 "\n",
           (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    return 0;
}
#endif // CONFIG_FREERTOS_USE_TRACE_FACILITY

// ---------- i2cscan（M5.2：PWR 键扩展器候选探测） ----------

// 共享总线地址名称由所选板型提供，未知地址只报告、不推断其功能。

static int cmd_i2cscan(int argc, char **argv)
{
    i2c_master_bus_handle_t bus = board_i2c_get_handle();
    if (bus == NULL) {
        printf("I2C 总线未初始化\n");
        return 1;
    }
    // 单地址调试模式：`i2cscan <addr10>` 探单个地址并回显精确错误码
    // （区分 NACK=未应答 / TIMEOUT=总线被拉死；PWR 验证排查用）
    if (argc >= 2) {
        int addr = atoi(argv[1]);
        if (addr < 0x08 || addr > 0x77) {
            printf("地址须为 0x08~0x77 的十进制数\n");
            return 1;
        }
        esp_err_t ret = i2c_master_probe(bus, (uint8_t)addr, pdMS_TO_TICKS(200));
        printf("probe 0x%02X → %s\n", addr, esp_err_to_name(ret));
        return 0;
    }
    // i2c_master_probe 对每个无应答地址都会打一条 timeout 错误日志（刷屏），
    // 扫描期间临时静音该组件日志，扫完恢复默认级别
    esp_log_level_t saved = esp_log_level_get("i2c.master");
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    printf("扫描共享 I2C 总线 (0x08-0x77)...\n");
    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(bus, addr, pdMS_TO_TICKS(200)) == ESP_OK) {
            const char *name = board_i2c_device_name(addr);
            printf("  0x%02X  %s\n", addr, name != NULL ? name : "未知设备");
            found++;
        }
    }
    esp_log_level_set("i2c.master", saved);
    printf("共 %d 个应答地址\n", found);
    return 0;
}

// ---------- keylvl（板型按键电平观测） ----------

static int cmd_keylvl(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    keyd_gpio_dump_levels();
    return 0;
}

// ---------- quality（录音质量两档；M5.4 起 NVS 持久化，设置页 UI 归 M5.5） ----------

static int cmd_quality(int argc, char **argv)
{
    if (argc < 2) {
        printf("当前: %s（%d bps）\n",
               buzz_recorder_get_bitrate() == 0 ? "标准" : "省空间",
               buzz_recorder_get_bitrate() == 0 ? BUZZ_REC_PIPE_BITRATE
                                                : buzz_recorder_get_bitrate());
        printf("Usage:\n  quality 0  标准 ~44kbps\n  quality 1  省空间 ~24kbps\n");
        return 1;
    }
    int q = atoi(argv[1]);
    if (q != 0 && q != 1) {
        printf("仅支持 0（标准）/ 1（省空间）\n");
        return 1;
    }
    buzz_recorder_set_bitrate(q == 0 ? 0 : 24000);
    settings_set_u8(SETTINGS_REC_QUALITY, (uint8_t)q); // M5.4：持久化
    if (!settings_last_save_ok()) {
        printf("警告: 质量档持久化失败（运行值已生效；重启回上次成功保存值）\n");
    }
    printf("已设置：%s（下次录音生效，已持久化）\n",
           q == 0 ? "标准 ~44kbps" : "省空间 ~24kbps");
    return 0;
}

// M5.4：设置项总览（亮度为持久化值，当前无应用路径——背光命令与 LVGL flush
// 并发有卡死前科，M5_PLAN §9 登记，不接应用）
static int cmd_settings(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "beep") == 0) {
        if (argc == 2) {
            printf("beep runtime=%s nv=%s\n",
                   beep_is_enabled() ? "on" : "off",
                   settings_get_u8(SETTINGS_BEEP_ENABLED) != 0u ? "on" : "off");
            return 0;
        }
        bool on = false;
        if (strcmp(argv[2], "on") == 0 || strcmp(argv[2], "1") == 0) {
            on = true;
        } else if (strcmp(argv[2], "off") == 0 || strcmp(argv[2], "0") == 0) {
            on = false;
        } else {
            printf("用法: settings beep [on|off]\n");
            return 1;
        }
        // 与 buzz_cmds 设置更新路径一致：持久化 NVS + 立即生效运行时开关
        settings_set_u8(SETTINGS_BEEP_ENABLED, on ? 1u : 0u);
        beep_set_enabled(on);
        printf("beep 已设为 %s saveOk=%d\n", on ? "on" : "off", (int)settings_last_save_ok());
        return 0;
    }
    printf("rec_quality : %u（0 标准44k / 1 省空间24k）\n",
           (unsigned)settings_get_u8(SETTINGS_REC_QUALITY));
    printf("mic_gain    : %.1f dB\n", (double)settings_get_float(SETTINGS_MIC_GAIN_DB));
    printf("beep        : %s\n",
           settings_get_u8(SETTINGS_BEEP_ENABLED) != 0u ? "on" : "off");
    printf("brightness  : %u（仅存值未应用）\n",
           (unsigned)settings_get_u8(SETTINGS_BRIGHTNESS));
    printf("screen_off  : %u s（0=永不）\n",
           (unsigned)settings_get_u8(SETTINGS_SCREEN_OFF_S));
    printf("last save   : %s\n", settings_last_save_ok() ? "ok" : "FAILED");
    return 0;
}

// ---------- reclvl（M5.3：录音实时统计观测，电平条排查用） ----------

static int cmd_reclvl(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("state:    %d (0=idle 1=recording 2=paused)\n",
           (int)buzz_recorder_state());
    printf("elapsed:  %" PRIu32 " ms\n", buzz_recorder_elapsed_ms());
    printf("level:    %u / 24\n", (unsigned)buzz_recorder_level());
    printf("bytes:    %" PRIu64 "\n", buzz_recorder_bytes_written());
    printf("marks:    %" PRIu32 "\n", buzz_recorder_mark_count());
    printf("path:     %s\n", buzz_recorder_current_path());
    uint32_t rms_last = 0, rms_min = 0, rms_max = 0;
    buzz_recorder_meter_diag(&rms_last, &rms_min, &rms_max);
    printf("raw rms:  last=%" PRIu32 " min=%" PRIu32 " max=%" PRIu32
           "（满度 32767；3277=-20dB）\n",
           rms_last, rms_min, rms_max);
    return 0;
}

// ---------- pwr（M5.4：电源状态查询） ----------

static int cmd_pwr(int argc, char **argv)
{
    if (argc >= 2) {
        if (strcmp(argv[1], "keyon") == 0) {
            const esp_err_t ret = power_axp_key_debug_enable();
            uint8_t enable[3] = { 0 };
            uint8_t status[3] = { 0 };
            const esp_err_t read_ret = power_axp_irq_debug_read(enable, status);
            printf("keyon: write=%s read=%s INTEN=%02X %02X %02X INTSTS=%02X %02X %02X\n",
                   esp_err_to_name(ret), esp_err_to_name(read_ret), enable[0], enable[1],
                   enable[2], status[0], status[1], status[2]);
            return ret == ESP_OK && read_ret == ESP_OK && (enable[1] & 0x0Cu) == 0x0Cu ? 0 : 1;
        }
        if (strcmp(argv[1], "raw") == 0) {
            uint8_t raw[9];
            const esp_err_t ret = power_axp_raw_debug_read(raw);
            printf("raw rc=%s ST1=%02X ST2=%02X VBAT=%02X%02X PCT=%02X BATDET=%02X CHG=%02X ID=%02X ADC=%02X\n",
                   esp_err_to_name(ret), raw[0], raw[1], raw[2], raw[3], raw[4], raw[5],
                   raw[6], raw[7], raw[8]);
            return ret == ESP_OK ? 0 : 1;
        }
        if (strcmp(argv[1], "detail") == 0) {
            diag_power_sample_t sample;
            const esp_err_t ret = power_axp_diag_sample(&sample);
            diag_esp_fill_power_sample(&sample);
            printf("rc=%s sampleErr=%ld VBAT=%umV VBUS=%umV VSYS=%umV PCT=%u flags=0x%04X\n",
                   esp_err_to_name(ret), (long)sample.sample_err, (unsigned)sample.vbat_mv,
                   (unsigned)sample.vbus_mv, (unsigned)sample.vsys_mv,
                   (unsigned)sample.battery_pct, (unsigned)sample.flags);
            printf("ADC=%02X DIE_RAW=%u TS_RAW=%u ESP_CDEC=%d IRQ_EN=%02X%02X%02X IRQ_STS=%02X%02X%02X\n",
                   (unsigned)sample.adc_ctrl, (unsigned)sample.die_raw, (unsigned)sample.ts_raw,
                   (int)sample.esp_temp_cdec, sample.irq_enable[0], sample.irq_enable[1],
                   sample.irq_enable[2], sample.irq_status[0], sample.irq_status[1],
                   sample.irq_status[2]);
            printf("ADC_RAW=%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X ADC_ERR=0x%lX\n",
                   sample.adc_raw[0], sample.adc_raw[1], sample.adc_raw[2], sample.adc_raw[3],
                   sample.adc_raw[4], sample.adc_raw[5], sample.adc_raw[6], sample.adc_raw[7],
                   sample.adc_raw[8], sample.adc_raw[9], (unsigned long)sample.adc_error_mask);
            printf("STATUS=%02X%02X ADC_VALID=0x%02X ADC_DEBUG=%u VBUS_GOOD=%u\n",
                   sample.status[0], sample.status[1], (unsigned)sample.adc_valid_mask,
                   (unsigned)sample.adc_debug,
                   (sample.flags & DIAG_POWER_FLAG_VBUS_GOOD) != 0u ? 1 : 0);
            printf("PROTECTION=%02X%02X%02X DCDC=%02X%02X%02X%02X%02X%02X%02X\n",
                   sample.protection[0], sample.protection[1], sample.protection[2],
                   sample.dcdc[0], sample.dcdc[1], sample.dcdc[2], sample.dcdc[3],
                   sample.dcdc[4], sample.dcdc[5], sample.dcdc[6]);
            uint32_t i2c_diag[3] = { 0 };
            power_axp_get_i2c_diag(i2c_diag);
            printf("I2C_DIAG firstErr=%lu recoverOk=%lu resyncFail=%lu\n",
                   (unsigned long)i2c_diag[0], (unsigned long)i2c_diag[1],
                   (unsigned long)i2c_diag[2]);
            return ret == ESP_OK ? 0 : 1;
        }
        if (strcmp(argv[1], "keytrace") == 0) {
            const uint32_t ms = argc >= 3 ? (uint32_t)strtoul(argv[2], NULL, 10) : 20000u;
            return power_axp_key_trace(ms);
        }
        if (strcmp(argv[1], "reg") == 0) {
            if (argc < 3) {
                printf("Usage: pwr reg <hex_addr> [count 1..32]\n");
                return 1;
            }
            char *end = NULL;
            const unsigned long addr_l = strtoul(argv[2], &end, 16);
            if (end == argv[2] || *end != '\0' || addr_l > 0xFFu) {
                printf("invalid hex addr: %s\n", argv[2]);
                return 1;
            }
            const long count_l = argc >= 4 ? strtol(argv[3], NULL, 10) : 1;
            if (count_l < 1 || count_l > 32) {
                printf("count must be 1..32\n");
                return 1;
            }
            uint8_t one[32] = { 0 };
            uint8_t blk[32] = { 0 };
            unsigned one_errs = 0;
            for (long i = 0; i < count_l; ++i) {
                const esp_err_t r = power_axp_debug_read_regs(
                    (uint8_t)(addr_l + (unsigned long)i), &one[i], 1);
                if (r != ESP_OK) {
                    one[i] = 0xFFu;
                    one_errs++;
                }
            }
            const esp_err_t rblk = power_axp_debug_read_regs(
                (uint8_t)addr_l, blk, (uint32_t)count_l);
            printf("ONE 0x%02lX (%u errs):", addr_l, one_errs);
            for (long i = 0; i < count_l; ++i) {
                printf(" %02X", one[i]);
            }
            printf("\nBLK 0x%02lX (%s):", addr_l, rblk == ESP_OK ? "ok" : esp_err_to_name(rblk));
            for (long i = 0; i < count_l; ++i) {
                printf(" %02X", blk[i]);
            }
            printf("\n");
            return (one_errs == 0u && rblk == ESP_OK) ? 0 : 1;
        }
        if (strcmp(argv[1], "mon") == 0) {
            if (argc >= 3 && strcmp(argv[2], "stop") == 0) {
                return power_axp_mon_stop();
            }
            const long period_ms = argc >= 3 ? strtol(argv[2], NULL, 10) : 50;
            const long duration_s = argc >= 4 ? strtol(argv[3], NULL, 10) : 60;
            if (period_ms < 5 || period_ms > 1000 || duration_s < 1 || duration_s > 300) {
                printf("Usage: pwr mon [period_ms 5..1000] [duration_s 1..300] | pwr mon stop\n");
                return 1;
            }
            return power_axp_mon_start((uint32_t)period_ms,
                                       (uint32_t)(duration_s * 1000L));
        }
        if (strcmp(argv[1], "rails") == 0) {
            const bool do_fix = argc >= 3 && strcmp(argv[2], "fix") == 0;
            return power_axp_dcdc_rails_cmd(do_fix);
        }
#ifdef BEECORD_HAS_MED
        if (strcmp(argv[1], "medmute") == 0) {
            if (argc >= 3 && (strcmp(argv[2], "on") == 0 || strcmp(argv[2], "off") == 0)) {
                med_service_diag_set_suppress(strcmp(argv[2], "on") == 0);
            }
            printf("medmute=%d (RAM only)\n", med_service_diag_suppressed() ? 1 : 0);
            return 0;
        }
#endif
        if (strcmp(argv[1], "slog") == 0) {
            if (argc >= 3 && strcmp(argv[2], "stop") == 0) {
                return power_axp_pslog_stop();
            }
            if (argc < 3 || strcmp(argv[2], "status") == 0) {
                power_axp_pslog_status();
                return 0;
            }
            const long dur_s = argc >= 4 ? strtol(argv[3], NULL, 10) : 900;
            if (dur_s < 10 || dur_s > 1200) {
                printf("Usage: pwr slog <name A-Za-z0-9_> [duration_s 10..1200] | pwr slog stop\n");
                return 1;
            }
            return power_axp_pslog_start(argv[2], (uint32_t)dur_s);
        }
        if (strcmp(argv[1], "irq") != 0) {
            printf("Usage: pwr [irq|raw|detail|keyon|keytrace [ms]|reg <hex> [n]|mon [ms] [s]|mon stop|rails [fix]|slog ...]\n");
            return 1;
        }
        uint8_t enable[3] = { 0 };
        uint8_t status[3] = { 0 };
        const esp_err_t ret = power_axp_irq_debug_read(enable, status);
        if (ret != ESP_OK) {
            printf("IRQ 读取失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("INTEN  40..42: %02X %02X %02X\n", enable[0], enable[1], enable[2]);
        printf("INTSTS 48..4A: %02X %02X %02X\n", status[0], status[1], status[2]);
        printf("PKEY: short=%u long=%u\n", (status[1] >> 3) & 1u, (status[1] >> 2) & 1u);
        return 0;
    }
    float vbat_mv = 0.0f;
    uint8_t raw_pct = 0;
    uint8_t smoothed_pct = 0xFFu;
    bool charging = false;
    uint32_t ok = 0;
    uint32_t errs = 0;
    power_axp_get_debug(&vbat_mv, &raw_pct, &smoothed_pct, &charging, &ok, &errs);
    printf("vbat:     %.0f mV\n", (double)vbat_mv);
    printf("raw pct:  %u%%\n", (unsigned)raw_pct);
    printf("smoothed: %s\n",
           smoothed_pct == 0xFFu ? "unknown" : "ok");
    if (smoothed_pct != 0xFFu) {
        printf("smoothed: %u%%\n", (unsigned)smoothed_pct);
    }
    printf("charging: %s\n", charging ? "yes" : "no");
    printf("reads:    %" PRIu32 " ok / %" PRIu32 " err\n", ok, errs);
    return 0;
}

// ---------- rtc（M5.4 三阶段：RTC 状态查询 / 调试设置；正常验收走 BLE TIME_SET） ----------

static int cmd_rtc(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "config") == 0) {
        uint8_t config[4] = {0};
        const esp_err_t ret = rtc_pcf_debug_read_config(config);
        if (ret != ESP_OK) {
            printf("RTC 配置读取失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("Control_1=0x%02X Control_2=0x%02X Offset=0x%02X RAM=0x%02X\n",
               config[0], config[1], config[2], config[3]);
        return 0;
    }

    // rtc set <epochMs> <utcOffsetMin>：严格解析与范围校验（同 §8.4）
    if (argc >= 2 && strcmp(argv[1], "set") == 0) {
        if (argc < 4) {
            printf("用法: rtc set <epochMs> <utcOffsetMin>\n");
            return 1;
        }
        char *end = NULL;
        const long long epoch_ms = strtoll(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0') {
            printf("epochMs 须为整数\n");
            return 1;
        }
        const long off = strtol(argv[3], &end, 10);
        if (end == argv[3] || *end != '\0') {
            printf("utcOffsetMin 须为整数\n");
            return 1;
        }
        rtc_datetime_t local;
        if (!rtc_time_set_convert((int64_t)epoch_ms, (int)off, &local)) {
            printf("越界：epochMs ∈ [1704067200000, 4102444799999]，"
                   "utcOffsetMin ∈ [-720, 840]\n");
            return 1;
        }
        if (rtc_pcf_write(&local) != ESP_OK) {
            printf("RTC 写入失败\n");
            return 1;
        }
        printf("已设置本地时间 %04u-%02u-%02u %02u:%02u:%02u（UTC%+ldmin）\n",
               (unsigned)local.year, (unsigned)local.month, (unsigned)local.day,
               (unsigned)local.hour, (unsigned)local.minute, (unsigned)local.second,
               off);
        return 0;
    }

    // rtc：查询
    rtc_datetime_t dt;
    bool os_stopped = false;
    esp_err_t ret = rtc_pcf_read(&dt, &os_stopped);
    if (ret != ESP_OK) {
        printf("RTC 无效：%s（OS=%d）——未对时或振荡器停过，不当真时间\n",
               ret == ESP_ERR_INVALID_RESPONSE ? "时钟完整性不足" : "读取失败",
               (int)os_stopped);
        return 0;
    }
    printf("本地时间: %04u-%02u-%02u %02u:%02u:%02u（UTC+offset）\n",
           (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
           (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    printf("OS=%d（0=时钟完整）  weekday=%u\n", (int)os_stopped,
           (unsigned)rtc_weekday(&dt));
    return 0;
}

static EXT_RAM_BSS_ATTR device_snapshot_t s_debug_snapshot;

static int cmd_model(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    device_model_snapshot(&s_debug_snapshot);
    printf("generation: %" PRIu32 "\n", s_debug_snapshot.generation);
    printf("storage:    state=%d error=%" PRId32 " total=%llu free=%llu\n",
           (int)s_debug_snapshot.storage_state, s_debug_snapshot.storage_error,
           (unsigned long long)s_debug_snapshot.storage_total,
           (unsigned long long)s_debug_snapshot.storage_free);
    printf("files:      count=%u total=%u pending=%u refreshing=%u\n",
           (unsigned)s_debug_snapshot.file_count, (unsigned)s_debug_snapshot.total_count,
           (unsigned)s_debug_snapshot.pending_count, (unsigned)s_debug_snapshot.refreshing);
    printf("ble:        connected=%u subscribed=%u transfer=%d sent=%" PRIu32 "/%" PRIu32 "\n",
           (unsigned)s_debug_snapshot.ble_connected, (unsigned)s_debug_snapshot.ble_subscribed,
           (int)s_debug_snapshot.transfer_state, s_debug_snapshot.sent_chunks,
           s_debug_snapshot.total_chunks);
    return 0;
}

static const char *diag_reset_name(uint8_t reason)
{
    static const char *const names[] = {
        "UNKNOWN", "POWERON", "EXT", "SW", "PANIC", "INT_WDT", "TASK_WDT", "WDT",
        "DEEPSLEEP", "BROWNOUT", "SDIO", "USB", "JTAG", "EFUSE", "PWR_GLITCH", "CPU_LOCKUP",
    };
    return reason < sizeof(names) / sizeof(names[0]) ? names[reason] : "UNKNOWN";
}

static const char *diag_slot_name(uint8_t slot)
{
    static const char *const names[] = {"unknown", "factory", "ota_0", "ota_1"};
    return slot < sizeof(names) / sizeof(names[0]) ? names[slot] : "unknown";
}

static const char *diag_board_name(uint8_t board)
{
    static const char *const names[] = {"unknown", "2.06", "2.16"};
    return board < sizeof(names) / sizeof(names[0]) ? names[board] : "unknown";
}

static void diag_print_record(const diag_boot_record_t *r, bool json)
{
    rtc_datetime_t dt;
    char local[32] = {0};
    const bool has_local = r->rtc_local_epoch_s >= 0 &&
                           rtc_epoch_to_datetime(r->rtc_local_epoch_s, &dt);
    if (has_local) {
        snprintf(local, sizeof(local), "%04u-%02u-%02u %02u:%02u:%02u",
                 (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
                 (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
    }
    if (json) {
        printf("{\"type\":\"boot\",\"seq\":%" PRIu32 ",\"resetReason\":%u,"
               "\"resetName\":\"%s\",\"pmicOn\":%u,\"pmicOff\":%u,"
               "\"slot\":\"%s\",\"firmware\":\"%s\",\"build\":%" PRIu32 ","
               "\"board\":\"%s\",\"rtcValid\":%s,\"rtcLocal\":",
               r->seq, (unsigned)r->reset_reason, diag_reset_name(r->reset_reason),
               (unsigned)r->pmic_on, (unsigned)r->pmic_off, diag_slot_name(r->slot),
               r->fw_version, r->fw_build, diag_board_name(r->board),
               (r->flags & DIAG_FLAG_RTC_VALID) != 0u ? "true" : "false");
        if (has_local) {
            printf("\"%s\"", local);
        } else {
            printf("null");
        }
        printf(",\"rtcLocalEpochS\":%" PRId64 ",\"rtcOs\":%s,\"utcOffsetMin\":%d,"
               "\"lastTrustedEpochMs\":",
               r->rtc_local_epoch_s, (r->flags & DIAG_FLAG_RTC_OS) != 0u ? "true" : "false",
               (int)r->utc_offset_min);
        if (r->last_trusted_epoch_ms > 0) {
            printf("%" PRId64, r->last_trusted_epoch_ms);
        } else {
            printf("null");
        }
        printf(",\"timeSynced\":%s,\"batteryValid\":%s,\"vbatMv\":%u,"
               "\"batteryPct\":%u,\"charging\":%s,\"pmicValid\":%s,"
               "\"rtcErr\":%ld,\"powerErr\":%ld,\"pmicErr\":%ld}\n",
               (r->flags & DIAG_FLAG_TIME_SYNCED) != 0u ? "true" : "false",
               (r->flags & DIAG_FLAG_BATTERY_VALID) != 0u ? "true" : "false",
               (unsigned)r->vbat_mv, (unsigned)r->battery_pct,
               (r->flags & DIAG_FLAG_CHARGING) != 0u ? "true" : "false",
               (r->flags & DIAG_FLAG_PMIC_VALID) != 0u ? "true" : "false",
               (long)r->rtc_err, (long)r->power_err, (long)r->pmic_err);
        return;
    }
    printf("[%lu] reset=%u(%s) pmicOn=0x%02X pmicOff=0x%02X slot=%s fw=%s/%lu board=%s\n",
           (unsigned long)r->seq, (unsigned)r->reset_reason, diag_reset_name(r->reset_reason),
           (unsigned)r->pmic_on, (unsigned)r->pmic_off, diag_slot_name(r->slot),
           r->fw_version, (unsigned long)r->fw_build, diag_board_name(r->board));
    printf("     rtc=%s valid=%u os=%u utcOffset=%d trusted=%" PRId64 "\n",
           has_local ? local : "invalid", (r->flags & DIAG_FLAG_RTC_VALID) != 0u,
           (r->flags & DIAG_FLAG_RTC_OS) != 0u, (int)r->utc_offset_min,
           r->last_trusted_epoch_ms);
    printf("     battery=%umV/%u%% valid=%u charging=%u errors rtc=%ld power=%ld pmic=%ld\n",
           (unsigned)r->vbat_mv, (unsigned)r->battery_pct,
           (r->flags & DIAG_FLAG_BATTERY_VALID) != 0u,
           (r->flags & DIAG_FLAG_CHARGING) != 0u,
           (long)r->rtc_err, (long)r->power_err, (long)r->pmic_err);
}

static int diag_history_print(bool json)
{
    if (json) {
        printf("{\"type\":\"history\",\"count\":%u,\"capacity\":%u,\"nextSeq\":%lu,"
               "\"saveOk\":%s,\"rejected\":%lu}\n",
               (unsigned)diag_history_count(), (unsigned)DIAG_HISTORY_CAPACITY,
               (unsigned long)diag_history_next_seq(),
               diag_history_last_save_ok() ? "true" : "false",
               (unsigned long)diag_history_rejected());
    } else {
        printf("history: count=%u/%u nextSeq=%lu saveOk=%u rejected=%lu\n",
               (unsigned)diag_history_count(), (unsigned)DIAG_HISTORY_CAPACITY,
               (unsigned long)diag_history_next_seq(), diag_history_last_save_ok(),
               (unsigned long)diag_history_rejected());
    }
    for (uint32_t i = 0; i < diag_history_count(); ++i) {
        diag_print_record(diag_history_at(i), json);
    }
    return 0;
}

static int diag_coredump_print(bool export_b64)
{
    const esp_err_t check_ret = esp_core_dump_image_check();
    size_t address = 0;
    size_t size = 0;
    const esp_err_t get_ret = esp_core_dump_image_get(&address, &size);
    printf("coredump: check=%s address=0x%08X size=%u get=%s\n",
           esp_err_to_name(check_ret), (unsigned)address, (unsigned)size,
           esp_err_to_name(get_ret));
    if (check_ret != ESP_OK || get_ret != ESP_OK) {
        return 1;
    }
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
    if (!export_b64) {
        static esp_core_dump_summary_t summary;
        const esp_err_t summary_ret = esp_core_dump_get_summary(&summary);
        if (summary_ret == ESP_OK) {
            printf("task=%s pc=0x%08lX cause=%lu appElfSha256=%s\n",
                   summary.exc_task, (unsigned long)summary.exc_pc,
                   (unsigned long)summary.ex_info.exc_cause,
                   (char *)summary.app_elf_sha256);
        } else {
            printf("summary: %s\n", esp_err_to_name(summary_ret));
        }
        char reason[200];
        if (esp_core_dump_get_panic_reason(reason, sizeof(reason)) == ESP_OK) {
            printf("reason=%s\n", reason);
        }
        return 0;
    }
#else
    if (!export_b64) {
        return 0;
    }
#endif
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, NULL);
    if (partition == NULL) {
        printf("coredump partition not found\n");
        return 1;
    }
    printf("-----BEGIN COREDUMP.ELF size=%u-----\n", (unsigned)size);
    fflush(stdout);
    static uint8_t raw[GET_CHUNK_RAW];
    static uint8_t b64[GET_B64_LINE];
    size_t sent = 0;
    while (sent < size) {
        size_t want = size - sent;
        if (want > sizeof(raw)) {
            want = sizeof(raw);
        }
        if (esp_partition_read(partition, sent, raw, want) != ESP_OK) {
            printf("coredump read failed at %u\n", (unsigned)sent);
            return 1;
        }
        b64_encode(raw, want, (char *)b64);
        const size_t out_len = 4 * ((want + 2) / 3);
        fwrite(b64, 1, out_len, stdout);
        fputc('\n', stdout);
        fflush(stdout);
        sent += want;
    }
    printf("-----END COREDUMP.ELF sent=%u-----\n", (unsigned)sent);
    fflush(stdout);
    return 0;
}

#ifdef BEECORD_HAS_PWR_WIDGET
static const char *cli_review_kind_name(pwrw_review_class_t cls)
{
    switch (cls) {
    case PWRW_REVIEW_NORMAL: return "normal";
    case PWRW_REVIEW_SW_RESET: return "sw_reset";
    case PWRW_REVIEW_LOSS: return "loss";
    case PWRW_REVIEW_LOWVOLT: return "lowvolt";
    case PWRW_REVIEW_PANIC: return "panic";
    case PWRW_REVIEW_USB: return "usb";
    default: return "unknown";
    }
}

static const char *cli_supply_mode_name(pwrw_supply_mode_t m)
{
    switch (m) {
    case PWRW_SUPPLY_CHARGING: return "charging";
    case PWRW_SUPPLY_USB_FULL: return "usb_full";
    case PWRW_SUPPLY_USB_IDLE: return "usb_idle";
    default: return "battery";
    }
}

static int cmd_diag_pwrw(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[2], "ack") == 0) {
        pwrw_bridge_request_ack_review();
        printf("pwrw review ack requested\n");
        return 0;
    }
    static EXT_RAM_BSS_ATTR pwrw_bridge_snapshot_t s_cli_snap;
    const bool have = pwrw_bridge_get_snapshot(&s_cli_snap);
    printf("pwrw snap: valid=%d\n", have ? 1 : 0);
    if (have) {
        const power_axp_status_snapshot_t *p = &s_cli_snap.pwr;
        printf("power: sampleOk=%d pctKnown=%d uiPct=%u rawPct=%u smoothPct=%u vbat=%umV chg=%d vbus=%d(vld=%d) bat=%d\n",
               p->sample_ok ? 1 : 0, p->pct_known ? 1 : 0, (unsigned)p->ui_pct,
               (unsigned)p->raw_pct, (unsigned)p->smoothed_pct, (unsigned)p->vbat_mv,
               p->charging ? 1 : 0, p->vbus_present ? 1 : 0, p->vbus_valid ? 1 : 0,
               p->battery_present ? 1 : 0);
        printf("sample: ageMs=%" PRId32 " readOk=%" PRIu32 " readErrs=%" PRIu32 " consecErr=%" PRIu32
               " diagValid=%d diagAgeMs=%" PRId32 " diagSeq=%" PRIu32 "\n",
               p->sample_age_ms == UINT32_MAX ? (int32_t)-1 : (int32_t)p->sample_age_ms, p->read_ok,
               p->read_errs, p->consec_sample_errs, p->diag_valid ? 1 : 0,
               p->diag_age_ms == UINT32_MAX ? (int32_t)-1 : (int32_t)p->diag_age_ms, p->diag_seq);
        printf("supply: mode=%s(%d) vbusPresent=%d intervalS=%" PRIu32 " restored=%d startRtc=%" PRId64
               " health=%d lowPct=%d vlow=%d lowTrack=%d\n",
               cli_supply_mode_name(s_cli_snap.supply_mode), (int)s_cli_snap.supply_mode,
               s_cli_snap.supply_in.vbus_present ? 1 : 0, s_cli_snap.interval_duration_s,
               s_cli_snap.interval_restored ? 1 : 0, s_cli_snap.interval_start_rtc_epoch_s,
               (int)s_cli_snap.health, p->low_pct_confirmed ? 1 : 0, p->vlow_confirmed ? 1 : 0,
               p->low_track ? 1 : 0);
        printf("guard: rails=%" PRIu32 "/%" PRIu32 "/%" PRIu32 " adcRep=%" PRIu32 "/%" PRIu32
               " i2c=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "\n",
               p->rail_drift_events, p->rail_fix_ok, p->rail_fix_fail, p->adc_repair_count,
               p->adc_repair_fails_total, p->i2c_first_err, p->i2c_recover_ok, p->i2c_resync_fail);
        printf("review: ready=%d kind=%s seq=%" PRIu32 " ack=%" PRIu32 " unread=%d expectedOff=%d"
               " aligned=%d preVbat=%u prePct=%u coredump=%d label=%s\n",
               s_cli_snap.review_ready ? 1 : 0,
               cli_review_kind_name(s_cli_snap.review_res.cls), s_cli_snap.review_in.seq,
               s_cli_snap.review_ack_seq, s_cli_snap.has_unread_review ? 1 : 0,
               s_cli_snap.review_in.expected_manual_poweroff ? 1 : 0,
               s_cli_snap.review_res.has_aligned_pre_power ? 1 : 0,
               (unsigned)s_cli_snap.review_res.pre_vbat_mv, (unsigned)s_cli_snap.review_res.pre_pct,
               s_cli_snap.review_in.coredump_present ? 1 : 0, s_cli_snap.review_in.time_label);
        for (uint32_t i = 0u; i < s_cli_snap.recent_count && i < PWRW_BRIDGE_RECENT_CAP; ++i) {
            const pwrw_recent_boot_t *r = &s_cli_snap.recent[i];
            printf("recent[%lu]: seq=%" PRIu32 " rst=%u time=\"%s\" type=\"%s\" detail=%d\n",
                   (unsigned long)i, r->seq, (unsigned)r->reset_reason, r->time_label,
                   r->type_label, r->detail_available ? 1 : 0);
        }
        printf("biz: rec=%d ota=%d dl=%d fmt=%d sd=%d metro=%d pslog=%d lines=%" PRIu32
               " gen=%" PRIu32 " stop=%d\n",
               s_cli_snap.rec_busy ? 1 : 0, s_cli_snap.ota_busy ? 1 : 0,
               s_cli_snap.ble_dl_busy ? 1 : 0, s_cli_snap.format_busy ? 1 : 0,
               s_cli_snap.sd_mounted ? 1 : 0, s_cli_snap.metronome_running ? 1 : 0,
               s_cli_snap.pslog_running ? 1 : 0, power_axp_pslog_lines_written(),
               power_axp_pslog_generation(), (int)power_axp_pslog_stop_reason());
        printf("logRing: en=%d cap=%" PRIu32 " used=%" PRIu32 " dropped=%" PRIu64 " isrSkip=%" PRIu32 "\n",
               s_cli_snap.log_ring.enabled ? 1 : 0, s_cli_snap.log_ring.capacity_bytes,
               s_cli_snap.log_ring.used_bytes, (unsigned long long)s_cli_snap.log_ring.dropped_bytes,
               s_cli_snap.log_ring.isr_skipped_count);
    }

    pwrw_export_status_t est;
    pwrw_export_esp_get_status(&est);
    printf("export: st=%d(%s) gate=%s done=%" PRIu32 "/%" PRIu32 " data=%" PRIu32 "/%" PRIu32
           " manifest=%d redact=%d stalled=%d durMs=%" PRIu32 " stallMs=%" PRIu32 " hwmb=%" PRIu32 "\n",
           est.state, pwrw_export_state_name(est.state), pwrw_export_gate_name(est.block_gate),
           est.files_done, est.files_total, est.files_succeeded_data, est.files_expected_data,
           est.manifest_written ? 1 : 0, est.redact_names ? 1 : 0, est.stalled ? 1 : 0,
           est.duration_ms, est.stall_ms, est.worker_stack_hwm_bytes);
    printf("exportDir: name=\"%s\" path=\"%s\" lastErr=%" PRId32 " startMs=%" PRIu32 " endMs=%" PRIu32 "\n",
           est.dir_name, est.dir_path, est.last_error, est.start_uptime_ms, est.end_uptime_ms);
    return have ? 0 : 1;
}

static int cmd_diag_exportsd(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[2], "cancel") == 0) {
        pwrw_export_request_cancel();
        printf("exportsd cancel requested\n");
        return 0;
    }
    bool redact = true;
    if (argc >= 3) {
        if (strcmp(argv[2], "full") == 0) {
            redact = false;
        } else if (strcmp(argv[2], "redact") != 0) {
            printf("Usage: diag exportsd [redact|full|cancel]  (default redact; serial status: diag pwrw)\n");
            return 1;
        }
    }
    const pwrw_export_gate_t gate = pwrw_export_request_start(redact);
    printf("exportsd request: gate=%s redact=%d\n", pwrw_export_gate_name(gate), redact ? 1 : 0);
    return gate == PWRW_EXPORT_GATE_OK ? 0 : 1;
}

static int cmd_diag_exportread(int argc, char **argv)
{
    if (argc < 3 || argv[2] == NULL || argv[3] == NULL ||
        !pwrw_export_is_allowed_bundle_file(argv[2], argv[3])) {
        printf("Usage: diag exportread <DIAG_dir> <allowed_file> (strict whitelist)\n");
        return 1;
    }
    if (pwrw_export_is_running()) {
        printf("export still running, wait until done before exportread\n");
        return 1;
    }
    char full[160];
    snprintf(full, sizeof(full), "%s/%s/%s", BOARD_SD_MOUNT_POINT, argv[2], argv[3]);
    struct stat st;
    if (stat(full, &st) != 0 || st.st_size < 0) {
        printf("bundle file not found: %s\n", full);
        return 1;
    }
    FILE *f = fopen(full, "rb");
    if (f == NULL) {
        printf("bundle fopen failed: %s\n", full);
        return 1;
    }
    const long size = (long)st.st_size;
    printf("-----BEGIN %s size=%ld send=%ld-----\n", argv[3], size, size);
    fflush(stdout);

    static uint8_t s_er_raw[GET_CHUNK_RAW];
    static uint8_t s_er_b64[GET_B64_LINE];
    long sent = 0;
    while (sent < size) {
        size_t want = (size_t)(size - sent);
        if (want > sizeof(s_er_raw)) {
            want = sizeof(s_er_raw);
        }
        const size_t n = fread(s_er_raw, 1, want, f);
        if (n == 0u) {
            break;
        }
        b64_encode(s_er_raw, n, (char *)s_er_b64);
        const size_t olen = 4u * ((n + 2u) / 3u);
        fwrite(s_er_b64, 1, olen, stdout);
        fputc('\n', stdout);
        fflush(stdout);
        sent += (long)n;
    }
    fclose(f);
    printf("-----END %s sent=%ld-----\n", argv[3], sent);
    fflush(stdout);
    return sent == size ? 0 : 1;
}

static const char *cli_test_stage_name(uint8_t st)
{
    switch (st) {
    case PWRW_TEST_STAGE_IDLE: return "idle";
    case PWRW_TEST_STAGE_RUNNING: return "running";
    case PWRW_TEST_STAGE_STOPPING: return "stopping";
    case PWRW_TEST_STAGE_FINALIZING: return "finalizing";
    case PWRW_TEST_STAGE_REPORT: return "report";
    default: return "unknown";
    }
}

static const char *cli_test_block_key(pwrw_test_block_t b)
{
    switch (b) {
    case PWRW_TEST_BLOCK_OK: return "ok";
    case PWRW_TEST_BLOCK_VBUS: return "vbus";
    case PWRW_TEST_BLOCK_REC: return "rec";
    case PWRW_TEST_BLOCK_FW: return "fw";
    case PWRW_TEST_BLOCK_EXPORT: return "export";
    case PWRW_TEST_BLOCK_SLOG: return "slog";
    case PWRW_TEST_BLOCK_FORMAT: return "format";
    case PWRW_TEST_BLOCK_METRONOME: return "metro";
    case PWRW_TEST_BLOCK_SD: return "sd";
    case PWRW_TEST_BLOCK_PCT_UNKNOWN: return "pct_unknown";
    case PWRW_TEST_BLOCK_LOW_PCT: return "low_pct";
    default: return "unknown";
    }
}

static int cmd_pwrw_test(int argc, char **argv)
{
    static EXT_RAM_BSS_ATTR pwrw_test_esp_status_t s_ts;
    const char *sub = argc >= 2 ? argv[1] : "status";
    if (strcmp(sub, "start") == 0) {
        if (argc < 3) {
            printf("Usage: pwrw test start <5|10|20>\n");
            return 1;
        }
        const char *dstr = argv[2];
        if (strcmp(dstr, "5") != 0 && strcmp(dstr, "10") != 0 && strcmp(dstr, "20") != 0) {
            printf("Usage: pwrw test start <5|10|20>\n");
            return 1;
        }
        const uint8_t dur = (uint8_t)(strcmp(dstr, "5") == 0 ? 5u : (strcmp(dstr, "10") == 0 ? 10u : 20u));
        const pwrw_test_block_t blk = pwrw_test_esp_request_start(dur);
        printf("PWRW_TEST_START gate=%s code=%d\n", cli_test_block_key(blk), (int)blk);
        return blk == PWRW_TEST_BLOCK_OK ? 0 : 1;
    }
    if (strcmp(sub, "finish") == 0) {
        pwrw_test_esp_finish_early();
        printf("PWRW_TEST_CMD finish_requested\n");
        return 0;
    }
    if (strcmp(sub, "cancel") == 0) {
        pwrw_test_esp_request_cancel();
        printf("PWRW_TEST_CMD cancel_requested\n");
        return 0;
    }
    if (strcmp(sub, "status") != 0) {
        printf("Usage: pwrw test [start <5|10|20>|finish|cancel|status]\n");
        return 1;
    }
    pwrw_test_esp_get_status(&s_ts);
    long long slope_milli = -2147483648LL;
    if (s_ts.stage == PWRW_TEST_STAGE_REPORT && s_ts.cur.report.has_slope) {
        slope_milli = (long long)(s_ts.cur.report.slope_mv_per_min * 1000.0 +
                                  (s_ts.cur.report.slope_mv_per_min >= 0.0 ? 0.5 : -0.5));
    }
    printf("PWRW_TEST stage=%s dur=%u running=%d fin=%d remain=%lu elapsed=%lu eff=%lu lit=%lu "
           "vbat=%u status=%d reason=%d has_slope=%d slope_milli=%lld badge=%d csv=%s last=%d "
           "incomplete=%d last_slope=%.24s rep_ev=%lu can_ev=%lu err_ev=%lu ver=%lu\n",
           cli_test_stage_name(s_ts.stage), (unsigned)s_ts.dur_min, s_ts.running ? 1 : 0,
           s_ts.finishing ? 1 : 0, (unsigned long)s_ts.remain_s, (unsigned long)s_ts.elapsed_s,
           (unsigned long)s_ts.eff_off_s, (unsigned long)s_ts.lit_s, (unsigned)s_ts.vbat_now_mv,
           s_ts.stage == PWRW_TEST_STAGE_REPORT ? (int)s_ts.cur.test_status : -1,
           s_ts.stage == PWRW_TEST_STAGE_REPORT ? (int)s_ts.cur.reason : -1,
           (s_ts.stage == PWRW_TEST_STAGE_REPORT && s_ts.cur.report.has_slope) ? 1 : 0,
           slope_milli, s_ts.stage == PWRW_TEST_STAGE_REPORT ? (int)s_ts.cur.report.badge : -1,
           s_ts.stage == PWRW_TEST_STAGE_REPORT && s_ts.cur.csv_name[0] != '\0' ? s_ts.cur.csv_name : "-",
           s_ts.has_last_report ? 1 : 0, s_ts.last_incomplete ? 1 : 0,
           s_ts.last_slope_text[0] != '\0' ? s_ts.last_slope_text : "--",
           (unsigned long)s_ts.report_event_seq, (unsigned long)s_ts.cancel_event_seq,
           (unsigned long)s_ts.error_event_seq, (unsigned long)s_ts.version);
    if (s_ts.error_event_seq > 0u && s_ts.error_text[0] != '\0' && !s_ts.error_is_block) {
        printf("PWRW_TEST_ERR text=%s\n", s_ts.error_text);
    }
    return 0;
}

static int cmd_pwrw_top(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "restart") == 0) {
        printf("pwrw restart now (SW reboot for review/NVS persistence grey test)\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(50));
        esp_restart();
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "test") == 0) {
        return cmd_pwrw_test(argc - 1, argv + 1);
    }
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        return cmd_diag_pwrw(2, argv);
    }
    if (strcmp(argv[1], "ack") == 0) {
        pwrw_bridge_request_ack_review();
        printf("pwrw review ack requested\n");
        return 0;
    }
    if (strcmp(argv[1], "refresh") == 0) {
        pwrw_bridge_request_refresh();
        printf("pwrw refresh requested\n");
        return 0;
    }
    printf("Usage: pwrw [status|ack|refresh|restart|test ...]\n");
    return 1;
}
#endif // BEECORD_HAS_PWR_WIDGET

static int cmd_diag(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "history") == 0) {
        return diag_history_print(false);
    }
    if (strcmp(argv[1], "export") == 0) {
        const int history_rc = diag_history_print(true);
        const int power_rc = diag_esp_print_power(true);
        return history_rc == 0 ? power_rc : history_rc;
    }
    if (strcmp(argv[1], "power") == 0) {
        return diag_esp_print_power(false);
    }
    if (strcmp(argv[1], "flush") == 0) {
        return diag_esp_flush_power() == 0 ? 0 : 1;
    }
#if defined(BEECORD_DIAG_TEST_COMMANDS)
    if (strcmp(argv[1], "coredump") == 0 && argc >= 3 && strcmp(argv[2], "erase") == 0) {
        return esp_core_dump_image_erase() == ESP_OK ? 0 : 1;
    }
#endif
    if (strcmp(argv[1], "coredump") == 0) {
        return diag_coredump_print(argc >= 3 && strcmp(argv[2], "base64") == 0);
    }
#ifdef BEECORD_HAS_PWR_WIDGET
    if (strcmp(argv[1], "pwrw") == 0) {
        return cmd_diag_pwrw(argc, argv);
    }
    if (strcmp(argv[1], "exportsd") == 0) {
        return cmd_diag_exportsd(argc, argv);
    }
    if (strcmp(argv[1], "exportread") == 0) {
        return cmd_diag_exportread(argc, argv);
    }
#endif
#if defined(BEECORD_DIAG_TEST_COMMANDS)
    if (strcmp(argv[1], "clear") == 0) {
        return diag_history_clear() == 0 ? 0 : 1;
    }
    if (strcmp(argv[1], "fill") == 0 && argc == 3) {
        char *end = NULL;
        const long count = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || count < 1 || count > 128) {
            printf("fill count must be 1..128\n");
            return 1;
        }
        diag_boot_record_t record;
        memset(&record, 0, sizeof(record));
        record.pmic_on = 0xFF;
        record.pmic_off = 0xFF;
        record.rtc_local_epoch_s = -1;
        record.battery_pct = 0xFF;
        snprintf(record.fw_version, sizeof(record.fw_version), "test");
        for (long i = 0; i < count; ++i) {
            if (diag_history_append(&record) < 0) {
                printf("fill save failed at %ld\n", i);
                return 1;
            }
        }
        return diag_history_print(false);
    }
    if (strcmp(argv[1], "crash") == 0) {
        printf("diag crash injection\n");
        fflush(stdout);
        esp_system_abort("diag crash injection");
    }
#endif
    printf("Usage:\n  diag history             查看启动历史\n"
           "  diag power               查看轮换窗口与事故电源快照\n"
           "  diag export              导出启动与电源 JSONL\n"
           "  diag flush               主动保存当前电源现场\n"
           "  diag coredump            查看崩溃转储摘要\n"
           "  diag coredump base64     导出崩溃转储\n");
#ifdef BEECORD_HAS_PWR_WIDGET
    printf("  diag pwrw [ack]          W2 电源/复盘/导出状态快照或复盘确认\n"
           "  diag exportsd [redact|full|cancel]  后台全量诊断导出 TF 卡（默认药名剂量脱敏）\n"
           "  diag exportread <DIAG_dir> <file>   白名单子目录文件 base64 拉取\n"
           "  pwrw [status|ack|refresh] W2 只读快照 / 复盘确认 / 异步补采请求\n"
           "  pwrw test [start 5|10|20|finish|cancel|status]  UI 同源待机体检灰度控制\n");
#endif
    return 1;
}

static int cmd_format(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "confirm") != 0) {
        printf("警告：格式化会清除卡上全部数据，且仅在无法识别的卡上可用。\n");
        printf("用法: format confirm  显式确认并异步提交；结果见日志和屏幕\n");
        return 1;
    }
    const esp_err_t ret = buzz_cmds_format_action(BUZZ_FORMAT_CONFIRM);
    if (ret != ESP_OK) {
        printf("格式化请求提交失败: %s\n", esp_err_to_name(ret));
        return 1;
    }
    printf("格式化请求已提交，结果见日志和屏幕\n");
    return 0;
}

// ---------- med（W1 T2.7：只读状态 + 测试动作入口；默认不打印药品名） ----------

#ifdef BEECORD_HAS_MED
static int cmd_med(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        med_service_status_t st;
        med_service_get_status(&st);
        printf("med storeEpoch=%" PRIu32 " planVersion=%" PRIu32 " hasPlan=%u timeValid=%u timeSuspect=%u\n",
               st.store_epoch, st.plan_version, (unsigned)st.has_plan,
               (unsigned)st.time_valid, (unsigned)st.time_suspect);
        printf("buffered=%" PRIu32 " today=%" PRIu32 " unsaved=%" PRIu32
               " maxSeq=%" PRIu32 " ackedSeq=%" PRIu32 " oldestSeq=%" PRIu32
               " dropped=%" PRIu32 "\n",
               st.buffered_count, st.today_count, st.unsaved_count, st.max_seq,
               st.acked_seq, st.oldest_seq, st.dropped);
        for (uint8_t i = 0; i < st.rem_count && i < MED_STORE_REM_MAX; i++) {
            char id[MED_ID_HEX_LEN + 1];
            med_id_format(st.rem[i].slot_id, id);
            printf("rem[%u] slot=%s promptCount=%u finished=%u snoozed=%u\n",
                   (unsigned)i, id, (unsigned)st.rem[i].prompt_count,
                   (unsigned)st.rem[i].finished, (unsigned)st.rem[i].snoozed);
        }
        return 0;
    }
    const bool is_snooze = strcmp(argv[1], "snooze") == 0;
    if (!is_snooze && strcmp(argv[1], "taken") != 0 && strcmp(argv[1], "skipped") != 0) {
        printf("Usage:\n  med status [--no-names]       只读状态（不含药品名）\n"
               "  med taken|skipped <slot> [item]  测试动作（item 缺省=整时段未终态项）\n"
               "  med snooze <slot>             稍后 10 分钟\n");
        return 1;
    }
    if (argc < 3) {
        printf("缺少 slot 下标\n");
        return 1;
    }
    char *end = NULL;
    const long slot = strtol(argv[2], &end, 10);
    if (end == argv[2] || *end != '\0' || slot < 0 || slot >= (long)MED_SLOTS_MAX) {
        printf("slot 须为 0..%d\n", (int)MED_SLOTS_MAX - 1);
        return 1;
    }
    long item = MED_ACTION_ITEM_ALL;
    if (!is_snooze && argc >= 4) {
        item = strtol(argv[3], &end, 10);
        if (end == argv[3] || *end != '\0' || item < 0 ||
            item >= (long)MED_ITEMS_PER_SLOT_MAX) {
            printf("item 须为 0..%d（缺省=整时段）\n", (int)MED_ITEMS_PER_SLOT_MAX - 1);
            return 1;
        }
    }
    const med_action_t act = {
        .kind = is_snooze ? (uint8_t)MED_ACTION_SNOOZE
                          : (strcmp(argv[1], "taken") == 0 ? (uint8_t)MED_ACTION_TAKEN
                                                           : (uint8_t)MED_ACTION_SKIPPED),
        .slot_index = (uint8_t)slot,
        .item_index = (uint8_t)item,
    };
    const int rc = med_service_post_action(&act);
    if (rc < 0) {
        printf("med action rejected rc=%d\n", rc);
        return 1;
    }
    printf("med action %s slot=%ld item=%ld queued\n", argv[1], slot, item);
    return 0;
}
#endif

// ---------- REPL 启动 ----------

esp_err_t console_cmd_start_repl(void)
{
    if (s_repl_started) {
        return ESP_ERR_INVALID_STATE;
    }

    // 注意：esp_console_init 由 new_repl 内部的 esp_console_common_init 完成，
    // 不能自己先调（重复初始化返回 ESP_ERR_INVALID_STATE 导致 repl create failed）
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_cfg.prompt = "beecord> ";
    // M5.1：`ui snap` 的 LVGL 快照渲染（lv_draw_dispatch）在本任务上下文执行，
    // 默认 4KB 栈溢出（实测 stack overflow in task console_repl）→ 16KB
    repl_cfg.task_stack_size = 16384;
    esp_console_dev_usb_serial_jtag_config_t dev_cfg =
        ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    esp_console_repl_t *repl = NULL;
    const esp_err_t repl_ret = esp_console_new_repl_usb_serial_jtag(&dev_cfg, &repl_cfg, &repl);
    if (repl_ret != ESP_OK) {
        ESP_LOGE(TAG, "repl create failed: %s", esp_err_to_name(repl_ret));
        return repl_ret;
    }

    const esp_console_cmd_t rec_cmd = {
        .command = "rec",
        .help = "录音控制",
        .hint = "start [ogg|wav]|stop|toggle",
        .func = &cmd_rec,
    };
    const esp_console_cmd_t ls_cmd = {
        .command = "ls",
        .help = "列出 TF 卡根目录文件",
        .hint = NULL,
        .func = &cmd_ls,
    };
    const esp_console_cmd_t fileinfo_cmd = {
        .command = "fileinfo",
        .help = "读取文件元数据及耗时；fileinfo <id> persist 显式迁移已有 sidecar CRC",
        .hint = "<文件名>",
        .func = &cmd_fileinfo,
    };
    const esp_console_cmd_t get_cmd = {
        .command = "get",
        .help = "base64 导出 TF 卡文件（串口传输）",
        .hint = "<文件名> [最大字节数]",
        .func = &cmd_get,
    };
    const esp_console_cmd_t gain_cmd = {
        .command = "gain",
        .help = "设置麦克风增益 dB（0~37.5）",
        .hint = "<dB>",
        .func = &cmd_gain,
    };
    const esp_console_cmd_t ble_cmd = {
        .command = "ble",
        .help = "BLE 状态或异步开关（模式/状态/窗口/连接/MTU/订阅）",
        .hint = "[on|off]",
        .func = &cmd_ble,
    };
    const esp_console_cmd_t heap_cmd = {
        .command = "heap",
        .help = "堆余量（内部 RAM / 含 PSRAM / 历史最小内部）",
        .hint = NULL,
        .func = &cmd_heap,
    };
    const esp_console_cmd_t am_cmd = {
        .command = "am",
        .help = "音频实例/句柄诊断与麦开关循环测试",
        .hint = "[status|miccycle <n>]",
        .func = &cmd_am,
    };
#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    const esp_console_cmd_t tasks_cmd = {
        .command = "tasks",
        .help = "任务栈水位与分域堆余量（M5.6 审计，只读）",
        .hint = NULL,
        .func = &cmd_tasks,
    };
#endif
    const esp_console_cmd_t i2cscan_cmd = {
        .command = "i2cscan",
        .help = "扫描共享 I2C 总线未知地址（PWR 扩展器候选探测）",
        .hint = NULL,
        .func = &cmd_i2cscan,
    };
    const esp_console_cmd_t keylvl_cmd = {
        .command = "keylvl",
        .help = "打印按键原始电平（未映射候选只读，不启用动作）",
        .hint = NULL,
        .func = &cmd_keylvl,
    };
    const esp_console_cmd_t settings_cmd = {
        .command = "settings",
        .help = "设置项总览（NVS 持久化：质量/增益/提示音/亮度/熄屏时间）；settings beep [on|off] 查改提示音",
        .hint = "[beep [on|off]]",
        .func = &cmd_settings,
    };
    const esp_console_cmd_t rtc_cmd = {
        .command = "rtc",
        .help = "RTC 状态查询 / rtc set <epochMs> <utcOffsetMin> 调试设置",
        .hint = "[set <epochMs> <offsetMin>]",
        .func = &cmd_rtc,
    };
    const esp_console_cmd_t pwr_cmd = {
        .command = "pwr",
        .help = "电源状态查询；pwr irq/raw/detail 只读，pwr keyon 验证 PWR 中断使能写入",
        .hint = "[irq|raw|detail|keyon]",
        .func = &cmd_pwr,
    };
    const esp_console_cmd_t reclvl_cmd = {
        .command = "reclvl",
        .help = "录音实时统计（状态/时长/电平/字节/标记），电平条排查用",
        .hint = NULL,
        .func = &cmd_reclvl,
    };
    const esp_console_cmd_t quality_cmd = {
        .command = "quality",
        .help = "录音质量两档（0 标准 44kbps / 1 省空间 24kbps，下次录音生效）",
        .hint = "0|1",
        .func = &cmd_quality,
    };
    const esp_console_cmd_t format_cmd = {
        .command = "format",
        .help = "格式化无法识别的 TF 卡（必须显式 confirm）",
        .hint = "confirm",
        .func = &cmd_format,
    };
    const esp_console_cmd_t model_cmd = {
        .command = "model",
        .help = "设备 UI 模型快照（存储/文件/BLE/传输状态）",
        .hint = NULL,
        .func = &cmd_model,
    };
    const esp_console_cmd_t diag_cmd = {
        .command = "diag",
        .help = "启动/电源现场与崩溃转储查询/导出；flush 主动保存电源现场",
        .hint = "[history|power|export|flush|coredump [base64]]",
        .func = &cmd_diag,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&rec_cmd), TAG, "register rec failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&ls_cmd), TAG, "register ls failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&fileinfo_cmd), TAG, "register fileinfo failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&get_cmd), TAG, "register get failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&gain_cmd), TAG, "register gain failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&ble_cmd), TAG, "register ble failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&heap_cmd), TAG, "register heap failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&am_cmd), TAG, "register am failed");
    const esp_console_cmd_t pm_cmd = {
        .command = "pm",
        .help = "熄屏电源策略状态与 RAM 档位（不持久化）",
        .hint = "[status|mode|mask|clearfuse|ping|locks|minfreq|autotest]",
        .func = &cmd_pm,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&pm_cmd), TAG, "register pm failed");
    // 启动即按默认 RAM 档初始化策略与集中 PM 配置（P2 构建下默认 mode 1 显式保持 {240,240,false}）
    lpm_service_init();
#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&tasks_cmd), TAG, "register tasks failed");
#endif
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&i2cscan_cmd), TAG, "register i2cscan failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&keylvl_cmd), TAG, "register keylvl failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&quality_cmd), TAG, "register quality failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&reclvl_cmd), TAG, "register reclvl failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&settings_cmd), TAG, "register settings failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&pwr_cmd), TAG, "register pwr failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&rtc_cmd), TAG, "register rtc failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&format_cmd), TAG, "register format failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&model_cmd), TAG, "register model failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&diag_cmd), TAG, "register diag failed");
#ifdef BEECORD_HAS_MED
    const esp_console_cmd_t med_cmd = {
        .command = "med",
        .help = "用药提醒只读状态 / 测试动作（不打印药品名）",
        .hint = "status|taken|skipped <slot> [item]|snooze <slot>",
        .func = &cmd_med,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&med_cmd), TAG, "register med failed");
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
    const esp_console_cmd_t pwrw_cmd = {
        .command = "pwrw",
        .help = "W2 电源诊断灰度状态（只读快照 / ack / refresh / test）",
        .hint = "[status|ack|refresh|restart] | test [start 5|10|20|finish|cancel|status]",
        .func = &cmd_pwrw_top,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&pwrw_cmd), TAG, "register pwrw failed");
#endif

    ESP_RETURN_ON_ERROR(esp_console_start_repl(repl), TAG, "repl start failed");

    s_repl_started = true;
    ESP_LOGI(TAG, "REPL ready (USB Serial/JTAG), try 'rec start [ogg|wav]' / 'rec stop' / 'ls'");
    return ESP_OK;
}
