// Beecord 2.16 桌面 UI 的 REPL 命令实现（desk_console.c）。
// 与手表 ui_console 对齐：screen/beep/ui snap；导航调试改为 `ui page`（无 tileview）。
#include "desk_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_console.h"
#include "esp_err.h"
#include "esp_timer.h"

#include "board.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "device_model.h"
#include "screen_pwr.h"
#include "sys/beep_play.h"
#include "ui_snapshot.h"
#include "ui_task.h"
#ifdef BEECORD_HAS_METRONOME
#include "metronome_runtime.h"
#endif
#ifdef BEECORD_HAS_PWR_WIDGET
#include "desk_pwr.h"
#endif

static const char *TAG = "desk_console";

#if defined(BEECORD_UI_INJECT)
#include <unistd.h>
#include "lvgl.h"
#include "desk_hanoi.h"

lv_obj_t *lv_indev_search_obj(lv_obj_t *obj, lv_point_t *point);

static lv_indev_t *s_inj_indev;
static volatile int32_t s_inj_x;
static volatile int32_t s_inj_y;
static volatile uint32_t s_inj_until_tick;
static volatile bool s_inj_hold;

static void ui_inj_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    bool down = s_inj_hold;
    if (down && (int32_t)(lv_tick_get() - s_inj_until_tick) >= 0) {
        down = false;
        s_inj_hold = false;
    }
    data->point.x = (int16_t)s_inj_x;
    data->point.y = (int16_t)s_inj_y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static int ui_inj_ensure_indev(void)
{
    board_display_lock(0);
    if (s_inj_indev == NULL) {
        s_inj_indev = lv_indev_create();
        if (s_inj_indev != NULL) {
            lv_indev_set_type(s_inj_indev, LV_INDEV_TYPE_POINTER);
            lv_indev_set_read_cb(s_inj_indev, ui_inj_read_cb);
            lv_indev_set_display(s_inj_indev, lv_display_get_default());
        }
    }
    board_display_unlock();
    return s_inj_indev != NULL ? 0 : 1;
}

static void bc_b64_encode(const uint8_t *in, size_t len, char *out)
{
    static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0u;
    for (size_t i = 0; i < len; i += 3u) {
        uint32_t v = (uint32_t)in[i] << 16;
        const size_t rem = len - i;
        if (rem > 1u) v |= (uint32_t)in[i + 1u] << 8;
        if (rem > 2u) v |= in[i + 2u];
        out[o++] = tab[(v >> 18) & 0x3Fu];
        out[o++] = tab[(v >> 12) & 0x3Fu];
        out[o++] = rem > 1u ? tab[(v >> 6) & 0x3Fu] : '=';
        out[o++] = rem > 2u ? tab[v & 0x3Fu] : '=';
    }
}

