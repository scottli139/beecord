// Beecord 2.16 桌面 UI 的 REPL 命令实现（desk_console.c）。
// 与手表 ui_console 对齐：screen/beep/ui snap；导航调试改为 `ui page`（无 tileview）。
#include "desk_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_console.h"
#include "esp_err.h"

#include "board.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "device_model.h"
#include "screen_pwr.h"
#include "sys/beep_play.h"
#include "ui_snapshot.h"
#include "ui_task.h"

static const char *TAG = "desk_console";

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
        } else if (strcmp(argv[2], "rec") == 0) {
            desk_rec_show(true);
        } else {
            printf("page 须为 home|list|widgets|med|sync|settings|about|appearance|hanoi|rec\n");
            board_display_unlock();
            return 1;
        }
        board_display_unlock();
        printf("page %s\n", argv[2]);
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "ble") == 0) {
        const ui_msg_t msg = { .src = UI_MSG_SRC_DEBUG, .code = 5, .value = 0 };
        return ui_msg_post(&msg) == ESP_OK ? 0 : 1;
    }
    if (argc >= 3 && strcmp(argv[1], "set") == 0) {
        const int index = atoi(argv[2]);
        if (index < 0 || index > 5) {
            printf("设置项越界：0=外观 1=熄屏 2=质量 3=提示音 4=蓝牙模式 5=格式化\n");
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
               "  ui page home|list|widgets|med|sync|settings|about|appearance|hanoi|rec  调试跳页\n"
               "  ui format cancel|confirm\n"
               "  ui ble    触发同步页蓝牙开关事件\n"
               "  ui touch  打印触摸控制器原始触点（摸屏时连发观察）\n"
               "  ui scroll <y>  列表滚动到 Y 坐标（虚拟列表验收）\n"
               "  ui set <0-5>  触发设置行点击（0外观/1熄屏/2质量/3提示音/4蓝牙/5格式化）\n");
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
    return ESP_OK;
}
