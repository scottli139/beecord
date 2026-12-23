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

#include "board.h"
#include "board_config.h"
#include "device_model.h"
#include "lvgl.h"
#include "sim_backend.h"
#include "sim_display.h"
#include "sim_keys.h"
#include "sim_pointer.h"
#include "sim_scene.h"
#include "sys/keyd.h"
#include "ui_task.h"
#ifdef BEECORD_HAS_MED
#include "desk_home.h"
#include "desk_icons.h"
#include "desk_med.h"
#include "desk_widgets.h"
#include "desk_rec.h"
#include "desk_shell.h"
#include "desk_theme.h"
#include "med_model.h"
#endif

#ifdef BEECORD_HAS_MED
// LVGL 内部同源函数（lv_indev.c 导出但未进公共头）：返回指定屏幕坐标下最上层可点击对象。
lv_obj_t *lv_indev_search_obj(lv_obj_t *obj, lv_point_t *point);

static uint32_t object_tree_count(lv_obj_t *obj)
{
    if (obj == NULL) {
        return 0;
    }
    uint32_t count = 1;
    const uint32_t children = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < children; i++) {
        count += object_tree_count(lv_obj_get_child(obj, i));
    }
    return count;
}

static uint32_t object_tree_count_all(void)
{
    return object_tree_count(lv_scr_act()) + object_tree_count(lv_layer_top()) +
           object_tree_count(lv_layer_sys());
}
#endif

static uint32_t s_virtual_tick;
static uint32_t virtual_tick_cb(void)
{
    return s_virtual_tick;
}

// ---------- 操作驱动（--act ms:code:value，经 UI_MSG_SRC_DEBUG 真实消息泵路径） ----------
// code 2=列表滚动 3=设置行点击 4=格式化确认/取消。
// 用于操作流回归：真实设置/列表事件 → 假后端状态变化 → 断言模型与页面。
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

static bool s_add_file_pending;
static uint32_t s_add_file_at;

static void fire_file_add(uint32_t now_ms)
{
    if (!s_add_file_pending || s_add_file_at > now_ms) {
        return;
    }
    s_add_file_pending = false;
    sim_backend_add_file("REC_20261210_225554_REGRESSION.OGG", 12345, 5000, false);
    sim_backend_commit();
    fprintf(stderr, "[sim] add file t=%ums\n", s_add_file_at);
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
        if (lv_obj_get_width(c) == BOARD_LCD_H_RES && lv_obj_get_height(c) == BOARD_LCD_V_RES &&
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
    } else if (strcmp(name, "boot-double") == 0) {
        *key = KEYD_KEY_BOOT;
        *ev = KEYD_EVENT_DOUBLE_CLICK;
    } else if (strcmp(name, "boot-long") == 0) {
        *key = KEYD_KEY_BOOT;
        *ev = KEYD_EVENT_LONG_PRESS_1_5S;
    } else {
        return false;
    }
    return true;
}

// ---------- 脚本化指针（--ptr，仅无头；经真实 LVGL indev 事件路径） ----------
// 格式：down@ms:目标  move@ms:x,y  up@ms  tap@ms:目标；目标 = pause|mark|stop
//（符号操作，仅手表形态，坐标生效时从实时布局解析）或 x,y（屏幕像素）。按时间顺序给出。
static bool parse_ptr_target(const char *s, int32_t *x, int32_t *y, int8_t *op)
{
    if (strcmp(s, "pause") == 0) {
        *op = 0;
        return true;
    }
    if (strcmp(s, "mark") == 0) {
        *op = 1;
        return true;
    }
    if (strcmp(s, "stop") == 0) {
        *op = 2;
        return true;
    }
    char *end = NULL;
    const long px = strtol(s, &end, 10);
    if (end == s || *end != ',') {
        return false;
    }
    const long py = strtol(end + 1, &end, 10);
    if (*end != '\0') {
        return false;
    }
    *x = (int32_t)px;
    *y = (int32_t)py;
    *op = -1;
    return true;
}