static int ui_cmd_bmpchunk(int argc, char **argv)
{
    if (argc < 4) {
        printf("Usage: ui bmpchunk <off> <len>\n");
        return 1;
    }
    const long off = atol(argv[2]);
    const long want = atol(argv[3]);
    if (off < 0 || want <= 0 || want > 12288) {
        printf("bmpchunk bad range\n");
        return 1;
    }
    char full[128];
    snprintf(full, sizeof(full), "%s/snap.bmp", BOARD_SD_MOUNT_POINT);
    FILE *f = fopen(full, "rb");
    if (f == NULL) {
        printf("bmpchunk open failed\n");
        return 1;
    }
    if (fseek(f, off, SEEK_SET) != 0) {
        fclose(f);
        printf("bmpchunk seek failed\n");
        return 1;
    }
    static uint8_t s_bc_raw[12288];
    static char s_bc_b64[16384];
    const size_t n = fread(s_bc_raw, 1, (size_t)want, f);
    fclose(f);
    bc_b64_encode(s_bc_raw, n, s_bc_b64);
    const size_t olen = 4u * ((n + 2u) / 3u);
    printf("-----BEGIN BMPCHUNK off=%ld n=%u-----\n", off, (unsigned)n);
    fwrite(s_bc_b64, 1, olen, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    printf("-----END BMPCHUNK-----\n");
    return 0;
}

static int cmd_ui_inject(int argc, char **argv)
{
    if (strcmp(argv[1], "bmpchunk") == 0) {
        return ui_cmd_bmpchunk(argc, argv);
    }
    if (strcmp(argv[1], "hstate") == 0) {
#if defined(BEECORD_HAS_HANOI)
        int32_t st[16];
        desk_hanoi_debug_state(st, 16u);
        printf("hstate n=%ld moves=%ld won=%ld sel=%ld cf=%ld notice=%ld hist=%ld "
               "fx=%ld tmrp=%ld flyh=%ld sch=%ld scopa=%ld layh=%ld vis=%ld badbox=%ld icovf=%ld\n",
               (long)st[0], (long)st[1], (long)st[2], (long)st[3], (long)st[4], (long)st[5],
               (long)st[6], (long)st[7], (long)st[8], (long)st[9], (long)st[10], (long)st[11],
               (long)st[12], (long)st[13], (long)st[14], (long)st[15]);
        return 0;
#else
        printf("hstate unsupported\n");
        return 1;
#endif
    }
    if (strcmp(argv[1], "itap") == 0 && argc >= 4) {
        if (screen_pwr_is_off()) {
            printf("itap rejected: screen off\n");
            return 1;
        }
        if (ui_inj_ensure_indev() != 0) {
            return 1;
        }
        const int x = atoi(argv[2]);
        const int y = atoi(argv[3]);
        int hold_ms = argc >= 5 ? atoi(argv[4]) : 120;
        if (x < 0 || x >= 480 || y < 0 || y >= 480) {
            printf("itap coord out of range\n");
            return 1;
        }
        if (hold_ms < 40) hold_ms = 40;
        if (hold_ms > 1000) hold_ms = 1000;
        s_inj_x = x;
        s_inj_y = y;
        s_inj_hold = true;
        s_inj_until_tick = lv_tick_get() + (uint32_t)hold_ms;
        usleep((useconds_t)(hold_ms + 180) * 1000u);
        printf("itap done x=%d y=%d hold=%d\n", x, y, hold_ms);
        return 0;
    }
    if (strcmp(argv[1], "idown") == 0 && argc >= 4) {
        if (screen_pwr_is_off()) {
            printf("idown rejected: screen off\n");
            return 1;
        }
        if (ui_inj_ensure_indev() != 0) {
            return 1;
        }
        const int x = atoi(argv[2]);
        const int y = atoi(argv[3]);
        s_inj_x = x;
        s_inj_y = y;
        s_inj_hold = true;
        s_inj_until_tick = lv_tick_get() + 15000u; // 15s 安全兜底防卡按压
        printf("idown armed x=%d y=%d\n", x, y);
        return 0;
    }
    if (strcmp(argv[1], "iup") == 0) {
        s_inj_hold = false;
        usleep(180000);
        printf("iup done\n");
        return 0;
    }
    if (strcmp(argv[1], "idrag") == 0 && argc >= 7) {
        if (screen_pwr_is_off()) {
            printf("idrag rejected: screen off\n");
            return 1;
        }
        if (ui_inj_ensure_indev() != 0) {
            return 1;
        }
        const int x0 = atoi(argv[2]);
        const int y0 = atoi(argv[3]);
        const int x1 = atoi(argv[4]);
        const int y1 = atoi(argv[5]);
        int steps = atoi(argv[6]);
        int step_ms = argc >= 8 ? atoi(argv[7]) : 20;
        if (x0 < 0 || x0 >= 480 || x1 < 0 || x1 >= 480 || y0 < 0 || y0 >= 480 || y1 < 0 || y1 >= 480) {
            printf("idrag coord out of range\n");
            return 1;
        }
        if (steps < 2) steps = 2;
        if (steps > 200) steps = 200;
        if (step_ms < 10) step_ms = 10;
        if (step_ms > 100) step_ms = 100;
        const uint32_t budget_ms = (uint32_t)steps * (uint32_t)step_ms + 3000u;
        s_inj_x = x0;
        s_inj_y = y0;
        s_inj_hold = true;
        s_inj_until_tick = lv_tick_get() + budget_ms;
        usleep(30000u);
        const int64_t t0 = esp_timer_get_time();
        for (int i = 1; i <= steps; ++i) {
            s_inj_x = x0 + ((x1 - x0) * i) / steps;
            s_inj_y = y0 + ((y1 - y0) * i) / steps;
            s_inj_until_tick = lv_tick_get() + budget_ms;
            usleep((useconds_t)step_ms * 1000u);
        }
        s_inj_hold = false;
        usleep(120000u);
        const int64_t dt_ms = (esp_timer_get_time() - t0) / 1000LL;
        printf("idrag done from=(%d,%d) to=(%d,%d) steps=%d step_ms=%d elapsed_ms=%lld\n",
               x0, y0, x1, y1, steps, step_ms, (long long)dt_ms);
        return 0;
    }
    if (strcmp(argv[1], "hgrid") == 0 && argc >= 7) {
        const int x = atoi(argv[2]);
        const int y = atoi(argv[3]);
        const int w = atoi(argv[4]);
        const int h = atoi(argv[5]);
        const int inset = atoi(argv[6]);
        if (w <= 2 * inset || h <= 2 * inset || inset < 0) {
            printf("hgrid bad rect\n");
            return 1;
        }
        board_display_lock(0);
        lv_point_t cpt = { .x = (int16_t)(x + w / 2), .y = (int16_t)(y + h / 2) };
        lv_obj_t *ref = lv_indev_search_obj(lv_scr_act(), &cpt);
        int ok = 0;
        for (int r = 0; r < 9; r++) {
            for (int c = 0; c < 9; c++) {
                lv_point_t pt = {
                    .x = (int16_t)(x + inset + ((w - 2 * inset) * c) / 8),
                    .y = (int16_t)(y + inset + ((h - 2 * inset) * r) / 8),
                };
                if (lv_indev_search_obj(lv_scr_act(), &pt) == ref) {
                    ok++;
                }
            }
        }
        board_display_unlock();
        printf("hgrid ref=%p ok=%d total=81 bad=%d\n", (void *)ref, ok, 81 - ok);
        return (ref != NULL && ok == 81) ? 0 : 1;
    }
    printf("Usage: ui itap <x> <y> [ms] | ui idown <x> <y> | ui iup | ui idrag <x0> <y0> <x1> <y1> <steps> [step_ms] | ui hgrid <x> <y> <w> <h> <inset>\n");
    return 1;
}
#endif

static int cmd_screen(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "mode") == 0) {
        if (argc >= 3) {
            const int m = atoi(argv[2]);
            if (m < 0 || m > 2 || !screen_pwr_set_sleep_mode((uint8_t)m)) {
                printf("screen mode set failed (supported=%d fused=%d)\n",
                       (int)board_display_low_power_supported(), (int)screen_pwr_low_power_fused());
                return 1;
            }
        }
        printf("screen mode=%u supported=%d fused=%d off=%d\n",
               (unsigned)screen_pwr_get_sleep_mode(), (int)board_display_low_power_supported(),
               (int)screen_pwr_low_power_fused(), (int)screen_pwr_is_off());
        return 0;
    }
    if (argc < 2 || (strcmp(argv[1], "off") != 0 && strcmp(argv[1], "on") != 0)) {
        printf("Usage:\n  screen off|on  熄屏/亮屏（调试）\n  screen mode [0|1|2]  (0=black overlay, 1=deep standby, 2=display off)\n");
        return 1;
    }
    if (!ui_is_ready()) {
        printf("UI 未初始化\n");
        return 1;
    }
    const bool off = strcmp(argv[1], "off") == 0;
    screen_pwr_set_on(!off);
    printf("screen %s\n", off ? "off" : "on");
    return 0;
}

