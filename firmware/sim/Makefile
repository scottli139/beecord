# Beecord 宿主仿真（firmware/sim/Makefile）。
# 运行真实固件 C 页面 + 真实字体 + LVGL 9.6 软件渲染；假后端注入 RTC/电量/存储/
# 录音/BLE/文件列表状态（不触碰真实录音库与 TF 卡）。
#
# 板型（BOARD）：
#   desk   2.16 桌面（默认）：desktop/desk_* 页面，480×480 → ../../build/sim-2.16
#   watch  2.06 手表：scr_*/ui_task 页面，410×502 → ../../build/sim-2.06
#
# 常用目标：
#   make                  构建 build/ui_sim（交互 + 无头双模式）
#   make scenes           无头渲染全部场景 → BMP + PNG（build/shots/）
#   make flows            双板操作流回归 + 断言（按 BOARD 选择场景）
#   make run              交互模式（SDL 窗口，鼠标触摸 + 键盘语义键）
#   make clean

BOARD   ?= desk
CC      := clang
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS   := $(shell pkg-config --libs sdl2)

LVGL := ../managed_components/lvgl__lvgl
FW   := ../main

ifeq ($(BOARD),watch)
ROOT := ../../build/sim-2.06
# stubs-watch 在前：board_config.h 取 2.06 值；其余 esp/freertos 桩共用 stubs/
STUBS := stubs-watch stubs
FW_SRCS := $(FW)/ui/theme.c $(FW)/ui/device_model.c $(FW)/ui/ui_format.c \
           $(FW)/ui/ui_toast.c $(FW)/ui/screen_pwr.c $(FW)/ui/ui_rec.c \
           $(FW)/ui/ui_task.c $(FW)/ui/ui_model.c $(FW)/ui/ui_shutdown.c \
           $(FW)/ui/scr_home.c $(FW)/ui/scr_shell.c $(FW)/ui/scr_format.c \
           $(FW)/ui/scr_rec.c \
           $(FW)/ui/fonts/ui_font_cjk10.c $(FW)/ui/fonts/ui_font_cjk11.c \
           $(FW)/ui/fonts/ui_font_cjk12.c $(FW)/ui/fonts/ui_font_cjk13.c \
           $(FW)/ui/fonts/ui_font_cjk13b.c $(FW)/ui/fonts/ui_font_cjk14.c \
           $(FW)/ui/fonts/ui_font_cjk15b.c $(FW)/ui/fonts/ui_font_cjk18b.c \
           $(FW)/ui/fonts/ui_font_brand25.c \
           $(FW)/ui/fonts/ui_font_num56.c $(FW)/ui/fonts/ui_font_num64.c \
           $(FW)/sys/rtc.c $(FW)/sys/rec_intent.c $(FW)/sys/lpm_policy.c $(FW)/ui/ota_overlay.c $(FW)/ota/fw_update.c
SIM_SRCS := sim_main.c sim_backend.c sim_display.c sim_scene_watch.c sim_keys.c \
            sim_board.c sim_freertos.c sim_pointer.c
FORM_CFLAGS := -I$(FW)/ui
else
ROOT := ../../build/sim-2.16
STUBS := stubs-desk stubs
FW_SRCS := $(FW)/ui/theme.c $(FW)/ui/device_model.c $(FW)/ui/ui_format.c \
           $(FW)/ui/ui_toast.c $(FW)/ui/screen_pwr.c $(FW)/ui/ui_rec.c \
           $(FW)/ui/desktop/desk_task.c $(FW)/ui/desktop/desk_shell.c \
           $(FW)/ui/desktop/desk_home.c $(FW)/ui/desktop/desk_list.c \
           $(FW)/ui/desktop/desk_widgets.c $(FW)/ui/desktop/desk_wcard.c \
           $(FW)/ui/desktop/desk_med.c \
           $(FW)/ui/desktop/desk_sync.c $(FW)/ui/desktop/desk_settings.c \
           $(FW)/ui/desktop/desk_appearance.c \
           $(FW)/ui/desktop/desk_rec.c $(FW)/ui/desktop/desk_overlay.c \
           $(FW)/ui/desktop/desk_model.c $(FW)/ui/desktop/desk_icons.c \
           $(FW)/ui/desktop/desk_theme.c \
           $(FW)/ui/fonts/ui_font_cjk10.c $(FW)/ui/fonts/ui_font_cjk11.c \
           $(FW)/ui/fonts/ui_font_cjk12.c $(FW)/ui/fonts/ui_font_cjk13.c \
           $(FW)/ui/fonts/ui_font_cjk13b.c $(FW)/ui/fonts/ui_font_cjk14.c \
           $(FW)/ui/fonts/ui_font_cjk15b.c $(FW)/ui/fonts/ui_font_cjk16.c \
           $(FW)/ui/fonts/ui_font_cjk16b.c \
           $(FW)/ui/fonts/ui_font_cjk18b.c \
           $(FW)/ui/fonts/ui_font_brand25.c \
           $(FW)/ui/fonts/ui_font_num56.c $(FW)/ui/fonts/ui_font_num64.c \
           $(FW)/ui/fonts/ui_font_med13.c $(FW)/ui/fonts/ui_font_med16.c \
           $(FW)/sys/rtc.c $(FW)/sys/rec_intent.c $(FW)/sys/lpm_policy.c $(FW)/ui/ota_overlay.c $(FW)/ota/fw_update.c \
           $(FW)/hanoi/hanoi_model.c $(FW)/ui/desktop/desk_hanoi.c \
           $(FW)/ui/desktop/widget_icons.c