static bool add_ptr(const char *spec)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", spec);
    char *at = strchr(buf, '@');
    if (at == NULL) {
        return false;
    }
    *at = '\0';
    const char *verb = buf;
    char *rest = at + 1;
    char *end = NULL;
    const uint32_t ms = (uint32_t)strtoul(rest, &end, 10);
    if (end == rest) {
        return false;
    }
    if (strcmp(verb, "up") == 0) {
        if (*end != '\0') {
            return false;
        }
        sim_pointer_up(ms);
        return true;
    }
    if (strcmp(verb, "down") != 0 && strcmp(verb, "move") != 0 && strcmp(verb, "tap") != 0) {
        return false;
    }
    if (*end != ':') {
        return false;
    }
    int32_t x = 0;
    int32_t y = 0;
    int8_t op = -1;
    if (!parse_ptr_target(end + 1, &x, &y, &op)) {
        return false;
    }
    if (strcmp(verb, "move") == 0) {
        if (op >= 0) {
            return false;
        }
        sim_pointer_move(ms, x, y);
        return true;
    }
    if (strcmp(verb, "down") == 0) {
        if (op >= 0) {
            return sim_pointer_down_op(ms, (uint8_t)op);
        }
        sim_pointer_down(ms, x, y);
        return true;
    }
    if (op >= 0) {
        return sim_pointer_tap_op(ms, (uint8_t)op);
    }
    sim_pointer_tap(ms, x, y);
    return true;
}