static int cmd_beep(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage:\n  beep <0-6>        试听提示音（0开始 1停止 2暂停 3继续 4标记 5错误 6连接）\n"
               "  beep t <freq> <dur> <vol>  自定义单音（如 beep t 1000 1000 60）\n");
        return 1;
    }
    if (strcmp(argv[1], "t") == 0) {
        if (argc < 5) {
            printf("用法: beep t <freq_hz> <dur_ms> <vol 0-100>\n");
            return 1;
        }
        const int freq = atoi(argv[2]);
        const int dur = atoi(argv[3]);
        const int vol = atoi(argv[4]);
        if (freq < 100 || freq > 8000 || dur < 20 || dur > 2000 || vol < 0 || vol > 100) {
            printf("参数范围: freq 100-8000 / dur 20-2000ms / vol 0-100\n");
            return 1;
        }
        const esp_err_t ret = beep_play_tone((uint16_t)freq, (uint16_t)dur, vol);
        if (ret != ESP_OK) {
            printf("beep t 失败: %s\n", esp_err_to_name(ret));
            return 1;
        }
        printf("beep t %d %d %d ok\n", freq, dur, vol);
        return 0;
    }
    const int n = atoi(argv[1]);
    if (n < 0 || n >= (int)BEEP_EVT_COUNT) {
        printf("事件号须为 0~%d\n", (int)BEEP_EVT_COUNT - 1);
        return 1;
    }
    const esp_err_t ret = beep_play((beep_event_t)n);
    if (ret != ESP_OK) {
        printf("beep 失败: %s\n", esp_err_to_name(ret));
        return 1;
    }
    printf("beep %d ok\n", n);
    return 0;
}

