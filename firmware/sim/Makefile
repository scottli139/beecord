# Beecord 2.16 桌面宿主仿真（firmware/sim/Makefile）。
# 运行真实固件 C 页面（main/ui/desktop/）+ 真实字体 + LVGL 9.6 软件渲染；
# 假后端注入 RTC/电量/存储/录音/BLE/文件列表状态（不触碰真实录音库与 TF 卡）。
#
# 常用目标：
#   make            构建 build/ui_sim（交互 + 无头双模式）
#   make scenes     无头渲染全部 29 个已确认场景 → BMP + PNG（build/shots/）
#   make run        交互模式（SDL 窗口，鼠标触摸 + 键盘语义键）
#   make clean

CC      := clang
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS   := $(shell pkg-config --libs sdl2)

LVGL := ../managed_components/lvgl__lvgl
FW   := ../main
ROOT := ../../build/sim-2.16
OBJ  := $(ROOT)/obj
SHOTS := $(ROOT)/shots

# 固件/仿真源码：零警告门禁（与 test_host 一致）
CFLAGS  := -std=c11 -Wall -Wextra -Werror -g -O1 \
           -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
           -I. -Istubs -I$(FW) -I$(FW)/ui -I$(FW)/ui/desktop -I$(FW)/sys \
           -I$(FW)/audio -I$(FW)/storage -I$(FW)/ble -I$(FW)/proto \
           -I$(LVGL) $(SDL_CFLAGS)
# LVGL 三方源码：按原样构建，不套用本项目警告门禁
LVGL_CFLAGS := -std=c11 -O1 -w \
           -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
           -I. -I$(LVGL) $(SDL_CFLAGS)

# 头文件依赖跟踪（-MMD -MP）：头文件变更后增量构建自动重编受影响对象，
# 避免沿用旧页面；lv_conf.h 变更经 LVGL 对象的 .d 同样触发重编
DEPFLAGS := -MMD -MP

FW_SRCS := $(FW)/ui/theme.c $(FW)/ui/device_model.c $(FW)/ui/ui_format.c \
           $(FW)/ui/ui_toast.c $(FW)/ui/screen_pwr.c $(FW)/ui/ui_rec.c \
           $(FW)/ui/desktop/desk_task.c $(FW)/ui/desktop/desk_shell.c \
           $(FW)/ui/desktop/desk_home.c $(FW)/ui/desktop/desk_list.c \
           $(FW)/ui/desktop/desk_sync.c $(FW)/ui/desktop/desk_settings.c \
           $(FW)/ui/desktop/desk_rec.c $(FW)/ui/desktop/desk_overlay.c \
           $(FW)/ui/desktop/desk_model.c $(FW)/ui/desktop/desk_icons.c \
           $(FW)/ui/fonts/ui_font_cjk10.c $(FW)/ui/fonts/ui_font_cjk11.c \
           $(FW)/ui/fonts/ui_font_cjk12.c $(FW)/ui/fonts/ui_font_cjk13.c \
           $(FW)/ui/fonts/ui_font_cjk13b.c $(FW)/ui/fonts/ui_font_cjk14.c \
           $(FW)/ui/fonts/ui_font_cjk15b.c $(FW)/ui/fonts/ui_font_cjk18b.c \
           $(FW)/ui/fonts/ui_font_brand25.c \
           $(FW)/ui/fonts/ui_font_num56.c $(FW)/ui/fonts/ui_font_num64.c \
           $(FW)/sys/rtc.c

SIM_SRCS := sim_main.c sim_backend.c sim_display.c sim_scene.c sim_keys.c \
            sim_board.c sim_freertos.c

LVGL_SRCS := $(shell find $(LVGL)/src -name '*.c')

FW_OBJS  := $(patsubst %.c,$(OBJ)/fw/%.o,$(FW_SRCS))
SIM_OBJS := $(patsubst %.c,$(OBJ)/sim/%.o,$(SIM_SRCS))
LVGL_OBJS := $(patsubst $(LVGL)/src/%.c,$(OBJ)/lvgl/%.o,$(LVGL_SRCS))

BIN := $(ROOT)/ui_sim

.PHONY: all scenes run clean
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

run: $(BIN)
	$(BIN)

clean:
	rm -rf $(ROOT)