SIM_SRCS := sim_main.c sim_backend.c sim_display.c sim_scene.c sim_keys.c \
            sim_board.c sim_freertos.c sim_pointer.c
# 2.16 桌面 sim 与 test_host 一致开启用药提醒与汉诺塔宏（仅桌面分支）
FORM_CFLAGS := -I$(FW)/ui/desktop -I$(FW)/med -I$(FW)/hanoi -DBEECORD_HAS_MED=1 -DBEECORD_HAS_HANOI=1
endif

OBJ  := $(ROOT)/obj
SHOTS := $(ROOT)/shots

# 固件/仿真源码：零警告门禁（与 test_host 一致）
CFLAGS  := -std=c11 -Wall -Wextra -Werror -g -O1 \
           -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
           $(foreach d,$(STUBS),-I$d) -I. -I$(FW) -I$(FW)/ui -I$(FW)/ota $(FORM_CFLAGS) \
           -I$(FW)/sys -I$(FW)/audio -I$(FW)/storage -I$(FW)/ble -I$(FW)/proto \
           -I$(LVGL) $(SDL_CFLAGS)
# LVGL 三方源码：按原样构建，不套用本项目警告门禁
LVGL_CFLAGS := -std=c11 -O1 -w \
           -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
           -I. -I$(LVGL) $(SDL_CFLAGS)

# 可选内存诊断：make SANITIZE=1 clean all；普通构建与 CI 默认不启用。
SANITIZE ?= 0
ifeq ($(SANITIZE),1)
CFLAGS += -fsanitize=address -fno-omit-frame-pointer
LVGL_CFLAGS += -fsanitize=address -fno-omit-frame-pointer
endif

# 头文件依赖跟踪（-MMD -MP）：头文件变更后增量构建自动重编受影响对象，
# 避免沿用旧页面；lv_conf.h 变更经 LVGL 对象的 .d 同样触发重编
DEPFLAGS := -MMD -MP

LVGL_SRCS := $(shell find $(LVGL)/src -name '*.c')

FW_OBJS  := $(patsubst %.c,$(OBJ)/fw/%.o,$(FW_SRCS))
SIM_OBJS := $(patsubst %.c,$(OBJ)/sim/%.o,$(SIM_SRCS))
LVGL_OBJS := $(patsubst $(LVGL)/src/%.c,$(OBJ)/lvgl/%.o,$(LVGL_SRCS))

BIN := $(ROOT)/ui_sim

.PHONY: all scenes themes flows run clean
all: $(BIN)