static int cmd_ui(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "touch") == 0) {
        ui_debug_touch_dump();
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "tstat") == 0) {
        const bool reset = argc >= 3 && strcmp(argv[2], "reset") == 0;
        ui_debug_touch_stats(reset);
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "tprobe") == 0) {
        const int ms = argc >= 3 ? atoi(argv[2]) : 4000;
        ui_debug_touch_probe(ms);
        return 0;
    }
#if defined(BEECORD_UI_INJECT)
    if (argc >= 2 && (strcmp(argv[1], "itap") == 0 || strcmp(argv[1], "idown") == 0 ||
                      strcmp(argv[1], "iup") == 0 || strcmp(argv[1], "idrag") == 0 ||
                      strcmp(argv[1], "bmpchunk") == 0 ||
                      strcmp(argv[1], "hgrid") == 0 ||
                      strcmp(argv[1], "hstate") == 0)) {
        return cmd_ui_inject(argc, argv);
    }
#endif
    if (argc >= 3 && strcmp(argv[1], "page") == 0) {
        // 调试导航：ui page home|list|widgets|med|sync|settings|about|appearance|hanoi|rec
        if (!ui_is_ready()) {
            printf("UI 未初始化\n");
            return 1;
        }
        board_display_lock(0);
        if (strcmp(argv[2], "home") == 0) {
            ui_nav_to_home();
        } else if (strcmp(argv[2], "list") == 0) {
            desk_shell_navigate(DESK_PAGE_LIST);
        } else if (strcmp(argv[2], "widgets") == 0) {
            desk_shell_navigate(DESK_PAGE_WIDGETS);
        } else if (strcmp(argv[2], "med") == 0) {
            desk_shell_navigate(DESK_PAGE_MED);
        } else if (strcmp(argv[2], "sync") == 0) {
            desk_shell_navigate(DESK_PAGE_SYNC);
        } else if (strcmp(argv[2], "settings") == 0) {
            desk_shell_navigate(DESK_PAGE_SETTINGS);
        } else if (strcmp(argv[2], "about") == 0) {
            desk_shell_navigate(DESK_PAGE_ABOUT);
        } else if (strcmp(argv[2], "appearance") == 0) {
            desk_shell_navigate(DESK_PAGE_APPEARANCE);
        } else if (strcmp(argv[2], "hanoi") == 0) {
            desk_shell_navigate(DESK_PAGE_HANOI);
        } else if (strcmp(argv[2], "metronome") == 0) {
#ifdef BEECORD_HAS_METRONOME
            desk_shell_navigate(DESK_PAGE_METRONOME);
#else
            board_display_unlock();
            return 1;
#endif
        } else if (strcmp(argv[2], "rec") == 0) {
            desk_rec_show(true);
#ifdef BEECORD_HAS_PWR_WIDGET
        } else if (strcmp(argv[2], "pwr") == 0) {
            desk_pwr_open_home();
        } else if (strcmp(argv[2], "pwr-review") == 0) {
            desk_pwr_open_review_current();
        } else if (strcmp(argv[2], "pwr-test") == 0) {
            desk_shell_navigate(DESK_PAGE_PWR_TEST);
        } else if (strcmp(argv[2], "pwr-export") == 0) {
            desk_pwr_open_export(false);
#endif
        } else {
            printf("page 须为 home|list|widgets|med|sync|settings|about|appearance|hanoi|metronome|rec%s\n",
#ifdef BEECORD_HAS_PWR_WIDGET
                   "|pwr|pwr-review|pwr-test|pwr-export");
#else
                   "");
#endif
            board_display_unlock();
            return 1;
        }
        board_display_unlock();
        printf("page %s\n", argv[2]);
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "theme") == 0) {
        int id = -1;
        if (strcmp(argv[2], "porcelain") == 0 || strcmp(argv[2], "1") == 0) {
            id = 1;
        } else if (strcmp(argv[2], "graphite") == 0 || strcmp(argv[2], "2") == 0) {
            id = 2;
        }
        if (id < 0) {
            printf("Usage: ui theme 1|2 (1=porcelain 2=graphite)\n");
            return 1;
        }
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 7, .value = id };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "ble") == 0) {
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 5, .value = 0 };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    if (argc >= 3 && strcmp(argv[1], "set") == 0) {
        const int index = atoi(argv[2]);
        const bool has_rot = board_display_rotation_supported();
#ifdef BEECORD_HAS_PWR_WIDGET
        const int max_idx = has_rot ? 7 : 6; // 7 = W2 诊断与导出（k_debug_map 末位）
#else
        const int max_idx = has_rot ? 6 : 5;
#endif
        if (index < 0 || index > max_idx) {
            printf("设置项越界：0=外观 1=熄屏 2=质量 3=提示音 4=蓝牙模式 5=格式化%s%s\n",
                   has_rot ? " 6=auto-rotate" : "",
#ifdef BEECORD_HAS_PWR_WIDGET
                   has_rot ? " 7=诊断导出" : " 6=诊断导出");
#else
                   "");
#endif
            return 1;
        }
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 3, .value = index };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    if (argc >= 3 && strcmp(argv[1], "scroll") == 0) {
        const int y = atoi(argv[2]);
        if (y < 0 || y > DEVICE_MODEL_MAX_FILES * 72) {
            printf("scroll 偏移越界\n");
            return 1;
        }
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 2, .value = y };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    if (argc >= 3 && strcmp(argv[1], "format") == 0) {
        const bool cancel = strcmp(argv[2], "cancel") == 0;
        const bool confirm = strcmp(argv[2], "confirm") == 0;
        if (!cancel && !confirm) {
            printf("Usage: ui format cancel|confirm\n");
            return 1;
        }
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 4, .value = confirm ? 1 : 0 };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    const bool snap_sd = argc >= 2 && strcmp(argv[1], "snap") == 0;
    const bool snap_usb = argc >= 2 && strcmp(argv[1], "snapusb") == 0;
    if (!snap_sd && !snap_usb) {
        printf("Usage:\n  ui snap   截当前屏幕存 /sdcard/snap.bmp（配合 get snap.bmp 导出）\n"
               "  ui snapusb  Base64 BMP console output\n"
               "  ui page home|list|widgets|med|sync|settings|about|appearance|hanoi|metronome|rec|pwr|pwr-review|pwr-test|pwr-export  调试跳页\n"
               "  ui format cancel|confirm\n"
               "  ui ble    触发同步页蓝牙开关事件\n"
               "  ui theme 1|2  switch porcelain/graphite theme\n"
               "  ui touch  打印触摸控制器原始触点（摸屏时连发观察）\n"
               "  ui tstat [reset]  touch hold and render window stats\n"
               "  ui tprobe [ms]   touch I2C read probe and stats (default 4000ms)\n"
               "  ui scroll <y>  列表滚动到 Y 坐标（虚拟列表验收）\n"
               "  ui set <0-6>  触发设置行点击（0外观/1熄屏/2质量/3提示音/4蓝牙/5格式化，6auto-rotate）\n");
        return 1;
    }
    if (!ui_is_ready()) {
        printf("UI 未初始化\n");
        return 1;
    }
    esp_err_t ret = snap_usb ? ui_snapshot_console_request_async()
                             : ui_snapshot_request_async();
    if (ret == ESP_OK) {
        ret = ui_snapshot_wait_done(snap_usb ? 60000 : 15000);
    }
    if (ret == ESP_OK && snap_usb) {
        ret = ui_snapshot_console_emit();
    }
    if (ret != ESP_OK) {
        printf("snap 失败: %s\n", esp_err_to_name(ret));
        return 1;
    }
    return 0;
}