static void usage(const char *argv0)
{
    printf("用法:\n"
           "  %s [--scene NAME]                 交互模式（SDL 窗口）\n"
           "  %s --scene NAME --shot OUT.bmp [--frames-ms N]  无头截图\n"
           "  %s --list-scenes                  列出全部场景\n"
           "无头操作流回归:\n"
           "  --theme T             初始主题（classic|porcelain|graphite，仅桌面）\n"
           "  --saved-theme T       启动前预置持久化主题（porcelain|graphite，仅桌面）\n"
           "  --theme-save-fail     主题写入 NVS 注入失败（仅桌面）\n"
           "  --expect-saved-theme T  断言持久化主题（porcelain|graphite，仅桌面）\n"
           "  --theme-cycles N      截图前连续切换 N 次并恢复初始主题（仅桌面）\n"
           "  --expect-theme T      断言最终有效主题（仅桌面）\n"
           "  --act ms:code:value   定时投递 UI_MSG_SRC_DEBUG（2=列表滚动 3=设置 4=格式化 7=换肤）\n"
           "  --add-file-at ms      定时新增录音文件并发布模型（列表刷新回归）\n"
           "  --ptr down@ms:目标    脚本化指针按下（目标=pause|mark|stop 或 x,y；仅手表形态符号操作）\n"
           "  --ptr move@ms:x,y     脚本化指针保持按下并移动\n"
           "  --ptr up@ms           脚本化指针松开\n"
           "  --ptr tap@ms:目标     脚本化指针单击（按下 100ms 后松开）\n"
           "  --format-fail         假后端下一次格式化以失败完成\n"
           "  --format-instant      格式化即时完成（FORMATTING 与终态同泵周期）\n"
           "  --expect-storage S    断言存储态（mounted/format_failed/candidate/unavailable/formatting）\n"
           "  --expect-files N      断言模型文件条数\n"
           "  --expect-overlay O    断言确认层（open|closed，经 layer_top 可观测）\n"
           "  --expect-rec S        断言录音态（idle|recording|paused，假后端）\n"
           "  --expect-marks N      断言录音标记数（假后端）\n"
#ifdef BEECORD_HAS_MED
           "  --expect-med-overlay O  断言用药提醒层（open|closed）\n"
           "  --expect-med-unsaved N  断言用药未落盘条数\n"
           "  --expect-med-sync N     断言待同步条数\n"
           "  --expect-med-agg S:A    断言时段 S 聚合（taken/skipped/missed/missed_mixed/partial/pending/snoozed/upcoming/none）\n"
           "  --expect-med-page P     断言当前页（home/list/widgets/med/sync/settings/about/appearance/rec）\n"
           "  --expect-widget-cards N 断言小组件当前卡片数\n"
           "  --expect-wlist-peek PX  断言滚动列表未滚时第 3 卡露出高度 PX（容差 ±3px，且页脚内收）\n"
           "  --expect-icons-pool-ok  断言线性图标缓冲池溢出计数为 0（并打印池占用数）\n"
           "  --expect-home-meter M  断言主页电平状态（hidden|flat|active）\n"
           "  --expect-home-title S  断言主页录音卡标题包含子串 S\n"
           "  --expect-home-btn-bg RRGGBB 断言录音卡当前状态实际解析背景色（十六进制 RGB）\n"
           "  --expect-home-recent H 断言最近行显隐（visible|hidden）\n"
           "  --expect-home-grid     断言主按钮圆角内 9x9 命中网格零死区且装饰不吞点击\n"
#endif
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
    const char *expect_rec = NULL;
    long expect_files = -1;
    long expect_marks = -1;
    int expect_overlay = -1; // 0=closed 1=open
#ifdef BEECORD_HAS_MED
    desk_theme_id_t initial_theme = DESK_THEME_PORCELAIN;
    bool theme_given = false;
    desk_theme_id_t saved_theme = DESK_THEME_PORCELAIN;
    bool saved_theme_given = false;
    bool theme_save_fail = false;
    const char *expect_theme = NULL;
    const char *expect_saved_theme = NULL;
    uint32_t theme_cycles = 0;
    int expect_med_overlay = -1;
    long expect_med_unsaved = -1;
    long expect_med_sync = -1;
    int expect_med_agg_slot = -1;
    const char *expect_med_agg = NULL;
    const char *expect_med_page = NULL;
    long expect_widget_cards = -1;
    long expect_wlist_peek = -1;
    bool expect_icons_pool_ok = false;
    const char *expect_home_meter = NULL;
    const char *expect_home_title = NULL;
    const char *expect_home_btn_bg = NULL;
    const char *expect_home_recent = NULL;
    bool expect_home_grid = false;
#endif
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
        } else if (strcmp(argv[i], "--ptr") == 0 && i + 1 < argc) {
            if (!add_ptr(argv[++i])) {
                fprintf(stderr, "--ptr 格式错误（应 down@ms:目标|move@ms:x,y|up@ms|tap@ms:目标）: %s\n",
                        argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--add-file-at") == 0 && i + 1 < argc) {
            s_add_file_at = (uint32_t)strtoul(argv[++i], NULL, 10);
            s_add_file_pending = true;
        } else if (strcmp(argv[i], "--format-fail") == 0) {
            sim_backend_set_format_fail(true);
        } else if (strcmp(argv[i], "--format-instant") == 0) {
            sim_backend_set_format_instant(true);
        } else if (strcmp(argv[i], "--expect-storage") == 0 && i + 1 < argc) {
            expect_storage = argv[++i];
        } else if (strcmp(argv[i], "--expect-files") == 0 && i + 1 < argc) {
            expect_files = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-marks") == 0 && i + 1 < argc) {
            expect_marks = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-rec") == 0 && i + 1 < argc) {
            expect_rec = argv[++i];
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
#ifdef BEECORD_HAS_MED
        } else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) {
            if (!desk_theme_from_name(argv[++i], &initial_theme)) {
                fprintf(stderr, "--theme 应 classic|porcelain|graphite\n");
                return 2;
            }
            theme_given = true;
        } else if (strcmp(argv[i], "--saved-theme") == 0 && i + 1 < argc) {
            if (!desk_theme_from_name(argv[++i], &saved_theme) ||
                (saved_theme != DESK_THEME_PORCELAIN && saved_theme != DESK_THEME_GRAPHITE)) {
                fprintf(stderr, "--saved-theme 应 porcelain|graphite\n");
                return 2;
            }
            saved_theme_given = true;
        } else if (strcmp(argv[i], "--theme-save-fail") == 0) {
            theme_save_fail = true;
        } else if (strcmp(argv[i], "--theme-cycles") == 0 && i + 1 < argc) {
            theme_cycles = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-theme") == 0 && i + 1 < argc) {
            expect_theme = argv[++i];
        } else if (strcmp(argv[i], "--expect-saved-theme") == 0 && i + 1 < argc) {
            expect_saved_theme = argv[++i];
        } else if (strcmp(argv[i], "--expect-med-overlay") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "open") == 0) {
                expect_med_overlay = 1;
            } else if (strcmp(v, "closed") == 0) {
                expect_med_overlay = 0;
            } else {
                fprintf(stderr, "--expect-med-overlay 应 open|closed\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--expect-med-unsaved") == 0 && i + 1 < argc) {
            expect_med_unsaved = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-med-sync") == 0 && i + 1 < argc) {
            expect_med_sync = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-med-agg") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            const char *colon = strchr(v, ':');
            if (colon == NULL) {
                fprintf(stderr, "--expect-med-agg 应 SLOT:AGG\n");
                return 2;
            }
            expect_med_agg_slot = atoi(v);
            expect_med_agg = colon + 1;
        } else if (strcmp(argv[i], "--expect-med-page") == 0 && i + 1 < argc) {
            expect_med_page = argv[++i];
        } else if (strcmp(argv[i], "--expect-widget-cards") == 0 && i + 1 < argc) {
            expect_widget_cards = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-wlist-peek") == 0 && i + 1 < argc) {
            expect_wlist_peek = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--expect-icons-pool-ok") == 0) {
            expect_icons_pool_ok = true;
        } else if (strcmp(argv[i], "--expect-home-meter") == 0 && i + 1 < argc) {
            expect_home_meter = argv[++i];
        } else if (strcmp(argv[i], "--expect-home-title") == 0 && i + 1 < argc) {
            expect_home_title = argv[++i];
        } else if (strcmp(argv[i], "--expect-home-btn-bg") == 0 && i + 1 < argc) {
            expect_home_btn_bg = argv[++i];
        } else if (strcmp(argv[i], "--expect-home-recent") == 0 && i + 1 < argc) {
            expect_home_recent = argv[++i];
        } else if (strcmp(argv[i], "--expect-home-grid") == 0) {
            expect_home_grid = true;
#endif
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
        sim_pointer_init(sim_display_get()); // 脚本化指针（无 --ptr 时恒松开，无副作用）
    } else {
        if (sim_display_create_sdl() == NULL) {
            fprintf(stderr, "SDL 窗口创建失败\n");
            return 1;
        }
    }

    device_model_init();
    sim_backend_set_frozen(headless);
    sim_backend_init();
#ifdef BEECORD_HAS_MED
    if (saved_theme_given) {
        sim_backend_seed_saved_theme((uint8_t)saved_theme);
    }
    desk_theme_load_saved(); // 镜像实机启动：从持久化设置加载主题（缺省暖瓷）
    if (theme_given) {
        (void)desk_theme_set(initial_theme); // --theme 仅调试覆盖运行态，不写持久化
    } else {
        initial_theme = desk_theme_current();
    }
    if (theme_save_fail) {
        sim_backend_set_theme_save_fail(true);
    }
#endif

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
#ifdef BEECORD_HAS_MED
    if (theme_cycles > 0u) {
        const uint32_t objects_before = object_tree_count_all();
        const desk_theme_id_t other = initial_theme == DESK_THEME_PORCELAIN
                                          ? DESK_THEME_GRAPHITE
                                          : DESK_THEME_PORCELAIN;
        for (uint32_t i = 0; i < theme_cycles; i++) {
            (void)desk_theme_set((i & 1u) ? initial_theme : other);
            s_virtual_tick += 50u;
            board_display_lock(0);
            lv_timer_handler();
            board_display_unlock();
            usleep(200);
        }
        (void)desk_theme_set(initial_theme);
        board_display_lock(0);
        lv_timer_handler();
        board_display_unlock();
        const uint32_t objects_after = object_tree_count_all();
        fprintf(stderr, "[sim] theme cycles=%u restored=%s objects=%u/%u\n",
                (unsigned)theme_cycles, desk_theme_name(desk_theme_current()),
                (unsigned)objects_after, (unsigned)objects_before);
        if (objects_after != objects_before) {
            fprintf(stderr, "EXPECT FAIL: LVGL object count changed %u -> %u\n",
                    (unsigned)objects_before, (unsigned)objects_after);
            return 1;
        }
        if (desk_icons_pool_overflow_count() != 0u) {
            fprintf(stderr, "EXPECT FAIL: icons pool overflow after theme cycles=%lu\n",
                    (unsigned long)desk_icons_pool_overflow_count());
            return 1;
        }
    }
#endif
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
            fire_file_add(t);
            sim_pointer_apply(t);
            // 渲染泵持锁：与实机 LVGL 任务同一互斥语义——ui_rec 控制线程的
            // toast/事件转发（ui_toast_show 等 LVGL 调用）经 board 锁串行化
            board_display_lock(0);
            lv_timer_handler();
            board_display_unlock();
            // 真实控制线程（ui_rec pthread）需要真实时间片参与调度：
            // 纯虚拟时钟全速跑会在按键流程（--key）完成前结束循环
            usleep(200);
        }
        s_virtual_tick = frames_ms;
        fire_acts(frames_ms);
        fire_file_add(frames_ms);
        sim_pointer_apply(frames_ms);
        board_display_lock(0);
        lv_timer_handler();
        board_display_unlock();
        usleep(2000); // 收尾：让控制线程事件转发与末帧渲染落定
        board_display_lock(0);
        lv_timer_handler();
        board_display_unlock();
        if (sim_display_dump_bmp(shot_path) != 0) {
            return 1;
        }
        printf("[sim] scene=%s frames=%ums -> %s\n", scene->name, frames_ms, shot_path);

        // 操作流期望断言（设备模型公开快照 + layer_top 可观测确认层 + 假后端录音态）
        bool have_expect = expect_storage != NULL || expect_files >= 0 || expect_overlay >= 0 ||
                           expect_rec != NULL || expect_marks >= 0;
