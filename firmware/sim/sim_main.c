// Beecord 2.16 桌面宿主仿真入口（sim_main.c）。
// 两种模式：
//   交互：./ui_sim [--scene NAME]     480×480 SDL 窗口 + 鼠标触摸 + 键盘语义键
//   无头：./ui_sim --scene NAME --shot OUT.bmp [--frames-ms N]
//         虚拟时钟驱动真实 LVGL 渲染，导出 480×480 RGB565 帧缓冲 BMP
// 运行真实固件 C 页面（ui/desktop/）与真实字体；状态由 sim_backend 假后端注入。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "device_model.h"
#include "desk_metrics.h"
#include "lvgl.h"
#include "sim_backend.h"
#include "sim_display.h"
#include "sim_keys.h"
#include "sim_scene.h"
#include "sys/keyd.h"
#include "ui_task.h"

static uint32_t s_virtual_tick;
static uint32_t virtual_tick_cb(void)
{
    return s_virtual_tick;
}

// ---------- 操作驱动（--act ms:code:value，经 UI_MSG_SRC_DEBUG 真实消息泵路径） ----------
// code 3=设置行点击（desk_settings_debug_click） 4=格式化确认/取消（desk_overlay_debug_format）
// 用于操作流回归：真实设置行点击 → 手动确认 → 确认按钮 → 假后端完成 → 断言模型与确认层。
#define SIM_ACT_MAX 8
typedef struct {
    uint32_t at_ms;
    int32_t code;
    int32_t value;
    bool fired;
} sim_act_t;
static sim_act_t s_acts[SIM_ACT_MAX];
static uint32_t s_act_count;

static bool add_act(const char *spec)
{
    if (s_act_count >= SIM_ACT_MAX) {
        return false;
    }
    sim_act_t *a = &s_acts[s_act_count];
    char *end = NULL;
    a->at_ms = (uint32_t)strtoul(spec, &end, 10);
    if (end == spec || *end != ':') {
        return false;
    }
    a->code = (int32_t)strtol(end + 1, &end, 10);
    if (*end != ':') {
        return false;
    }
    a->value = (int32_t)strtol(end + 1, &end, 10);
    if (*end != '\0') {
        return false;
    }
    a->fired = false;
    s_act_count++;
    return true;
}

static void fire_acts(uint32_t now_ms)
{
    for (uint32_t i = 0; i < s_act_count; i++) {
        sim_act_t *a = &s_acts[i];
        if (!a->fired && a->at_ms <= now_ms) {
            a->fired = true;
            const ui_msg_t msg = {
                .src = UI_MSG_SRC_DEBUG,
                .code = a->code,
                .value = a->value,
            };
            (void)ui_msg_post(&msg);
            fprintf(stderr, "[sim] act t=%ums debug code=%ld value=%ld\n", a->at_ms,
                    (long)a->code, (long)a->value);
        }
    }
}

// ---------- 确认层可观测性（LVGL 公开 API 读 layer_top，不改产品接口） ----------
// 全屏且有内容的可见 layer_top 子对象 = 系统浮层（对话框/关机层）；
// 纯黑熄屏层无子对象、toast 非全屏，均不计入。
static bool overlay_showing(void)
{
    lv_obj_t *top = lv_layer_top();
    const uint32_t n = lv_obj_get_child_count(top);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(top, i);
        if (lv_obj_is_hidden(c)) {
            continue;
        }
        if (lv_obj_get_width(c) == DESK_SCREEN_W && lv_obj_get_height(c) == DESK_SCREEN_H &&
            lv_obj_get_child_count(c) > 0u) {
            return true;
        }
    }
    return false;
}

// --key 无头按键注入：场景装配后经 UI_MSG_SRC_KEY 投递语义键（与 keyd 实机事件
// 同一入口），用于端到端验证按键流程（如 KEY3 单击开录走真实 ui_rec 控制任务）。
static bool parse_key(const char *name, keyd_key_id_t *key, keyd_event_t *ev)
{
    if (strcmp(name, "key3-click") == 0) {
        *key = KEYD_KEY_KEY3;
        *ev = KEYD_EVENT_CLICK;
    } else if (strcmp(name, "key3-double") == 0) {
        *key = KEYD_KEY_KEY3;
        *ev = KEYD_EVENT_DOUBLE_CLICK;
    } else if (strcmp(name, "key3-long") == 0) {
        *key = KEYD_KEY_KEY3;
        *ev = KEYD_EVENT_LONG_PRESS_1_5S;
    } else if (strcmp(name, "pwr-click") == 0) {
        *key = KEYD_KEY_PWR;
        *ev = KEYD_EVENT_CLICK;
    } else if (strcmp(name, "pwr-double") == 0) {
        *key = KEYD_KEY_PWR;
        *ev = KEYD_EVENT_DOUBLE_CLICK;
    } else if (strcmp(name, "pwr-long") == 0) {
        *key = KEYD_KEY_PWR;
        *ev = KEYD_EVENT_LONG_PRESS_4_5S;
    } else if (strcmp(name, "boot-click") == 0) {
        *key = KEYD_KEY_BOOT;
        *ev = KEYD_EVENT_CLICK;
    } else {
        return false;
    }
    return true;
}