#ifdef BEECORD_HAS_METRONOME
// W5 串口控制与诊断（全 ASCII 帮助文本；仅本机工具功能，不触及录音文件/BLE/协议）。
static void print_metro_status(void)
{
    const metronome_model_t m = metronome_app_model();
    beep_play_diag_t d;
    beep_play_get_diag(&d);
    uint64_t bells = 0, clicks = 0;
    metronome_app_seq_counts(&bells, &clicks);
    printf("metro status state=%u bpm=%u bar=%u accent=%u vol=%u reason=%u audio_err=%u "
           "rec_busy=%d beep_en=%d screen_off=%d hold=%u beep_busy=%d stream_act=%lu "
           "create_calls=%lu open_calls=%lu open_fail=%lu play_err=%lu bells=%llu clicks=%llu written=%lu hwm=%lu\n",
           (unsigned)m.state, (unsigned)m.bpm, (unsigned)m.beats_per_bar,
           (unsigned)m.accent_first, (unsigned)m.vol, (unsigned)m.stop_reason,
           (unsigned)m.audio_error, metronome_app_rec_busy() ? 1 : 0,
           beep_is_enabled() ? 1 : 0, screen_pwr_is_off() ? 1 : 0,
           (unsigned)screen_pwr_get_keep_awake_holds(),
           beep_is_busy() ? 1 : 0,
           (unsigned long)beep_play_stream_get_active_count(),
           (unsigned long)d.create_calls, (unsigned long)d.open_calls,
           (unsigned long)d.open_failures, (unsigned long)d.play_errors,
           (unsigned long long)bells, (unsigned long long)clicks,
           (unsigned long)beep_play_stream_get_samples_written(),
           (unsigned long)beep_play_stream_stack_hwm_bytes());
}

