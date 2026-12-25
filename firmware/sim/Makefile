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
           $(FW)/ui/touch_hold.c \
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
           $(FW)/ui/desktop/widget_icons.c \
           $(FW)/metronome/metronome_model.c $(FW)/metronome/metronome_seq.c \
           $(FW)/metronome/metronome_service.c $(FW)/metronome/metronome_runtime.c \
           $(FW)/ui/desktop/desk_metronome.c \
           $(FW)/ui/desktop/desk_pwr.c $(FW)/ui/fonts/ui_font_num36.c \
           $(FW)/sys/pwrw_model.c $(FW)/sys/pwrw_review.c $(FW)/sys/pwrw_test.c \
           $(FW)/sys/pwrw_export.c
SIM_SRCS := sim_main.c sim_backend.c sim_display.c sim_scene.c sim_keys.c \
            sim_board.c sim_freertos.c sim_pointer.c pwrw_bridge_sim.c pwrw_test_sim.c
# 2.16 桌面 sim 与 test_host 一致开启用药提醒、汉诺塔、节拍器与 W2 电源诊断宏（仅桌面分支）
FORM_CFLAGS := -I$(FW)/ui/desktop -I$(FW)/med -I$(FW)/hanoi -I$(FW)/metronome \
               -DBEECORD_HAS_MED=1 -DBEECORD_HAS_HANOI=1 -DBEECORD_HAS_METRONOME=1 \
               -DBEECORD_HAS_PWR_WIDGET=1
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
		--expect-widget-cards 4 --expect-med-page med --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-tap-icon.bmp
	$(BIN) --scene wcard-med-due --ptr tap@200:150,138 --frames-ms 800 \
		--expect-widget-cards 4 --expect-med-page med --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/wcard-tap-title.bmp
	$(BIN) --scene wcard-med-due --ptr tap@200:415,138 --frames-ms 800 \
		--expect-widget-cards 4 --expect-med-page med --expect-icons-pool-ok \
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
		--expect-theme porcelain --expect-widget-cards 4 --expect-icons-pool-ok \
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
		--expect-widget-cards 4 --expect-med-page hanoi --expect-nav-active widgets \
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
	# W5 节拍器 flows（详单见下）
	# ===== W5 节拍器（机械风）Gate 3 仿真操作流 =====
	$(BIN) --scene widgets-metronome --theme porcelain --frames-ms 800 \
		--expect-widget-cards 4 --expect-wlist-peek 48 --expect-med-page widgets --expect-nav-active widgets \
		--expect-metro-card-pill "4 拍" --expect-metro-card-big "120" --expect-metro-card-desc "首拍敲铃" \
		--expect-at 200:m-card-vis-w=56 --expect-icons-pool-ok --shot $(SHOTS)/flows/metro-list-top.bmp
	$(BIN) --scene widgets-metronome --theme classic --frames-ms 800 \
		--expect-widget-cards 4 --expect-wlist-peek 56 --expect-metro-card-pill "4 拍" --expect-icons-pool-ok \
		--shot $(SHOTS)/flows/metro-list-top-classic.bmp
	$(BIN) --scene widgets-metronome --theme graphite --frames-ms 800 \
		--expect-widget-cards 4 --expect-wlist-peek 48 --expect-icons-pool-ok --shot $(SHOTS)/flows/metro-list-graphite.bmp
	$(BIN) --scene widgets-metronome --ptr tap@100:card-metronome --frames-ms 800 \
		--expect-med-page metronome --expect-nav-active widgets --expect-metro-state stopped --expect-metro-bpm 120 \
		--expect-metro-visual --expect-icons-pool-ok --shot $(SHOTS)/flows/metro-card-enter.bmp
	$(BIN) --scene metro --ptr tap@100:m-back --frames-ms 800 \
		--expect-med-page widgets --expect-nav-active widgets --shot $(SHOTS)/flows/metro-back-btn.bmp
	$(BIN) --scene metro --ptr tap@100:m-l6 --ptr tap@300:m-bp10 --ptr tap@500:m-bp1 --ptr tap@700:m-back --frames-ms 1000 \
		--expect-med-page widgets --expect-metro-bar 6 --expect-metro-bpm 131 --expect-metro-card-pill "6 拍" \
		--expect-metro-card-big "131" --expect-at 900:m-card-vis-w=88 --shot $(SHOTS)/flows/metro-card-sync-6.bmp
	$(BIN) --scene widgets-metronome --ptr down@100:240,340 --ptr move@200:240,240 --ptr move@300:240,150 --ptr up@400 \
		--ptr tap@700:card-hanoi --frames-ms 1100 --expect-med-page hanoi --expect-nav-active widgets \
		--expect-icons-pool-ok --shot $(SHOTS)/flows/metro-list-scroll-tap-hanoi.bmp
	$(BIN) --scene metro --ptr tap@100:m-bm10 --ptr tap@300:m-bp1 --ptr tap@500:m-bp10 --frames-ms 800 \
		--expect-metro-bpm 121 --expect-metro-state stopped --expect-no-toast --expect-beep-count 0 \
		--shot $(SHOTS)/flows/metro-bpm-step.bmp
	$(BIN) --scene metro-bpm-min --ptr tap@100:m-bm10 --ptr tap@300:m-bm1 --expect-at 80:m-bpm-dis=3 \
		--frames-ms 600 --expect-metro-bpm 40 --expect-at 500:m-bpm-dis=3 --expect-no-toast --shot $(SHOTS)/flows/metro-bpm-min-dis.bmp
	$(BIN) --scene metro-bpm-max --ptr tap@100:m-bp10 --ptr tap@300:m-bp1 --expect-at 80:m-bpm-dis=12 \
		--frames-ms 600 --expect-metro-bpm 208 --expect-at 500:m-bpm-dis=12 --expect-no-toast --shot $(SHOTS)/flows/metro-bpm-max-dis.bmp
	$(BIN) --scene metro --ptr down@100:109,161 --ptr move@200:109,135 --ptr move@300:109,110 --ptr up@400 \
		--expect-at 300:m-bpm-range=40:80 --frames-ms 700 --expect-metro-bpm 51 --expect-metro-state stopped \
		--expect-no-toast --shot $(SHOTS)/flows/metro-scale-drag-up.bmp
	$(BIN) --scene metro --ptr down@100:109,110 --ptr move@200:109,150 --ptr move@300:109,190 --ptr up@400 \
		--expect-at 450:m-bpm-range=185:208 --frames-ms 700 --expect-metro-state stopped \
		--expect-no-toast --shot $(SHOTS)/flows/metro-scale-drag-down.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --ptr down@300:109,161 --ptr move@400:109,115 --ptr up@500 \
		--expect-at 250:m-run --expect-at 600:m-run --expect-at 600:m-bpm-range=40:100 --frames-ms 800 \
		--expect-metro-state running --expect-no-toast --shot $(SHOTS)/flows/metro-scale-live.bmp
	$(BIN) --scene metro --ptr tap@100:m-l0 --expect-at 250:m-dot-size=10 --expect-at 250:m-meter-active=0 \
		--frames-ms 500 --expect-metro-accent 0 --expect-metro-bar 4 --expect-metro-fb "无铃纯拍" \
		--expect-no-toast --shot $(SHOTS)/flows/metro-bell-off-tap.bmp
	$(BIN) --scene metro-bell-off --ptr tap@100:m-l2 --expect-at 250:m-dot-size=14 --expect-at 250:m-meter-active=1 \
		--frames-ms 500 --expect-metro-accent 1 --expect-metro-bar 2 --shot $(SHOTS)/flows/metro-meter-2-tap.bmp
	$(BIN) --scene metro-meter-6 --expect-at 200:m-meter-active=4 --expect-at 200:m-dot-size=14 --expect-at 200:m-dots-fit \
		--frames-ms 500 --expect-metro-bar 6 --expect-metro-visual --shot $(SHOTS)/flows/metro-6-dots-check.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --ptr tap@200:m-vol --expect-at 350:m-vol=2 --ptr tap@400:m-vol \
		--expect-at 550:m-vol=0 --ptr tap@600:m-vol --expect-at 750:m-vol=1 --frames-ms 900 \
		--expect-metro-vol 1 --expect-metro-state running --expect-no-toast --shot $(SHOTS)/flows/metro-vol-cycle.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --expect-at 200:m-hold-on --expect-at 200:m-timer-running \
		--expect-at 220:m-rod-mark --expect-at 600:m-rod-changed --ptr tap@650:m-crown --expect-at 850:m-stop \
		--expect-at 850:m-timer-paused --frames-ms 1000 --expect-metro-state stopped --expect-metro-hold off \
		--expect-at 900:m-dot-none --expect-no-toast --expect-beep-count 0 --shot $(SHOTS)/flows/metro-run-stop.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --ptr tap@200:m-bp1 --ptr tap@350:m-bp1 --ptr tap@500:m-bm10 \
		--expect-at 600:m-saves=0 --expect-at 600:m-run --ptr tap@700:m-crown --frames-ms 1200 \
		--expect-metro-state stopped --expect-metro-saves 1 --expect-metro-hold off --expect-metro-bpm 112 \
		--shot $(SHOTS)/flows/metro-nvs-coalesce.bmp
	$(BIN) --scene metro --expect-at 200:m-layout --expect-at 200:m-dot-none --frames-ms 400 \
		--expect-metro-visual --expect-metro-fb "拖刻度调速 · 首拍敲铃 · 录音时不可用" --shot $(SHOTS)/flows/metro-idle-assert.bmp
	$(BIN) --scene metro-run-accent --expect-at 200:m-dot-cur=0 --expect-at 200:m-rodx=119 \
		--frames-ms 400 --expect-metro-state running --expect-metro-timer paused --expect-metro-fb "第 1 拍，共 4 拍" --shot $(SHOTS)/flows/metro-frozen-phi0.bmp
	$(BIN) --scene metro-run-beat --expect-at 200:m-dot-cur=1 --expect-at 200:m-rodx=25 \
		--frames-ms 400 --expect-metro-state running --expect-metro-fb "第 2 拍，共 4 拍" --shot $(SHOTS)/flows/metro-frozen-phi1.bmp
	$(BIN) --scene metro-swing-mid --expect-at 200:m-dot-cur=0 --expect-at 200:m-dot-size=14 \
		--frames-ms 400 --expect-metro-state running --shot $(SHOTS)/flows/metro-frozen-phi058.bmp
	$(BIN) --scene metro-beep-off --ptr tap@100:m-crown --expect-at 300:m-stop --ptr tap@450:m-crown --expect-at 700:m-run \
		--frames-ms 900 --expect-metro-state running --expect-no-toast --shot $(SHOTS)/flows/metro-5b-scene-toggle.bmp
	$(BIN) --scene metro-interrupted-rec --expect-metro-state stopped --expect-metro-reason rec --expect-metro-bpm 128 \
		--expect-metro-fb "已停止 · 因录音中断，未自动恢复" --expect-metro-timer paused --frames-ms 600 --shot $(SHOTS)/flows/metro-int-rec-fb.bmp
	$(BIN) --scene metro-med-reminder --frames-ms 1000 --expect-med-overlay open --expect-metro-state stopped \
		--expect-metro-reason med --expect-metro-timer paused --expect-metro-hold off --shot $(SHOTS)/flows/metro-med-layer.bmp
	$(BIN) --scene metro-power-overlay --frames-ms 1000 --expect-overlay open --expect-metro-state stopped \
		--expect-metro-reason overlay --expect-metro-timer paused --shot $(SHOTS)/flows/metro-power-layer.bmp
	$(BIN) --scene metro-audio-error --expect-metro-state stopped --expect-metro-fb "音频打开失败，请重试" \
		--ptr tap@100:m-crown --expect-at 300:m-run --frames-ms 600 --expect-metro-state running \
		--expect-metro-fb "运行中" --expect-no-toast --shot $(SHOTS)/flows/metro-audio-retry-ok.bmp
	$(BIN) --scene metro-recording --ptr tap@100:m-crown --ptr tap@260:m-crown --ptr tap@420:m-crown --ptr tap@580:m-crown --ptr tap@740:m-crown --ptr tap@900:m-crown --ptr tap@1060:m-crown --ptr tap@1220:m-crown --ptr tap@1380:m-crown --ptr tap@1540:m-crown --ptr tap@1700:m-crown --ptr tap@1860:m-crown --ptr tap@2050:m-bp1 \
		--expect-at 500:m-open-cnt=0 --expect-at 1800:m-open-cnt=0 --frames-ms 2400 \
		--expect-metro-state stopped --expect-metro-opened 0 --expect-metro-bpm 121 --expect-rec recording \
		--expect-metro-fb "录音中不可使用节拍器" --expect-metro-visual --expect-no-toast --shot $(SHOTS)/flows/metro-rec-12tap-block.bmp
	$(BIN) --scene metro --act 50:99:2 --ptr tap@200:m-crown --ptr tap@350:m-crown --ptr tap@500:m-crown --ptr tap@650:m-crown --ptr tap@800:m-crown --ptr tap@950:m-crown --ptr tap@1100:m-crown --ptr tap@1250:m-crown --ptr tap@1400:m-crown --ptr tap@1550:m-crown --frames-ms 2000 \
		--expect-metro-opened 0 --expect-metro-state stopped --expect-rec paused --expect-metro-fb "录音中不可使用节拍器" \
		--expect-metro-hold off --shot $(SHOTS)/flows/metro-paused-10tap-block.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --act 250:93:0 \
		--expect-at 900:m-rec-state=1 --expect-at 900:m-stop --expect-at 900:m-reason=rec \
		--act 1100:93:0 --expect-at 1600:m-rec-state=0 --expect-at 1600:m-stop --frames-ms 1800 \
		--expect-rec idle --expect-metro-state stopped --expect-metro-reason rec --expect-metro-hold off \
		--expect-metro-fb "因录音中断" --expect-metro-timer paused --shot $(SHOTS)/flows/metro-key3-mutex-full.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --act 250:97:0 \
		--expect-at 500:m-rec-state=1 --expect-at 500:m-stop --act 700:100:0 --expect-at 1000:m-rec-state=0 \
		--frames-ms 1200 --expect-metro-state stopped --expect-metro-reason rec --expect-metro-hold off \
		--shot $(SHOTS)/flows/metro-serial-rec-mutex.bmp
	$(BIN) --scene widgets-metronome --act 50:99:1 --expect-at 400:m-stop --frames-ms 800 \
		--expect-metro-card-desc "录音中不可使用" --expect-metro-card-pill "4 拍" --expect-rec recording \
		--shot $(SHOTS)/flows/metro-card-rec-desc.bmp
	$(BIN) --scene metro --act 50:98:0 --ptr tap@100:m-crown --expect-at 300:m-run --act 400:98:1 --act 600:98:0 \
		--expect-at 500:m-run --expect-at 700:m-run --act 800:96:0 --expect-at 950:m-run --frames-ms 1100 \
		--expect-metro-state running --expect-metro-hold on --expect-no-toast --shot $(SHOTS)/flows/metro-5b-muted-beep-nopreempt.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --act 300:96:1 --expect-at 500:m-stop \
		--expect-at 500:m-reason=beep --expect-at 900:m-stop --frames-ms 1000 --expect-metro-state stopped \
		--expect-metro-fb "已停止 · 打断后未自动恢复" --expect-metro-hold off --expect-metro-timer paused \
		--shot $(SHOTS)/flows/metro-beep-preempt.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --act 300:90:1 --expect-at 650:m-stop \
		--expect-at 650:m-reason=med --act 900:90:0 --expect-at 1200:m-stop --frames-ms 1400 \
		--expect-med-overlay closed --expect-metro-state stopped --expect-metro-reason med \
		--expect-metro-fb "已停止 · 因提醒中断" --expect-metro-hold off --shot $(SHOTS)/flows/metro-med-interrupt.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run \
		--frames-ms 31000 --expect-at 30500:m-screen-off=0 --expect-metro-state running --expect-metro-hold on \
		--shot $(SHOTS)/flows/metro-keepawake-31s.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --ptr tap@600:m-crown --expect-at 800:m-stop --expect-at 800:m-hold-off \
		--frames-ms 32000 --expect-at 31800:m-screen-off=1 --expect-metro-state stopped \
		--shot $(SHOTS)/flows/metro-autooff-resumed.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --act 300:92:0 --expect-at 500:m-stop \
		--ptr tap@600:m-crown --expect-at 800:m-stop --act 900:92:1 --expect-at 1100:m-screen-off=0 \
		--frames-ms 1200 --expect-med-page metronome --expect-metro-state stopped --expect-metro-reason screen \
		--expect-metro-fb "已停止 · 因熄屏中断" --expect-metro-hold off --expect-metro-timer paused --shot $(SHOTS)/flows/metro-pwr-off-stop.bmp
	$(BIN) --scene metro-run-accent --key pwr-click --expect-at 150:m-stop --expect-at 150:m-screen-off=1 \
		--expect-metro-state stopped --expect-metro-reason screen --expect-metro-hold off --frames-ms 500 \
		--shot $(SHOTS)/flows/metro-real-pwr-key-off.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --expect-at 200:m-run --ptr tap@300:nav-home --expect-at 500:m-stop \
		--expect-at 500:m-hold-off --ptr tap@650:nav-widgets --ptr tap@900:card-metronome --frames-ms 1200 \
		--expect-med-page metronome --expect-nav-active widgets --expect-metro-state stopped --expect-metro-bpm 120 \
		--expect-metro-timer paused --shot $(SHOTS)/flows/metro-nav-away-back.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --key pwr-double --expect-at 150:m-stop --frames-ms 600 \
		--expect-med-page home --expect-metro-state stopped --expect-metro-hold off --shot $(SHOTS)/flows/metro-pwr-double-home.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --act 250:91:1 --expect-at 500:m-stop --expect-at 500:m-reason=overlay \
		--act 700:91:0 --expect-at 1000:m-stop --frames-ms 1100 --expect-overlay closed --expect-metro-state stopped \
		--expect-metro-fb "已停止 · 打断后未自动恢复" --expect-metro-timer paused --shot $(SHOTS)/flows/metro-power-open-close.bmp
	$(BIN) --scene metro --theme porcelain --ptr tap@50:m-crown --expect-at 200:m-run --act 300:7:2 --expect-at 500:m-stop \
		--expect-at 500:m-reason=overlay --act 600:7:1 --expect-at 800:m-stop --frames-ms 1000 \
		--expect-theme porcelain --expect-metro-state stopped --expect-metro-hold off --expect-metro-timer paused \
		--shot $(SHOTS)/flows/metro-theme-switch-stop.bmp
	$(BIN) --scene metro --ptr tap@50:m-crown --act 250:94:5 --expect-at 600:m-stop --expect-at 600:m-reason=overlay \
		--frames-ms 800 --expect-metro-state stopped --expect-metro-hold off --shot $(SHOTS)/flows/metro-lowbat-stop.bmp
	$(BIN) --scene metro --metro-cycles 200 --theme-cycles 100 --expect-metro-state stopped --expect-metro-timer paused \
		--expect-metro-hold off --expect-icons-pool-ok --shot $(SHOTS)/flows/metro-stress-200-t100.bmp
	$(BIN) --scene metro --act 50:92:0 --act 150:102:0 --expect-at 250:m-screen-off=1 --frames-ms 400 \
		--expect-metro-state stopped --expect-metro-opened 0 --expect-metro-reason screen \
		--expect-metro-hold off --expect-metro-timer paused --shot $(SHOTS)/flows/metro-start-blocked-screen-off.bmp
	# ===== W2 电源与诊断 Gate 3 仿真操作流（issue #35 Phase 2） =====
	# 四卡顺序（W1→节拍器→W2→汉诺塔）、第 3 卡 peek 与往返列表滚位保持
	$(BIN) --scene pwr-widgets --theme porcelain --frames-ms 800 \
		--expect-widget-cards 4 --expect-nav-active widgets \
		--expect-at 200:w2-pwr-slot-2 --expect-at 200:w2-met-slot-1 --expect-at 200:w2-hanoi-slot-3 \
		--expect-at 200:w2-card-pill=电量 --expect-at '200:w2-card-big=93%' \
		--expect-at 200:w2-card-target-pwr --expect-at 150:hitgrid-cards \
		--shot $(SHOTS)/flows/w2-list-4cards-porcelain.bmp
	$(BIN) --scene pwr-widgets --theme graphite --frames-ms 800 \
		--expect-widget-cards 4 --expect-at 200:w2-pwr-slot-2 --expect-at 200:w2-card-big=93% \
		--shot $(SHOTS)/flows/w2-list-4cards-graphite.bmp
	$(BIN) --scene pwr-home --frames-ms 300 --expect-at 200:w2-pwr-body-hit-self --expect-at 260:w2-home-fold-ok --shot $(SHOTS)/flows/w2-pwr-body-hit-self.bmp
	$(BIN) --scene pwr-home --act 100:117:80 --act 200:116:0 --frames-ms 600 \
		--expect-at 350:w2-pwr-body-scroll-kept --act 400:117:120 --act 420:116:0 \
		--expect-at 560:w2-pwr-body-scroll-kept --expect-at 580:w2-page-pwr \
		--shot $(SHOTS)/flows/w2-pwr-body-scroll-kept.bmp
	$(BIN) --scene pwr-widgets --act 100:114:70 --act 300:111:0 --ptr tap@500:card-power \
		--expect-at 750:w2-page-pwr --expect-at 750:w2-refresh-req \
		--ptr tap@950:pwr-back --expect-at 1200:w2-page-widgets \
		--expect-at 1250:w2-list-scroll-kept --frames-ms 1350 --expect-med-page widgets --shot $(SHOTS)/flows/w2-extra-01.bmp
	# 三态与低电切换实时刷新贴纸卡（真实 pwrw_card_build 与卡签名脏检查）
	$(BIN) --scene pwr-widgets --act 150:105:1 --expect-at 300:w2-card-pill=充电 \
		--expect-at '300:w2-card-desc=4.14 V' --act 450:105:2 --expect-at 600:w2-card-pill=USB \
		--expect-at 600:w2-card-desc=满充停充 --act 750:105:0 --expect-at 900:w2-card-pill=电量 \
		--expect-at 900:w2-card-desc=已用电池 --act 1050:112:12 --expect-at 1200:w2-card-pill=低电 \
		--expect-at '1200:w2-card-big=12%' --frames-ms 1300 --expect-med-page widgets --shot $(SHOTS)/flows/w2-extra-02.bmp
	# 未读复盘卡 → 复盘详情 → 知道了 → 模拟重启不再弹且 NVS 已写 → 新复盘再提醒
	$(BIN) --scene pwr-widgets-incident --expect-at 100:w2-card-target-review \
		--expect-at 100:w2-unread=1 --ptr tap@200:card-power --expect-at 450:w2-page-review \
		--expect-at 450:w2-review-btns-fit --ptr tap@600:pwr-review-ack \
		--expect-at 850:w2-page-pwr --expect-at 850:w2-unread=0 --expect-at 850:w2-ack-nvs-wrote \
		--expect-at 850:w2-nvs-ack-eq-seq --act 1050:108:0 --expect-at 1200:w2-unread=0 \
		--act 1350:107:1 --expect-at 1500:w2-unread=1 --frames-ms 1600 --expect-nav-active widgets --shot $(SHOTS)/flows/w2-extra-03.bmp
	# 电源主页折叠几何硬断言（首屏按钮/健康卡/提示条全在折叠线上方）与下滑点 USB 行进复盘
	$(BIN) --scene pwr-home --theme porcelain --expect-at 150:w2-home-fold-ok \
		--expect-at 150:w2-home-test-en --ptr tap@300:pwr-scroll-hint --expect-at 550:w2-page-pwr \
		--ptr tap@750:pwr-boot-2 --expect-at 1000:w2-page-review \
		--expect-at '1050:w2-review-title=上次由 USB 主机侧触发重启' \
		--frames-ms 1150 --expect-med-page pwr-review --expect-nav-active widgets --shot $(SHOTS)/flows/w2-extra-04.bmp
	$(BIN) --scene pwr-home --theme graphite --expect-at 200:w2-home-fold-ok --frames-ms 500 \
		--expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-05.bmp
	$(BIN) --scene pwr-low --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis \
		--frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-06.bmp
	$(BIN) --scene pwr-charging --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-en \
		--frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-07.bmp
	$(BIN) --scene pwr-low --theme graphite --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-low-graphite.bmp
	$(BIN) --scene pwr-charging --theme graphite --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-en --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-charging-graphite.bmp
	$(BIN) --scene pwr-usb-full --theme graphite --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-usb-full-graphite.bmp
	$(BIN) --scene pwr-unknown --theme graphite --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-unknown-graphite.bmp
	$(BIN) --scene pwr-health-recovered --theme graphite --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-health-recovered-graphite.bmp
	$(BIN) --scene pwr-health-fail --theme graphite --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-fold-pwr-health-fail-graphite.bmp
	$(BIN) --scene pwr-usb-full --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-08.bmp
	$(BIN) --scene pwr-unknown --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis \
		--frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-09.bmp
	$(BIN) --scene pwr-health-recovered --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-10.bmp
	$(BIN) --scene pwr-health-fail --expect-at 200:w2-home-fold-ok --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-extra-11.bmp
	$(BIN) --scene pwr-health-bus-recovered --theme porcelain --expect-at 200:w2-home-fold-ok --expect-at 200:w2-health-i2c-recovered --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-health-bus-recovered-porcelain.bmp
	$(BIN) --scene pwr-health-bus-recovered --theme graphite --expect-at 200:w2-home-fold-ok --expect-at 200:w2-health-i2c-recovered --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-health-bus-recovered-graphite.bmp
	$(BIN) --scene pwr-health-bus-recovered --theme classic --expect-at 200:w2-home-fold-ok --expect-at 200:w2-health-i2c-recovered --frames-ms 500 --shot $(SHOTS)/flows/w2-health-bus-recovered-classic.bmp
	$(BIN) --scene pwr-health-fail --theme porcelain --expect-at 200:w2-home-fold-ok --expect-at 200:w2-health-fail-banner --frames-ms 500 --expect-med-page pwr --shot $(SHOTS)/flows/w2-health-fail-banner-porcelain.bmp
	# 优先级 1：未读复盘与体检同时存在时卡优先显示体检并进入体检运行视图
	$(BIN) --scene pwr-widgets-incident --act 150:106:300 --expect-at 350:w2-card-pill=体检 \
		--expect-at 350:w2-card-target-test --ptr tap@500:card-power --expect-at 800:w2-page-test \
		--expect-at 800:w2-test-view=running --frames-ms 900 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-12.bmp
	# 双入口导出：设置来源返回设置并高亮设置；电源来源切脱敏、实时导出到完成、完成回电源
	$(BIN) --scene pwr-settings-entry --ptr tap@250:settings-diag-export --expect-at 550:w2-page-export \
		--expect-at 550:w2-nav-settings --expect-at 550:w2-exp-stage=confirm \
		--expect-at 550:w2-exp-btn-fit --ptr tap@750:pwr-back --expect-at 1000:w2-page-settings \
		--frames-ms 1100 --expect-med-page settings --expect-nav-active settings --shot $(SHOTS)/flows/w2-extra-13.bmp
	$(BIN) --scene pwr-home --ptr tap@150:pwr-open-export --expect-at 450:w2-page-export \
		--expect-at 450:w2-nav-widgets --expect-at 450:w2-redact=1 --ptr tap@600:pwr-exp-redact \
		--expect-at 800:w2-redact=0 --ptr tap@1000:pwr-exp-start --expect-at 1150:w2-exp-stage=running \
		--expect-at 2750:w2-exp-stage=done --expect-at 2750:w2-exp-btn-fit \
		--ptr tap@2900:pwr-exp-finish --expect-at 3150:w2-page-pwr --frames-ms 3250 \
		--expect-med-page pwr --expect-nav-active widgets --shot $(SHOTS)/flows/w2-extra-14.bmp
	# 导出取消防回跳、partial 如实展示与再导一份回确认页
	$(BIN) --scene pwr-home --ptr tap@150:pwr-open-export --ptr tap@500:pwr-exp-start \
		--expect-at 700:w2-exp-stage=running --ptr tap@850:pwr-exp-cancel \
		--expect-at 1100:w2-exp-stage=confirm --expect-at 1100:w2-exp-start-en --frames-ms 1200 --shot $(SHOTS)/flows/w2-extra-15.bmp
	$(BIN) --scene pwr-export-confirm --act 100:113:0 --ptr tap@250:pwr-exp-start \
		--expect-at 2000:w2-exp-stage=partial --expect-at 2000:w2-exp-btn-fit \
		--ptr tap@2150:pwr-exp-again --expect-at 2400:w2-exp-stage=confirm --frames-ms 2500 --shot $(SHOTS)/flows/w2-extra-16.bmp
	# 导出互斥门禁（无卡 / 录音中）
	$(BIN) --scene pwr-export-nocard --expect-at 200:w2-exp-start-dis --expect-at 200:w2-exp-btn-fit \
		--frames-ms 500 --expect-med-page pwr-export --shot $(SHOTS)/flows/w2-extra-17.bmp
	$(BIN) --scene pwr-export-rec --expect-at 200:w2-exp-start-dis --expect-at 200:w2-exp-btn-fit \
		--frames-ms 500 --expect-med-page pwr-export --shot $(SHOTS)/flows/w2-extra-18.bmp
	# 体检时长选择、门禁阻断、运行视图、「报告 → 再测一次 → 上次体检报告行 → 回看报告」闭环
	$(BIN) --scene pwr-test-intro --expect-at 100:w2-test-btn-fit --expect-at 100:w2-test-last-visible \
		--ptr tap@200:pwr-dur-20 --expect-at 400:w2-test-dur=20 --ptr tap@550:pwr-test-last \
		--expect-at 800:w2-test-view=report --expect-at 800:w2-test-btn-fit \
		--ptr tap@950:pwr-test-again --expect-at 1200:w2-test-view=intro \
		--expect-at '1250:w2-last-slope=-1.10 mV/min' --frames-ms 1350 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-19.bmp
	$(BIN) --scene pwr-test-need-unplug --expect-at 200:w2-test-start-dis --expect-at 200:w2-test-btn-fit \
		--frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-20.bmp
	$(BIN) --scene pwr-test-rec-block --expect-at 200:w2-test-start-dis --expect-at 200:w2-test-btn-fit \
		--frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-21.bmp
	$(BIN) --scene pwr-test-running --expect-at 200:w2-test-view=running --expect-at 200:w2-test-btn-fit \
		--ptr tap@350:pwr-test-finish --expect-at 600:w2-test-view=report --expect-at 600:w2-test-btn-fit \
		--frames-ms 700 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-22.bmp
	$(BIN) --scene pwr-test-done --expect-at 200:w2-test-btn-fit --frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-23.bmp
	$(BIN) --scene pwr-test-done-lit --expect-at 200:w2-test-btn-fit --frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-24.bmp
	$(BIN) --scene pwr-test-stop-med --expect-at 200:w2-test-btn-fit --frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-25.bmp
	$(BIN) --scene pwr-test-stop-usb --expect-at 200:w2-test-btn-fit --frames-ms 500 --expect-med-page pwr-test --shot $(SHOTS)/flows/w2-extra-26.bmp
	# 四类复盘详情页双按钮折叠线上方硬断言（双主题）
	$(BIN) --scene pwr-review-loss --theme porcelain --expect-at 200:w2-review-btns-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-extra-27.bmp
	$(BIN) --scene pwr-review-lowvolt --theme graphite --expect-at 200:w2-review-btns-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-extra-28.bmp
	$(BIN) --scene pwr-review-panic --theme porcelain --expect-at 200:w2-review-btns-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-extra-29.bmp
	$(BIN) --scene pwr-review-usb --theme graphite --expect-at 200:w2-review-btns-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-extra-30.bmp
	# W2 Phase 3 体检后端闭环：开始测试 -> 离页后台继续且卡优先级 1 -> 点卡回 running -> 取消删除回 intro
	$(BIN) --scene pwr-test-intro --ptr tap@200:pwr-test-start --expect-at 500:w2-test-view=running \
		--ptr tap@700:nav-widgets --expect-at 1000:w2-page-widgets --expect-at 1000:w2-card-pill=体检 \
		--expect-at 1000:w2-card-target-test --ptr tap@1200:card-power --expect-at 1500:w2-page-test \
		--expect-at 1500:w2-test-view=running --ptr tap@1700:pwr-test-cancel \
		--expect-at 2050:w2-test-view=intro --frames-ms 2150 --expect-med-page pwr-test \
		--shot $(SHOTS)/flows/w2-test-start-card-cancel.bmp
	# 体检运行与导出互斥 + 再进体检恢复 running + 提前结束出报告 + 完成回电源主页
	$(BIN) --scene pwr-home --ptr tap@150:pwr-open-test --expect-at 450:w2-page-test \
		--expect-at 450:w2-test-view=intro --ptr tap@600:pwr-test-start --expect-at 900:w2-test-view=running \
		--ptr tap@1050:pwr-back --expect-at 1350:w2-page-pwr --ptr tap@1500:pwr-open-export \
		--expect-at 1800:w2-page-export --expect-at 1800:w2-exp-start-dis --expect-at 1800:w2-exp-btn-fit \
		--ptr tap@1950:pwr-back --expect-at 2250:w2-page-pwr --ptr tap@2400:pwr-open-test \
		--expect-at 2700:w2-test-view=running --ptr tap@2850:pwr-test-finish \
		--expect-at 3200:w2-test-view=report --expect-at 3200:w2-test-btn-fit \
		--ptr tap@3350:pwr-test-done --expect-at 3650:w2-page-pwr --frames-ms 3750 \
		--expect-med-page pwr --shot $(SHOTS)/flows/w2-test-exp-mutex-report.bmp
	# 上次未完成（孤儿 CSV）诚实提示：提示显示、不阻断开始、开始按钮在折叠线上方
	$(BIN) --scene pwr-test-intro --act 150:115:1 --expect-at 350:w2-test-incomplete=1 \
		--expect-at 350:w2-test-start-fit --expect-at 350:w2-test-start-en --frames-ms 500 \
		--expect-med-page pwr-test --shot $(SHOTS)/flows/w2-test-orphan-hint.bmp
	# W2 classic 主题折叠线与按钮几何回归（三主题全覆盖）
	$(BIN) --scene pwr-home --theme classic --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-en --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-home-fold.bmp
	$(BIN) --scene pwr-low --theme classic --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-low-fold.bmp
	$(BIN) --scene pwr-charging --theme classic --expect-at 200:w2-home-fold-ok --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-charging-fold.bmp
	$(BIN) --scene pwr-usb-full --theme classic --expect-at 200:w2-home-fold-ok --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-usbfull-fold.bmp
	$(BIN) --scene pwr-unknown --theme classic --expect-at 200:w2-home-fold-ok --expect-at 200:w2-home-test-dis --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-unknown-fold.bmp
	$(BIN) --scene pwr-health-recovered --theme classic --expect-at 200:w2-home-fold-ok --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-recovered-fold.bmp
	$(BIN) --scene pwr-health-fail --theme classic --expect-at 200:w2-home-fold-ok --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-fail-fold.bmp
	$(BIN) --scene pwr-review-loss --theme classic --expect-at 200:w2-review-btns-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-review-fit.bmp
	$(BIN) --scene pwr-test-intro --theme classic --expect-at 200:w2-test-btn-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-test-intro-fit.bmp
	$(BIN) --scene pwr-test-done --theme classic --expect-at 200:w2-test-btn-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-test-done-fit.bmp
	$(BIN) --scene pwr-export-confirm --theme classic --expect-at 200:w2-exp-btn-fit --frames-ms 500 --shot $(SHOTS)/flows/w2-classic-export-fit.bmp
	@for f in $$(ls $(SHOTS)/flows/*.bmp); do \
		sips -s format png $$f --out $${f%.bmp}.png >/dev/null || exit 1; \
	done
	@echo "操作流回归通过：$(SHOTS)/flows"
endif

run: $(BIN)
	$(BIN)

clean:
	rm -rf $(ROOT)