static void usage(const char *argv0)
{
    printf("用法:\n"
           "  %s [--scene NAME]                 交互模式（SDL 窗口）\n"
           "  %s --scene NAME --shot OUT.bmp [--frames-ms N]  无头截图\n"
           "  %s --list-scenes                  列出全部场景\n"
           "无头操作流回归:\n"
           "  --act ms:code:value   定时投递 UI_MSG_SRC_DEBUG（3=设置行点击 4=格式化确认/取消）\n"
           "  --format-fail         假后端下一次格式化以失败完成\n"
           "  --format-instant      格式化即时完成（FORMATTING 与终态同泵周期）\n"
           "  --expect-storage S    断言存储态（mounted/format_failed/candidate/unavailable/formatting）\n"
           "  --expect-files N      断言模型文件条数\n"
           "  --expect-overlay O    断言确认层（open|closed，经 layer_top 可观测）\n"
           "交互键: 1/2/3=录音键 单击/双击/长按  4/5/6=PWR 单击/双击/长按  7=BOOT\n"
           "        c=Mac 连接/断开  s=Mac 发起同步  [ / ]=切换场景  r=重载场景\n",
           argv0, argv0, argv0);
}

int main(int argc, char **argv)
{
    const char *scene_name = "home";
    const char *shot_path = NULL;
    const char *key_name = NULL;
    const char *expect_storage = NULL;
    long expect_files = -1;
    int expect_overlay = -1; // 0=closed 1=open
    uint32_t frames_ms = 0; // 0 = 用场景默认
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--scene") == 0 && i + 1 < argc) {
            scene_name = argv[++i];
        } else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) {
            shot_path = argv[++i];
        } else if (strcmp(argv[i], "--frames-ms") == 0 && i + 1 < argc) {
            frames_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--key") == 0 && i + 1 < argc) {
            key_name = argv[++i];
        } else if (strcmp(argv[i], "--act") == 0 && i + 1 < argc) {
            if (!add_act(argv[++i])) {
                fprintf(stderr, "--act 格式错误（应 ms:code:value）: %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--format-fail") == 0) {
            sim_backend_set_format_fail(true);
        } else if (strcmp(argv[i], "--format-instant") == 0) {
            sim_backend_set_format_instant(true);
        } else if (strcmp(argv[i], "--expect-storage") == 0 && i + 1 < argc) {
            expect_storage = argv[++i];
        } else if (strcmp(argv[i], "--expect-files") == 0 && i + 1 < argc) {
            expect_files = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-overlay") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "open") == 0) {
                expect_overlay = 1;
            } else if (strcmp(v, "closed") == 0) {
                expect_overlay = 0;
            } else {
                fprintf(stderr, "--expect-overlay 应 open|closed\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--list-scenes") == 0) {
            for (uint32_t k = 0; k < sim_scene_count(); k++) {
                printf("%-24s run=%ums\n", sim_scene_at(k)->name, sim_scene_at(k)->run_ms);
            }
            return 0;
        } else if (strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "未知参数: %s\n", argv[i]);
            usage(argv[0]);
            return 2;
        }
    }

    const sim_scene_t *scene = sim_scene_find(scene_name);
    if (scene == NULL) {
        fprintf(stderr, "未知场景: %s（--list-scenes 查看全部）\n", scene_name);
        return 2;
    }
    const bool headless = shot_path != NULL;
    if (headless && frames_ms == 0) {
        frames_ms = scene->run_ms;
    }

    lv_init();
    if (headless) {
        lv_tick_set_cb(virtual_tick_cb);
        if (sim_display_create_headless() == NULL) {
            fprintf(stderr, "无头显示创建失败\n");
            return 1;
        }
    } else {
        if (sim_display_create_sdl() == NULL) {
            fprintf(stderr, "SDL 窗口创建失败\n");
            return 1;
        }
    }

    device_model_init();
    sim_backend_set_frozen(headless);
    sim_backend_init();

    const esp_err_t ui_ret = ui_init();
    if (ui_ret != ESP_OK) {
        fprintf(stderr, "ui_init 失败: %s\n", esp_err_to_name(ui_ret));
        return 1;
    }

    if (!headless) {
        sim_keys_init(sim_display_keyboard_indev());
        printf("[sim] 交互模式：鼠标=触摸；按 --help 查看键盘映射\n");
    }

    // 场景进入（无头：虚拟时钟逐 50ms 推进，定时器/动画确定性渲染）
    sim_scene_apply(scene);
    if (key_name != NULL) {
        keyd_key_id_t key;
        keyd_event_t ev;
        if (!parse_key(key_name, &key, &ev)) {
            fprintf(stderr, "未知按键: %s（key3-click/double/long、pwr-click/double/long、boot-click）\n",
                    key_name);
            return 2;
        }
        const ui_msg_t msg = { .src = UI_MSG_SRC_KEY, .code = (int32_t)key, .value = (int32_t)ev };
        (void)ui_msg_post(&msg);
    }
    if (headless) {
        for (uint32_t t = 0; t < frames_ms; t += 50u) {
            s_virtual_tick = t;
            fire_acts(t);
            lv_timer_handler();
            // 真实控制线程（ui_rec pthread）需要真实时间片参与调度：
            // 纯虚拟时钟全速跑会在按键流程（--key）完成前结束循环
            usleep(200);
        }
        s_virtual_tick = frames_ms;
        fire_acts(frames_ms);
        lv_timer_handler();
        usleep(2000); // 收尾：让控制线程事件转发与末帧渲染落定
        lv_timer_handler();
        if (sim_display_dump_bmp(shot_path) != 0) {
            return 1;
        }
        printf("[sim] scene=%s frames=%ums -> %s\n", scene->name, frames_ms, shot_path);

        // 操作流期望断言（设备模型公开快照 + layer_top 可观测确认层）
        if (expect_storage != NULL || expect_files >= 0 || expect_overlay >= 0) {
            device_snapshot_t snap;
            device_model_snapshot(&snap);
            const bool overlay = overlay_showing();
            printf("[sim] state: storage=%d files=%u overlay=%s\n",
                   (int)snap.storage_state, (unsigned)snap.file_count,
                   overlay ? "open" : "closed");
            int fails = 0;
            if (expect_storage != NULL) {
                int want = -1;
                if (strcmp(expect_storage, "mounted") == 0) {
                    want = DEVICE_STORAGE_MOUNTED;
                } else if (strcmp(expect_storage, "format_failed") == 0) {
                    want = DEVICE_STORAGE_FORMAT_FAILED;
                } else if (strcmp(expect_storage, "candidate") == 0) {
                    want = DEVICE_STORAGE_FORMAT_CANDIDATE;
                } else if (strcmp(expect_storage, "unavailable") == 0) {
                    want = DEVICE_STORAGE_UNAVAILABLE;
                } else if (strcmp(expect_storage, "formatting") == 0) {
                    want = DEVICE_STORAGE_FORMATTING;
                }
                if (want < 0) {
                    fprintf(stderr, "未知 --expect-storage: %s\n", expect_storage);
                    return 2;
                }
                if ((int)snap.storage_state != want) {
                    fprintf(stderr, "EXPECT FAIL: storage=%d want %s(%d)\n",
                            (int)snap.storage_state, expect_storage, want);
                    fails++;
                }
            }
            if (expect_files >= 0 && (long)snap.file_count != expect_files) {
                fprintf(stderr, "EXPECT FAIL: files=%u want %ld\n",
                        (unsigned)snap.file_count, expect_files);
                fails++;
            }
            if (expect_overlay >= 0 && (int)overlay != expect_overlay) {
                fprintf(stderr, "EXPECT FAIL: overlay=%s want %s\n",
                        overlay ? "open" : "closed",
                        expect_overlay ? "open" : "closed");
                fails++;
            }
            if (fails > 0) {
                return 1;
            }
            printf("[sim] expectations PASS\n");
        }
        return 0;
    }

    // 交互主循环（SDL 事件由 LVGL SDL 驱动 5ms 定时器泵）
    for (;;) {
        lv_timer_handler();
        usleep(5000);
    }
    return 0;
}