#ifdef BEECORD_HAS_MED
        if (expect_theme != NULL || expect_saved_theme != NULL) {
            have_expect = true;
        }
        if (expect_med_overlay >= 0 || expect_med_unsaved >= 0 || expect_med_sync >= 0 ||
            expect_med_agg != NULL || expect_med_page != NULL || expect_widget_cards >= 0 ||
            expect_wlist_peek >= 0 || expect_icons_pool_ok || expect_home_meter != NULL ||
            expect_home_title != NULL || expect_home_btn_bg != NULL ||
            expect_home_recent != NULL || expect_home_grid) {
            have_expect = true;
        }
#endif
        if (have_expect) {
            device_snapshot_t snap;
            device_model_snapshot(&snap);
            const bool overlay = overlay_showing();
            printf("[sim] state: storage=%d files=%u overlay=%s rec=%d marks=%u\n",
                   (int)snap.storage_state, (unsigned)snap.file_count,
                   overlay ? "open" : "closed", (int)sim_backend_rec_state(),
                   (unsigned)sim_backend_rec_mark_count());
            int fails = 0;
#ifdef BEECORD_HAS_MED
            printf("[sim] theme: current=%s effective=%s saved=%s\n",
                   desk_theme_name(desk_theme_current()),
                   desk_theme_name(desk_theme_effective()),
                   desk_theme_name((desk_theme_id_t)sim_backend_saved_theme()));
            if (expect_theme != NULL) {
                desk_theme_id_t want_theme;
                if (!desk_theme_from_name(expect_theme, &want_theme)) {
                    fprintf(stderr, "未知 --expect-theme: %s\n", expect_theme);
                    return 2;
                }
                if (desk_theme_effective() != want_theme) {
                    fprintf(stderr, "EXPECT FAIL: theme=%s want %s\n",
                            desk_theme_name(desk_theme_effective()), expect_theme);
                    fails++;
                }
            }
            if (expect_saved_theme != NULL) {
                desk_theme_id_t want_saved;
                if (!desk_theme_from_name(expect_saved_theme, &want_saved) ||
                    (want_saved != DESK_THEME_PORCELAIN &&
                     want_saved != DESK_THEME_GRAPHITE)) {
                    fprintf(stderr, "--expect-saved-theme 应 porcelain|graphite\n");
                    return 2;
                }
                if (sim_backend_saved_theme() != (uint8_t)want_saved) {
                    fprintf(stderr, "EXPECT FAIL: saved-theme=%s want %s\n",
                            desk_theme_name((desk_theme_id_t)sim_backend_saved_theme()),
                            expect_saved_theme);
                    fails++;
                }
            }
            med_snapshot_t ms;
            device_model_med_snapshot(&ms);
            if (expect_med_overlay >= 0) {
                const bool mov = desk_med_overlay_is_visible();
                if ((int)mov != expect_med_overlay) {
                    fprintf(stderr, "EXPECT FAIL: med-overlay=%s want %s\n",
                            mov ? "open" : "closed", expect_med_overlay ? "open" : "closed");
                    fails++;
                }
            }
            if (expect_med_unsaved >= 0 && (long)ms.unsaved_count != expect_med_unsaved) {
                fprintf(stderr, "EXPECT FAIL: med-unsaved=%u want %ld\n",
                        (unsigned)ms.unsaved_count, expect_med_unsaved);
                fails++;
            }
            if (expect_med_sync >= 0 && (long)ms.pending_sync_count != expect_med_sync) {
                fprintf(stderr, "EXPECT FAIL: med-sync=%u want %ld\n",
                        (unsigned)ms.pending_sync_count, expect_med_sync);
                fails++;
            }
            if (expect_med_agg != NULL) {
                static const char *const names[] = {
                    "none", "taken", "skipped", "missed", "missed_mixed",
                    "partial", "pending", "snoozed", "upcoming",
                };
                int want = -1;
                for (int k = 0; k < (int)(sizeof(names) / sizeof(names[0])); k++) {
                    if (strcmp(names[k], expect_med_agg) == 0) {
                        want = k;
                    }
                }
                if (want < 0 || expect_med_agg_slot < 0 ||
                    expect_med_agg_slot >= (int)ms.slot_count ||
                    expect_med_agg_slot >= (int)MED_SNAPSHOT_SLOTS) {
                    fprintf(stderr, "EXPECT FAIL: bad med-agg %d:%s\n",
                            expect_med_agg_slot, expect_med_agg);
                    fails++;
                } else if ((int)ms.slots[expect_med_agg_slot].agg != want) {
                    fprintf(stderr, "EXPECT FAIL: med-agg slot %d=%u want %s(%d)\n",
                            expect_med_agg_slot,
                            (unsigned)ms.slots[expect_med_agg_slot].agg,
                            expect_med_agg, want);
                    fails++;
                }
            }
            if (expect_med_page != NULL) {
                const bool rec_page = desk_rec_is_active();
                const desk_page_t cur = desk_shell_current();
                bool page_ok = false;
                if (strcmp(expect_med_page, "rec") == 0) {
                    page_ok = rec_page;
                } else if (!rec_page) {
                    if (strcmp(expect_med_page, "home") == 0) {
                        page_ok = cur == DESK_PAGE_HOME;
                    } else if (strcmp(expect_med_page, "list") == 0) {
                        page_ok = cur == DESK_PAGE_LIST;
                    } else if (strcmp(expect_med_page, "widgets") == 0) {
                        page_ok = cur == DESK_PAGE_WIDGETS;
                    } else if (strcmp(expect_med_page, "med") == 0) {
                        page_ok = cur == DESK_PAGE_MED;
                    } else if (strcmp(expect_med_page, "sync") == 0) {
                        page_ok = cur == DESK_PAGE_SYNC;
                    } else if (strcmp(expect_med_page, "settings") == 0) {
                        page_ok = cur == DESK_PAGE_SETTINGS;
                    } else if (strcmp(expect_med_page, "about") == 0) {
                        page_ok = cur == DESK_PAGE_ABOUT;
                    } else if (strcmp(expect_med_page, "appearance") == 0) {
                        page_ok = cur == DESK_PAGE_APPEARANCE;
                    }
                }
                if (!page_ok) {
                    fprintf(stderr, "EXPECT FAIL: med-page want %s (cur=%d rec=%d)\n",
                            expect_med_page, (int)cur, (int)rec_page);
                    fails++;
                }
            }
            if (expect_widget_cards >= 0) {
                const uint8_t cn = desk_widgets_sim_card_count();
                if ((long)cn != expect_widget_cards) {
                    fprintf(stderr, "EXPECT FAIL: widget-cards=%u want %ld\n",
                            (unsigned)cn, expect_widget_cards);
                    fails++;
                }
            }
            if (expect_wlist_peek >= 0) {
                lv_obj_t *list = desk_widgets_sim_list_obj();
                lv_obj_t *card2 = desk_widgets_sim_card_obj(2u);
                if (list == NULL || card2 == NULL || lv_obj_is_hidden(card2) ||
                    !desk_widgets_sim_foot_inner_visible()) {
                    fprintf(stderr, "EXPECT FAIL: wlist scroll state invalid (card2/foot)\n");
                    fails++;
                } else {
                    lv_area_t la, ca;
                    lv_obj_get_coords(list, &la);
                    lv_obj_get_coords(card2, &ca);
                    const int32_t peek = la.y2 < ca.y2 ? (la.y2 - ca.y1 + 1) : (ca.y2 - ca.y1 + 1);
                    if (la.y1 > ca.y1 || peek < expect_wlist_peek - 3 ||
                        peek > expect_wlist_peek + 3) {
                        fprintf(stderr, "EXPECT FAIL: wlist peek=%ld (card2 y=%ld..%ld list y=%ld..%ld) want %ld\n",
                                (long)peek, (long)ca.y1, (long)ca.y2, (long)la.y1, (long)la.y2,
                                expect_wlist_peek);
                        fails++;
                    }
                }
            }
            if (expect_icons_pool_ok) {
                fprintf(stderr, "[sim] icons pool: used=%u overflow=%lu\n",
                        (unsigned)desk_icons_pool_used_count(),
                        (unsigned long)desk_icons_pool_overflow_count());
                if (desk_icons_pool_overflow_count() != 0u) {
                    fprintf(stderr, "EXPECT FAIL: icons pool overflow=%lu\n",
                            (unsigned long)desk_icons_pool_overflow_count());
                    fails++;
                }
            }
            if (expect_home_meter != NULL) {
                lv_obj_t *m = desk_home_sim_meter_obj();
                bool ok = m != NULL;
                if (ok && strcmp(expect_home_meter, "hidden") == 0) {
                    ok = lv_obj_is_hidden(m);
                } else if (ok && (strcmp(expect_home_meter, "flat") == 0 ||
                                 strcmp(expect_home_meter, "active") == 0)) {
                    const bool want_flat = strcmp(expect_home_meter, "flat") == 0;
                    const lv_color_t want_c = want_flat ? D_CONTROL_BORDER : D_RECORDING;
                    ok = !lv_obj_is_hidden(m);
                    int32_t first_h = -1;
                    bool all_same = true;
                    for (uint8_t b = 0; b < 20u; b++) {
                        lv_obj_t *bar = desk_home_sim_meter_bar(b);
                        if (bar == NULL) { ok = false; break; }
                        const int32_t bh = lv_obj_get_height(bar);
                        const int32_t bx = lv_obj_get_x(bar);
                        const int32_t by = lv_obj_get_y(bar);
                        const lv_color_t bc = lv_obj_get_style_bg_color(bar, LV_PART_MAIN);
                        if (bx != (int32_t)(b * 5u) || by != 20 - bh || by < 0 ||
                            bh < 3 || bh > 20) {
                            ok = false;
                        }
                        if (bc.red != want_c.red || bc.green != want_c.green ||
                            bc.blue != want_c.blue) {
                            ok = false;
                        }
                        if (first_h < 0) first_h = bh;
                        else if (bh != first_h) all_same = false;
                    }
                    if (!want_flat && all_same) ok = false;
                } else {
                    ok = false;
                }
                if (!ok) {
                    fprintf(stderr, "EXPECT FAIL: home-meter want %s\n", expect_home_meter);
                    fails++;
                }
            }
            if (expect_home_title != NULL) {
                const char *t = lv_label_get_text(desk_home_sim_record_title_label());
                if (t == NULL || strstr(t, expect_home_title) == NULL) {
                    fprintf(stderr, "EXPECT FAIL: home-title got '%s' want substr '%s'\n",
                            t != NULL ? t : "(null)", expect_home_title);
                    fails++;
                }
            }
            if (expect_home_btn_bg != NULL) {
                const uint32_t v = (uint32_t)strtoul(expect_home_btn_bg, NULL, 16);
                const uint8_t r = (uint8_t)((v >> 16) & 0xFFu);
                const uint8_t g = (uint8_t)((v >> 8) & 0xFFu);
                const uint8_t bl = (uint8_t)(v & 0xFFu);
                lv_obj_t *btn = desk_home_sim_record_btn();
                const lv_color_t got = lv_obj_get_style_bg_color(
                    btn, (lv_style_selector_t)(LV_PART_MAIN | lv_obj_get_state(btn)));
                if (got.red != r || got.green != g || got.blue != bl) {
                    fprintf(stderr, "EXPECT FAIL: home-btn-bg got #%02X%02X%02X want #%06lX\n",
                            got.red, got.green, got.blue, (unsigned long)(v & 0xFFFFFFul));
                    fails++;
                }
            }
            if (expect_home_recent != NULL) {
                lv_obj_t *rec = desk_home_sim_recent_obj();
                const bool want_hidden = strcmp(expect_home_recent, "hidden") == 0;
                if (rec == NULL || (strcmp(expect_home_recent, "visible") != 0 &&
                                    !want_hidden)) {
                    fprintf(stderr, "EXPECT FAIL: bad home-recent arg %s\n",
                            expect_home_recent);
                    fails++;
                } else if (lv_obj_is_hidden(rec) != want_hidden) {
                    fprintf(stderr, "EXPECT FAIL: home-recent want %s\n",
                            expect_home_recent);
                    fails++;
                }
            }
            if (expect_home_grid) {
                lv_obj_t *btn = desk_home_sim_record_btn();
                lv_area_t a;
                lv_obj_get_coords(btn, &a);
                int bad = 0;
                for (int r = 0; r < 9; r++) {
                    for (int c = 0; c < 9; c++) {
                        lv_point_t pt = {
                            .x = (int16_t)(a.x1 + 14 + ((a.x2 - a.x1 - 28) * c) / 8),
                            .y = (int16_t)(a.y1 + 14 + ((a.y2 - a.y1 - 28) * r) / 8),
                        };
                        lv_obj_t *hit = lv_indev_search_obj(lv_scr_act(), &pt);
                        if (hit != btn) bad++;
                    }
                }
                lv_obj_t *scard = lv_obj_get_parent(desk_home_sim_storage_value_label());
                lv_area_t ta, va;
                lv_obj_get_coords(desk_home_sim_storage_bar_track(), &ta);
                lv_obj_get_coords(desk_home_sim_storage_value_label(), &va);
                const int32_t bar_gap = (int32_t)(ta.y1 - va.y2);
                if (bad != 0 || lv_obj_is_clickable(desk_home_sim_recent_obj()) ||
                    (scard != NULL && lv_obj_is_clickable(scard)) || bar_gap < 8) {
                    fprintf(stderr, "EXPECT FAIL: home grid dead=%d clickable leak or bar_gap=%ld (<8)\n",
                            bad, (long)bar_gap);
                    fails++;
                }
            }
#endif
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
            if (expect_rec != NULL) {
                int want = -1;
                if (strcmp(expect_rec, "idle") == 0) {
                    want = BUZZ_REC_STATE_IDLE;
                } else if (strcmp(expect_rec, "recording") == 0) {
                    want = BUZZ_REC_STATE_RECORDING;
                } else if (strcmp(expect_rec, "paused") == 0) {
                    want = BUZZ_REC_STATE_PAUSED;
                }
                if (want < 0) {
                    fprintf(stderr, "未知 --expect-rec: %s\n", expect_rec);
                    return 2;
                }
                if ((int)sim_backend_rec_state() != want) {
                    fprintf(stderr, "EXPECT FAIL: rec=%d want %s(%d)\n",
                            (int)sim_backend_rec_state(), expect_rec, want);
                    fails++;
                }
            }
            if (expect_marks >= 0 && (long)sim_backend_rec_mark_count() != expect_marks) {
                fprintf(stderr, "EXPECT FAIL: marks=%u want %ld\n",
                        (unsigned)sim_backend_rec_mark_count(), expect_marks);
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

    // 交互主循环（SDL 事件由 LVGL SDL 驱动 5ms 定时器泵；持锁语义同无头）
    for (;;) {
        board_display_lock(0);
        lv_timer_handler();
        board_display_unlock();
        usleep(5000);
    }
    return 0;
}