$(BIN): $(FW_OBJS) $(SIM_OBJS) $(LVGL_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $^ $(SDL_LIBS) -lm -lpthread

$(OBJ)/fw/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

$(OBJ)/sim/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

$(OBJ)/lvgl/%.o: $(LVGL)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(LVGL_CFLAGS) $(DEPFLAGS) -c -o $@ $<

# 头文件依赖（clean 后首次构建无 .d 文件，-include 静默跳过）
-include $(FW_OBJS:.o=.d) $(SIM_OBJS:.o=.d) $(LVGL_OBJS:.o=.d)

# 无头渲染全部场景：BMP（帧缓冲直出）+ PNG（sips 转换，供 ReadMediaFile 自检）
scenes: $(BIN)
	@mkdir -p $(SHOTS)
	@for s in $$($(BIN) --list-scenes | awk '{print $$1}'); do \
		$(BIN) --scene $$s --shot $(SHOTS)/$$s.bmp || exit 1; \
	done
	@for s in $$($(BIN) --list-scenes | awk '{print $$1}'); do \
		sips -s format png $(SHOTS)/$$s.bmp --out $(SHOTS)/$$s.png >/dev/null || exit 1; \
	done
	@echo "场景截图完成：$(SHOTS)（$$(ls $(SHOTS)/*.png | wc -l | tr -d ' ') 张 PNG）"

# P2 双主题全量场景：暖瓷与石墨各渲染全部场景，供逐张读图与跨主题对照。
themes: $(BIN)
	@for theme in porcelain graphite; do \
		mkdir -p $(SHOTS)/$$theme; \
		for s in $$($(BIN) --list-scenes | awk '{print $$1}'); do \
			$(BIN) --scene $$s --theme $$theme --shot $(SHOTS)/$$theme/$$s.bmp || exit 1; \
		done; \
		for s in $$($(BIN) --list-scenes | awk '{print $$1}'); do \
			sips -s format png $(SHOTS)/$$theme/$$s.bmp --out $(SHOTS)/$$theme/$$s.png >/dev/null || exit 1; \
		done; \
	done
	@echo "双主题场景截图完成：porcelain $$(ls $(SHOTS)/porcelain/*.png | wc -l | tr -d ' ') 张、graphite $$(ls $(SHOTS)/graphite/*.png | wc -l | tr -d ' ') 张 PNG（$(SHOTS)）"

# 2.06 手表操作流回归（真实按键/触屏事件路径 + 假后端断言；issue #24 验收场景）
ifeq ($(BOARD),watch)
flows: $(BIN)
	@mkdir -p $(SHOTS)/flows
	$(BIN) --scene home --key boot-click --frames-ms 2000 \
		--expect-rec recording --shot $(SHOTS)/flows/key-start.bmp
	$(BIN) --scene rec --key boot-click --frames-ms 2000 \
		--expect-rec idle --expect-files 25 --shot $(SHOTS)/flows/key-stop.bmp
	$(BIN) --scene rec --key boot-double --frames-ms 2000 \
		--expect-rec paused --shot $(SHOTS)/flows/key-pause.bmp
	$(BIN) --scene rec-paused --key boot-double --frames-ms 2000 \
		--expect-rec recording --shot $(SHOTS)/flows/key-resume.bmp
	$(BIN) --scene rec --key boot-long --frames-ms 2000 \
		--expect-marks 2 --shot $(SHOTS)/flows/key-mark.bmp
	$(BIN) --scene rec --ptr tap@400:pause --frames-ms 2000 \
		--expect-rec paused --shot $(SHOTS)/flows/touch-pause.bmp
	$(BIN) --scene rec-paused --ptr tap@400:pause --frames-ms 2000 \
		--expect-rec recording --shot $(SHOTS)/flows/touch-resume.bmp
	$(BIN) --scene rec --ptr tap@400:mark --frames-ms 2000 \
		--expect-marks 2 --shot $(SHOTS)/flows/touch-mark.bmp
	$(BIN) --scene rec --ptr down@200:stop --ptr up@1200 --frames-ms 1800 \
		--expect-rec idle --expect-files 25 --shot $(SHOTS)/flows/touch-stop.bmp
	$(BIN) --scene rec --ptr down@200:stop --ptr up@600 --frames-ms 1500 \
		--expect-rec recording --shot $(SHOTS)/flows/touch-stop-cancel.bmp
	@for f in $$(ls $(SHOTS)/flows/*.bmp); do \
		sips -s format png $$f --out $${f%.bmp}.png >/dev/null || exit 1; \
	done
	@echo "操作流回归通过：$(SHOTS)/flows"
else
flows: $(BIN)
	@mkdir -p $(SHOTS)/flows
	@rm -f $(SHOTS)/flows/*.bmp $(SHOTS)/flows/*.png
	# 五导航必须经 s_nav_defs 映射到页面枚举，覆盖插入用药页后的同步/设置错位。
	$(BIN) --scene home --ptr tap@200:64,436 --frames-ms 800 \
		--expect-med-page home --shot $(SHOTS)/flows/nav-home.bmp
	$(BIN) --scene home --ptr tap@200:152,436 --frames-ms 800 \
		--expect-med-page list --shot $(SHOTS)/flows/nav-list.bmp
	$(BIN) --scene home --ptr tap@200:240,436 --frames-ms 800 \
		--expect-med-page widgets --shot $(SHOTS)/flows/nav-widgets.bmp
	$(BIN) --scene home --ptr tap@200:328,436 --frames-ms 800 \
		--expect-med-page sync --shot $(SHOTS)/flows/nav-sync.bmp
	$(BIN) --scene home --ptr tap@200:416,436 --frames-ms 800 \
		--expect-med-page settings --shot $(SHOTS)/flows/nav-settings.bmp
	# P2 双主题：全页面启动外观、调试换肤、跨页状态保持与连续切换。
	$(BIN) --scene home --theme porcelain --frames-ms 800 --expect-theme porcelain \
		--shot $(SHOTS)/flows/theme-home-porcelain.bmp
	$(BIN) --scene settings --theme graphite --frames-ms 800 --expect-theme graphite \
		--shot $(SHOTS)/flows/theme-settings-graphite.bmp
	$(BIN) --scene list --theme porcelain --frames-ms 800 --expect-theme porcelain \
		--shot $(SHOTS)/flows/theme-list-porcelain.bmp
	$(BIN) --scene about --theme porcelain --ptr down@200:240,360 \
		--ptr move@300:240,310 --ptr move@400:240,260 --ptr move@500:240,220 --ptr up@600 \
		--frames-ms 1200 --expect-med-page about --shot $(SHOTS)/flows/about-scroll-porcelain.bmp
	$(BIN) --scene about --theme graphite --ptr down@200:240,360 \
		--ptr move@300:240,310 --ptr move@400:240,260 --ptr move@500:240,220 --ptr up@600 \
		--frames-ms 1200 --expect-med-page about --shot $(SHOTS)/flows/about-scroll-graphite.bmp
	$(BIN) --scene rec-stop --theme porcelain --frames-ms 800 --expect-theme porcelain \
		--shot $(SHOTS)/flows/theme-rec-stop-porcelain.bmp
	$(BIN) --scene home --theme porcelain --act 200:7:2 --ptr tap@400:416,436 --frames-ms 800 \
		--expect-theme graphite --expect-med-page settings --shot $(SHOTS)/flows/theme-switch-settings.bmp
	$(BIN) --scene settings --theme graphite --act 200:7:1 --ptr tap@400:64,436 --frames-ms 800 \
		--expect-theme porcelain --expect-med-page home --shot $(SHOTS)/flows/theme-switch-home.bmp
	$(BIN) --scene home --theme porcelain --theme-cycles 100 --frames-ms 800 --expect-theme porcelain \
		--shot $(SHOTS)/flows/theme-cycles-100.bmp
	# P3 外观设置与 NVS 持久化：设置行入口、色板卡片换肤、启动恢复、保存失败反馈。
	$(BIN) --scene settings --ptr tap@200:240,100 --frames-ms 800 \
		--expect-med-page appearance --shot $(SHOTS)/flows/appearance-open.bmp
	$(BIN) --scene appearance --ptr tap@200:240,252 --frames-ms 800 \
		--expect-theme graphite --expect-saved-theme graphite \
		--shot $(SHOTS)/flows/appearance-select-graphite.bmp
	$(BIN) --scene appearance --theme graphite --ptr tap@200:240,128 --frames-ms 800 \
		--expect-theme porcelain --expect-saved-theme porcelain \
		--shot $(SHOTS)/flows/appearance-select-porcelain.bmp
	$(BIN) --scene appearance --saved-theme graphite --frames-ms 800 \
		--expect-theme graphite --expect-saved-theme graphite \
		--shot $(SHOTS)/flows/appearance-load-saved.bmp
	$(BIN) --scene appearance --theme-save-fail --ptr tap@200:240,252 --frames-ms 800 \
		--expect-theme graphite --expect-saved-theme porcelain \
		--shot $(SHOTS)/flows/appearance-save-fail.bmp
	$(BIN) --scene appearance --ptr tap@200:60,48 --frames-ms 800 \
		--expect-med-page settings --shot $(SHOTS)/flows/appearance-back.bmp
	$(BIN) --scene list --act 200:2:300 --add-file-at 600 --frames-ms 1500 \
		--expect-files 25 --shot $(SHOTS)/flows/list-refresh-during-scroll.bmp
	$(BIN) --scene settings --act 200:3:5 --act 400:4:1 --frames-ms 3000 \
		--expect-storage mounted --expect-files 0 --expect-overlay closed --shot $(SHOTS)/flows/manual-format-ok.bmp
	$(BIN) --scene settings --format-instant --act 200:3:5 --act 400:4:1 --frames-ms 1500 \
		--expect-storage mounted --expect-files 0 --expect-overlay closed --shot $(SHOTS)/flows/manual-format-ok-instant.bmp
	$(BIN) --scene settings --format-fail --format-instant --act 200:3:5 --act 400:4:1 --frames-ms 1500 \
		--expect-storage format_failed --expect-overlay open --shot $(SHOTS)/flows/manual-format-fail.bmp
	$(BIN) --scene settings --format-fail --format-instant --act 200:3:5 --act 400:4:1 --act 800:4:0 \
		--frames-ms 1500 --expect-storage candidate --expect-overlay closed --shot $(SHOTS)/flows/manual-format-fail-cancel.bmp
	# 设置页“自动旋转”开关（ui set 6 映射新行且不影响 0..5）：默认开→切关→再切开
	$(BIN) --scene settings --frames-ms 800 --expect-auto-rotate 1 \
		--shot $(SHOTS)/flows/auto-rotate-default-on.bmp
	$(BIN) --scene settings --act 200:3:6 --frames-ms 800 --expect-auto-rotate 0 \
		--expect-med-page settings --shot $(SHOTS)/flows/auto-rotate-off.bmp
	$(BIN) --scene settings --act 200:3:6 --act 500:3:6 --frames-ms 1000 --expect-auto-rotate 1 \
		--expect-med-page settings --shot $(SHOTS)/flows/auto-rotate-back-on.bmp
	$(BIN) --scene settings --theme graphite --act 200:3:6 --frames-ms 800 \
		--expect-auto-rotate 0 --expect-theme graphite --expect-med-page settings \
		--shot $(SHOTS)/flows/auto-rotate-off-graphite.bmp
	# 用药提醒 P3 操作流（W1 T3.5）：五导航/面板、三选、稍后、录音静默、阻塞、补登/回改
	$(BIN) --scene widgets-med --frames-ms 800 --expect-med-page widgets \
		--shot $(SHOTS)/flows/med-widgets-page.bmp
	$(BIN) --scene med-today --act 200:6:1 --frames-ms 1500 \
		--expect-med-agg 0:taken --expect-med-sync 1 --expect-med-overlay closed \
		--shot $(SHOTS)/flows/med-take-all.bmp
	$(BIN) --scene med-reprompt --act 200:6:2 --frames-ms 1500 \
		--expect-med-agg 0:skipped --expect-med-overlay closed --expect-med-sync 1 \
		--shot $(SHOTS)/flows/med-skip-overlay.bmp
	$(BIN) --scene med-reprompt --act 200:6:3 --frames-ms 1500 \
		--expect-med-agg 0:snoozed --expect-med-overlay closed --expect-med-sync 1 \
		--shot $(SHOTS)/flows/med-snooze-overlay.bmp
	$(BIN) --scene med-reminder-recording --act 200:6:1 --frames-ms 1500 \
		--expect-med-agg 0:taken --expect-med-unsaved 1 --expect-med-sync 1 \
		--expect-med-overlay closed --expect-rec recording \
		--shot $(SHOTS)/flows/med-recording-silent-take.bmp
	$(BIN) --scene med-reminder-recording --key key3-click --frames-ms 1500 \
		--expect-rec idle --expect-med-unsaved 0 --shot $(SHOTS)/flows/med-stop-alert.bmp
	$(BIN) --scene med-reminder-blocked --frames-ms 1200 \
		--expect-overlay open --expect-med-overlay closed \
		--shot $(SHOTS)/flows/med-blocked-by-stop-confirm.bmp
	$(BIN) --scene med-backfill --act 200:6:4 --frames-ms 1500 \
		--expect-med-agg 0:missed_mixed --expect-med-sync 1 \
		--shot $(SHOTS)/flows/med-backfill-item.bmp
	$(BIN) --scene med-amend --act 200:6:5 --frames-ms 1500 \
		--expect-med-agg 0:partial --expect-med-sync 3 \
		--shot $(SHOTS)/flows/med-amend-item.bmp
	# W1 贴纸卡与通用五槽卡列表：整卡热区（贴纸图标/主文案/进度豆）、生产双卡不滚动、≥3 卡滚动与第 3/4 卡点击。
	$(BIN) --scene wcard-med-due --ptr tap@200:60,135 --frames-ms 800 \
		--expect-widget-cards 2 --expect-med-page med --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-tap-icon.bmp
	$(BIN) --scene wcard-med-due --ptr tap@200:150,138 --frames-ms 800 \
		--expect-widget-cards 2 --expect-med-page med --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-tap-title.bmp
	$(BIN) --scene wcard-med-due --ptr tap@200:415,138 --frames-ms 800 \
		--expect-widget-cards 2 --expect-med-page med --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-tap-beans.bmp
	$(BIN) --scene wcard-med-due --ptr down@200:240,150 --ptr up@600 --frames-ms 900 \
		--expect-med-page med --shot $(SHOTS)/flows/wcard-press-release.bmp
	$(BIN) --scene wlist-sim-3cards --frames-ms 800 \
		--expect-widget-cards 3 --expect-wlist-peek 48 --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wlist-3cards-top.bmp
	$(BIN) --scene wlist-sim-3cards --theme classic --frames-ms 800 \
		--expect-widget-cards 3 --expect-wlist-peek 56 --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wlist-3cards-top-classic.bmp
	$(BIN) --scene wlist-sim-3cards --ptr tap@200:240,370 --frames-ms 800 \
		--expect-med-page hanoi --shot $(SHOTS)/flows/wlist-3cards-tap-peek.bmp
	$(BIN) --scene wlist-sim-3cards --ptr tap@200:240,270 --frames-ms 800 \
		--expect-med-page sync --shot $(SHOTS)/flows/wlist-3cards-tap-second.bmp
	$(BIN) --scene wlist-sim-3cards --ptr down@200:240,360 --ptr move@300:240,250 \
		--ptr move@400:240,140 --ptr up@500 \
		--ptr tap@1200:240,300 --frames-ms 1600 \
		--expect-med-page hanoi --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wlist-3cards-scroll-tap-third.bmp
	$(BIN) --scene wlist-sim-4cards --ptr down@200:240,360 --ptr move@300:240,200 \
		--ptr move@400:240,60 --ptr up@500 \
		--ptr tap@1200:240,330 --frames-ms 1600 \
		--expect-med-page hanoi --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wlist-4cards-scroll-tap-fourth.bmp
	$(BIN) --scene wcard-med-done --theme porcelain --theme-cycles 100 --frames-ms 800 \
		--expect-theme porcelain --expect-widget-cards 2 --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-theme-cycles-100.bmp
	# 首页 H1：外框几何、按压色、暂停“已暂停”修正、KEY3 双击暂停/继续、电平微柱状态、细轨间距、9×9 命中网格与池容量。
	$(BIN) --scene home --theme porcelain --frames-ms 800 \
		--expect-home-meter hidden --expect-home-title "开始录音" --expect-home-btn-bg F5A623 \
		--expect-home-recent visible --expect-home-grid --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/home-h1-idle.bmp
	$(BIN) --scene home --theme classic --frames-ms 800 \
		--expect-home-meter hidden --expect-home-btn-bg F5A623 --expect-home-grid \
		--expect-icons-pool-ok --shot $(SHOTS)/flows/home-h1-classic.bmp
	$(BIN) --scene home --theme porcelain --ptr down@200:240,196 --frames-ms 500 \
		--expect-home-btn-bg E0961A --shot $(SHOTS)/flows/home-h1-idle-pressed.bmp
	$(BIN) --scene home --theme porcelain --ptr tap@200:240,196 --frames-ms 1500 \
		--expect-rec recording --expect-med-page rec --shot $(SHOTS)/flows/home-h1-tap-start-rec.bmp
	$(BIN) --scene home-recording --theme porcelain --frames-ms 1000 \
		--expect-home-meter active --expect-home-title "录音中" --expect-home-btn-bg FBE4E3 \
		--expect-home-grid --expect-icons-pool-ok --shot $(SHOTS)/flows/home-h1-rec-meter.bmp
	$(BIN) --scene home-recording --theme graphite --frames-ms 1000 \
		--expect-home-meter active --expect-home-title "录音中" --expect-home-btn-bg 3B1D22 \
		--expect-home-grid --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/home-h1-rec-meter-graphite.bmp
	$(BIN) --scene home-recording --theme porcelain --ptr down@200:240,196 --frames-ms 500 \
		--expect-home-btn-bg F8DAD8 --shot $(SHOTS)/flows/home-h1-rec-pressed.bmp
	$(BIN) --scene home-recording --theme graphite --ptr down@200:240,196 --frames-ms 500 \
		--expect-home-btn-bg 472125 --shot $(SHOTS)/flows/home-h1-rec-pressed-graphite.bmp
	$(BIN) --scene home-recording --theme porcelain --key key3-double --frames-ms 1500 \
		--expect-rec paused --expect-home-title "已暂停" --expect-home-meter flat \
		--expect-home-btn-bg FFF0D4 --expect-home-grid \
		--shot $(SHOTS)/flows/home-h1-key3-pause.bmp
	$(BIN) --scene home-h1-paused --theme porcelain --key key3-double --frames-ms 1500 \
		--expect-rec recording --expect-home-title "录音中" --expect-home-meter active \
		--shot $(SHOTS)/flows/home-h1-key3-resume.bmp
	$(BIN) --scene home-h1-paused --theme porcelain --ptr down@200:240,196 --frames-ms 500 \
		--expect-home-btn-bg FCE4B4 --expect-home-meter flat \
		--shot $(SHOTS)/flows/home-h1-paused-pressed.bmp
	$(BIN) --scene home-h1-paused --theme graphite --frames-ms 1000 \
		--expect-home-meter flat --expect-home-title "已暂停" --expect-home-grid \
		--expect-icons-pool-ok --shot $(SHOTS)/flows/home-h1-paused-graphite.bmp
	$(BIN) --scene home-recording --theme porcelain --ptr tap@200:240,196 --frames-ms 1200 \
		--expect-med-page rec --expect-rec recording \
		--shot $(SHOTS)/flows/home-h1-rec-tap-open-session.bmp
	$(BIN) --scene home-low --theme porcelain --frames-ms 800 \
		--expect-home-recent hidden --expect-home-meter hidden --expect-home-grid \
		--shot $(SHOTS)/flows/home-h1-low.bmp
	$(BIN) --scene home-no-card --theme porcelain --frames-ms 800 \
		--expect-home-recent hidden --expect-home-meter hidden --expect-home-btn-bg ECECEF \
		--expect-home-grid --shot $(SHOTS)/flows/home-h1-no-card.bmp
	$(BIN) --scene home-h1-all-synced --theme porcelain --frames-ms 800 \
		--expect-home-recent visible --expect-home-meter hidden --expect-home-grid \
		--shot $(SHOTS)/flows/home-h1-all-synced.bmp
	$(BIN) --scene home-recording --theme classic --act 200:7:1 --act 400:7:2 --act 600:7:0 \
		--act 800:7:1 --act 1000:7:2 --act 1200:7:0 --frames-ms 1500 \
		--expect-home-meter active --expect-home-grid --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/home-h1-3theme-pool.bmp
	$(BIN) --scene home-recording --theme porcelain --theme-cycles 100 --frames-ms 800 \
		--expect-home-meter active --expect-home-grid --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/home-h1-theme-cycles-100.bmp
	# H1 符号指针与 --expect-at 时刻断言补充
	$(BIN) --scene home-recording --expect-at 450:h-rec-live --expect-at 650:h-rec-live \
		--frames-ms 800 --expect-home-meter active --shot $(SHOTS)/flows/h1-at-rec-live.bmp
	$(BIN) --scene home --ptr down@100:home-recbtn --expect-at 200:h-pressed --ptr up@400 \
		--frames-ms 1500 --expect-rec recording --expect-med-page rec \
		--shot $(SHOTS)/flows/h1-at-pressed.bmp
	$(BIN) --scene home --ptr tap@200:home-recdot --frames-ms 1500 \
		--expect-rec recording --expect-med-page rec --shot $(SHOTS)/flows/h1-recdot-symbol.bmp
	# 汉诺塔两拍玩法、撤销/重开确认/难度锁定/蜂鸣 0 与点阵零死区
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-b --frames-ms 800 \
		--expect-hanoi-moves 1 --expect-hanoi-selected none --expect-no-toast --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-move-ok.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-a --frames-ms 800 \
		--expect-hanoi-moves 0 --expect-hanoi-selected none --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-cancel-sel.bmp
	$(BIN) --scene hanoi-empty-notice --frames-ms 800 \
		--expect-hanoi-moves 0 --expect-hanoi-selected none --expect-hanoi-fb "这根柱是空的" \
		--expect-no-toast --expect-beep-count 0 --shot $(SHOTS)/flows/h-empty-notice.bmp
	$(BIN) --scene hanoi-invalid --ptr tap@20:h-c --frames-ms 600 \
		--expect-hanoi-moves 3 --expect-hanoi-selected 0 --expect-hanoi-fb "仍选中 A 柱" \
		--expect-no-toast --expect-beep-count 0 --shot $(SHOTS)/flows/h-invalid-keep-sel.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-b --ptr tap@320:h-undo --frames-ms 900 \
		--expect-hanoi-moves 0 --expect-hanoi-won 0 --expect-hanoi-selected none \
		--expect-beep-count 0 --shot $(SHOTS)/flows/h-undo-btn.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-b --ptr tap@320:h-reset --frames-ms 900 \
		--expect-hanoi-moves 1 --expect-hanoi-confirm 1 --expect-hanoi-fb "确认重开" \
		--expect-beep-count 0 --shot $(SHOTS)/flows/h-restart-step1.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-b --ptr tap@320:h-reset --ptr tap@520:h-a \
		--frames-ms 1000 --expect-hanoi-moves 1 --expect-hanoi-confirm 0 --expect-hanoi-selected 0 \
		--shot $(SHOTS)/flows/h-restart-cancel-peg.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-a --ptr tap@170:h-b --ptr tap@320:h-reset --ptr tap@520:h-reset \
		--frames-ms 1000 --expect-hanoi-moves 0 --expect-hanoi-confirm 0 --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-restart-confirm2.bmp
	$(BIN) --scene hanoi-won --ptr tap@20:h-reset --frames-ms 600 \
		--expect-hanoi-moves 0 --expect-hanoi-won 0 --expect-hanoi-confirm 0 --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-won-again-once.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-d5 --ptr tap@170:h-a --ptr tap@320:h-b --ptr tap@470:h-d6 \
		--frames-ms 900 --expect-hanoi-level 5 --expect-hanoi-moves 1 --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-diff-lock.bmp
	$(BIN) --scene hanoi-recording --ptr tap@20:h-a --ptr tap@170:h-b --frames-ms 800 \
		--expect-hanoi-moves 6 --expect-hanoi-fb "后台录音中" --expect-rec recording \
		--expect-beep-count 0 --shot $(SHOTS)/flows/h-recording-capsule-play.bmp
	$(BIN) --scene hanoi-recording --ptr tap@20:h-reccap --frames-ms 800 \
		--expect-med-page rec --expect-rec recording --shot $(SHOTS)/flows/h-rec-cap-open.bmp
	$(BIN) --scene hanoi-six --expect-at 300:h-hitgrid-pegs --frames-ms 800 \
		--expect-hanoi-level 6 --expect-hanoi-selected 0 --expect-beep-count 0 \
		--shot $(SHOTS)/flows/h-peg-hitgrid-static.bmp
	# 底部 5 导航映射与小组件高亮归属、入口贴纸卡/返回键往返与模型保留
	$(BIN) --scene hanoi --ptr tap@20:nav-home --frames-ms 700 \
		--expect-med-page home --expect-nav-active home --expect-hanoi-fx idle \
		--shot $(SHOTS)/flows/h-nav-home.bmp
	$(BIN) --scene hanoi --ptr tap@20:nav-list --frames-ms 700 \
		--expect-med-page list --expect-nav-active list --shot $(SHOTS)/flows/h-nav-list.bmp
	$(BIN) --scene hanoi --ptr tap@20:nav-widgets --frames-ms 700 \
		--expect-med-page widgets --expect-nav-active widgets --shot $(SHOTS)/flows/h-nav-widgets.bmp
	$(BIN) --scene hanoi --ptr tap@20:nav-sync --frames-ms 700 \
		--expect-med-page sync --expect-nav-active sync --shot $(SHOTS)/flows/h-nav-sync.bmp
	$(BIN) --scene hanoi --ptr tap@20:nav-settings --frames-ms 700 \
		--expect-med-page settings --expect-nav-active settings --shot $(SHOTS)/flows/h-nav-settings.bmp
	$(BIN) --scene home --ptr tap@20:nav-widgets --ptr tap@200:card-hanoi \
		--expect-at 150:hitgrid-cards --frames-ms 800 --expect-med-page hanoi \
		--expect-nav-active widgets --expect-hanoi-level 4 --shot $(SHOTS)/flows/h-entry-card.bmp
	$(BIN) --scene widgets-med --ptr tap@200:card-hanoi --expect-at 150:hitgrid-cards --frames-ms 800 \
		--expect-widget-cards 2 --expect-med-page hanoi --expect-nav-active widgets \
		--shot $(SHOTS)/flows/h-widgets-default-card-hanoi.bmp
	$(BIN) --scene widgets-hanoi --ptr tap@20:card-med --frames-ms 700 \
		--expect-med-page med --expect-nav-active widgets --shot $(SHOTS)/flows/h-card-med-entry.bmp
	$(BIN) --scene widgets-hanoi-progress --ptr tap@20:card-hanoi --frames-ms 700 \
		--expect-med-page hanoi --expect-hanoi-level 4 --expect-hanoi-moves 12 \
		--shot $(SHOTS)/flows/h-progress-card-model.bmp
	$(BIN) --scene hanoi --ptr tap@20:h-back --frames-ms 700 \
		--expect-med-page widgets --expect-nav-active widgets --shot $(SHOTS)/flows/h-back-btn.bmp
	# L3 通关特效时序（0..500 飞冠、>=500 静态交接、1200ms 落终态）、安全包络、对象池与逐字节终态一致
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--expect-at 450:h-fx-on --expect-at 450:h-crown-fly --expect-at 450:h-confetti-min \
		--expect-at 450:h-safe-box --expect-at 600:h-safe-box --expect-at 850:h-crown-static \
		--expect-at 850:h-fx-on --expect-at 1000:h-safe-box --expect-at 1550:h-fx-off \
		--expect-at 1550:h-crown-static --expect-hanoi-won 1 --expect-hanoi-moves 15 \
		--expect-hanoi-fx idle --expect-no-toast --expect-beep-count 0 --frames-ms 1600 \
		--shot $(SHOTS)/flows/fx-settle-final.bmp
	$(BIN) --scene hanoi-won --theme porcelain --frames-ms 1600 \
		--expect-hanoi-won 1 --expect-hanoi-moves 15 --expect-hanoi-fx idle \
		--shot $(SHOTS)/flows/hanoi-won-static.bmp
	@cmp -s $(SHOTS)/flows/fx-settle-final.bmp $(SHOTS)/flows/hanoi-won-static.bmp || \
		{ echo "EXPECT FAIL: FX settle BMP differs from static hanoi-won BMP"; exit 1; }
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--expect-at 450:h-fx-on --expect-at 450:h-hitgrid-pegs --frames-ms 800 \
		--expect-hanoi-won 1 --expect-beep-count 0 --shot $(SHOTS)/flows/fx-hitgrid-mid.bmp
	$(BIN) --scene hanoi-near-win --fx-stress 50 --theme-cycles 100 \
		--expect-hanoi-fx idle --expect-icons-pool-ok --expect-no-toast --expect-beep-count 0 \
		--shot $(SHOTS)/flows/fx-stress50-themes100.bmp
	# L3 全中断矩阵：撤销、移出 C 盘、切页离开再回、换肤、熄屏唤醒、用药提醒（含点击穿透防护）、关机层、KEY3、低电
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c --ptr tap@420:h-undo \
		--expect-at 450:h-fx-on --expect-at 600:h-fx-off --frames-ms 1200 \
		--expect-hanoi-won 0 --expect-hanoi-moves 14 --expect-hanoi-fx idle --expect-no-toast \
		--shot $(SHOTS)/flows/fx-undo-int.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c --ptr tap@400:h-c --ptr tap@560:h-a \
		--expect-at 450:h-fx-on --expect-at 750:h-fx-off --frames-ms 1200 \
		--expect-hanoi-won 0 --expect-hanoi-moves 16 --expect-hanoi-selected none --expect-no-toast \
		--shot $(SHOTS)/flows/fx-move-out-int.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--ptr tap@400:nav-home --ptr tap@650:nav-widgets --ptr tap@900:card-hanoi \
		--expect-at 600:h-fx-off --expect-at 1250:h-crown-static --expect-at 1250:h-fx-off \
		--frames-ms 1500 --expect-med-page hanoi --expect-nav-active widgets \
		--expect-hanoi-won 1 --expect-hanoi-fx idle --expect-beep-count 0 \
		--shot $(SHOTS)/flows/fx-nav-away-back.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c --act 400:7:2 \
		--expect-at 350:h-fx-on --expect-at 500:h-fx-off --expect-at 500:h-crown-static \
		--frames-ms 1100 --expect-theme graphite --expect-hanoi-won 1 --expect-hanoi-fx idle \
		--expect-beep-count 0 --shot $(SHOTS)/flows/fx-theme-int.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--act 400:92:0 --act 850:92:1 --expect-at 500:h-fx-off --expect-at 500:h-confetti-none \
		--expect-at 950:h-fx-off --expect-at 950:h-crown-static --frames-ms 1200 \
		--expect-hanoi-won 1 --expect-hanoi-fx idle --expect-beep-count 0 \
		--shot $(SHOTS)/flows/fx-screen-off-on.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--act 400:90:1 --act 1050:90:0 --ptr tap@650:h-b \
		--expect-at 600:h-med-open --expect-at 600:h-fx-off \
		--expect-at 1200:h-med-closed --expect-at 1200:h-crown-static \
		--frames-ms 1300 --expect-med-overlay closed --expect-hanoi-won 1 \
		--expect-hanoi-fx idle --expect-hanoi-moves 15 \
		--shot $(SHOTS)/flows/fx-med-reminder.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c \
		--act 400:91:1 --act 900:91:0 --expect-at 550:h-fx-off --expect-at 1000:h-crown-static \
		--frames-ms 1150 --expect-overlay closed --expect-hanoi-won 1 --expect-hanoi-fx idle \
		--shot $(SHOTS)/flows/fx-power-overlay.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c --act 400:93:0 \
		--frames-ms 1800 --expect-med-page rec --expect-rec recording --expect-hanoi-fx idle \
		--shot $(SHOTS)/flows/fx-key3-open-rec.bmp
	$(BIN) --scene hanoi-near-win --act 100:95:252 --ptr tap@20:h-b --ptr tap@170:h-c --act 500:93:0 \
		--expect-at 450:h-fx-on --expect-at 600:h-fx-off --expect-at 600:h-crown-static \
		--frames-ms 1700 --expect-med-page hanoi --expect-rec idle --expect-hanoi-won 1 \
		--expect-hanoi-fx idle --shot $(SHOTS)/flows/fx-key3-stop-toast.bmp
	$(BIN) --scene hanoi-near-win --ptr tap@20:h-b --ptr tap@170:h-c --act 400:94:10 \
		--expect-at 500:h-fx-off --expect-at 500:h-crown-static --frames-ms 1000 \
		--expect-hanoi-won 1 --expect-hanoi-fx idle --shot $(SHOTS)/flows/fx-low-bat-mid.bmp
	$(BIN) --scene hanoi-near-win --act 100:94:10 --ptr tap@20:h-b --ptr tap@170:h-c \
		--expect-at 350:h-fx-off --expect-at 350:h-crown-static --frames-ms 1000 \
		--expect-hanoi-won 1 --expect-hanoi-fx idle --expect-beep-count 0 \
		--shot $(SHOTS)/flows/fx-low-bat-prevent.bmp
	@for f in $$(ls $(SHOTS)/flows/*.bmp); do \
		sips -s format png $$f --out $${f%.bmp}.png >/dev/null || exit 1; \
	done
	@echo "操作流回归通过：$(SHOTS)/flows"
endif

run: $(BIN)
	$(BIN)

clean:
	rm -rf $(ROOT)