static int cmd_metro(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        print_metro_status();
        return 0;
    }
    if (strcmp(argv[1], "start") == 0) {
        // 调试路径跳页与启动分离：metro start 在当前页启动；若需驻留详情页请先 ui page metronome。
        const metronome_start_result_t r = metronome_app_start();
        printf("metro start result=%d\n", (int)r);
        print_metro_status();
        return r == METRONOME_START_OK ? 0 : 1;
    }
    if (strcmp(argv[1], "stop") == 0) {
        metronome_app_stop(METRONOME_STOP_USER);
#ifdef ESP_PLATFORM
        (void)beep_play_stream_stop_sync((int)METRONOME_STOP_USER, 300u);
#endif
        printf("metro stop ok\n");
        print_metro_status();
        return 0;
    }
    if (strcmp(argv[1], "bpm") == 0 && argc >= 3) {
        (void)metronome_app_set_bpm(atoi(argv[2]));
        print_metro_status();
        return 0;
    }
    if (strcmp(argv[1], "meter") == 0 && argc >= 3) {
        const int v = atoi(argv[2]);
        if (!metronome_app_set_meter_button((uint8_t)v)) {
            printf("meter must be 0|2|3|4|6\n");
            return 1;
        }
        print_metro_status();
        return 0;
    }
    if (strcmp(argv[1], "vol") == 0) {
        metronome_app_cycle_vol();
        print_metro_status();
        return 0;
    }
    if (strcmp(argv[1], "page") == 0) {
        if (!ui_is_ready()) {
            printf("UI not ready\n");
            return 1;
        }
        board_display_lock(0);
        desk_shell_navigate(DESK_PAGE_METRONOME);
        board_display_unlock();
        printf("page metronome\n");
        return 0;
    }
    printf("Usage: metro start|stop|status|page|bpm <40-208>|meter <0|2|3|4|6>|vol\n");
    return 1;
}
#endif

esp_err_t desk_console_register(void)
{
    const esp_console_cmd_t screen_cmd = {
        .command = "screen",
        .help = "熄屏/亮屏（调试路径）",
        .hint = "off|on",
        .func = &cmd_screen,
    };
    const esp_console_cmd_t ui_cmd = {
        .command = "ui",
        .help = "UI 调试（截图/跳页/触摸原始值）",
        .hint = "snap|page|touch",
        .func = &cmd_ui,
    };
    const esp_console_cmd_t beep_cmd = {
        .command = "beep",
        .help = "试听提示音（0-6 事件 / t <freq> <dur> <vol> 自定义单音）",
        .hint = "<0-6>|t <freq> <dur> <vol>",
        .func = &cmd_beep,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&screen_cmd), TAG,
                        "register screen failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&ui_cmd), TAG, "register ui failed");
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&beep_cmd), TAG, "register beep failed");
#ifdef BEECORD_HAS_METRONOME
    const esp_console_cmd_t metro_cmd = {
        .command = "metro",
        .help = "Metronome control (start/stop/status/bpm/meter/vol/page)",
        .hint = "start|stop|status|page|bpm <N>|meter <0|2|3|4|6>|vol",
        .func = &cmd_metro,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&metro_cmd), TAG,
                        "register metro failed");
#endif
    return ESP_OK;
}
