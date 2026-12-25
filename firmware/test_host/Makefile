# BuzzLink 协议层宿主单测：直接编译 ../main/proto 与 ../main/audio 源码（路径引用，不复制），零三方依赖。
# 本机默认 clang（macOS）；CI 用 `make CC=gcc`（ubuntu）做双编译器零警告门禁。
CC     := clang
CFLAGS := -std=c11 -Wall -Wextra -Werror -g
# 宿主单测模拟 2.16 目标构建（BEECORD_HAS_MED 定义开启 MED_* 协议与 med/ 源）；
# 2.06 的隔离由固件构建（CMake 仅 2.16 分支定义该宏）与目标构建复核保证。
CFLAGS += -DBEECORD_HAS_MED=1
PROTO  := ../main/proto
AUDIO  := ../main/audio
BLE    := ../main/ble
STORAGE := ../main/storage
SYS := ../main/sys
OTA := ../main/ota
MED := ../main/med
METRO := ../main/metronome
HANOI := ../main/hanoi
BUILD  := build

# 会话向量回放（TESTING.md §3）：JSON 或转换脚本变更时 make 自动重新生成 C 表
VECTOR_JSON := ../../apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/basic-session.json
VECTOR_TOOL := ../../tools/vector2c.py
GENERATED   := generated
VECTOR_SRC  := $(GENERATED)/vectors_basic_session.c
VECTOR_HDR  := $(GENERATED)/vectors_basic_session.h
DELETE_VECTOR_JSON := ../../apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/delete-session.json
DELETE_VECTOR_SRC  := $(GENERATED)/vectors_delete_session.c
DELETE_VECTOR_HDR  := $(GENERATED)/vectors_delete_session.h
FW_VECTOR_JSON := ../../apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/firmware-update-session.json
FW_VECTOR_SRC  := $(GENERATED)/vectors_firmware_update_session.c
FW_VECTOR_HDR  := $(GENERATED)/vectors_firmware_update_session.h
MED_VECTOR_JSON := ../../apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/med-session.json
MED_VECTOR_SRC  := $(GENERATED)/vectors_med_session.c
MED_VECTOR_HDR  := $(GENERATED)/vectors_med_session.h
MED_MODEL_JSON  := ../../apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/med-model-vectors.json
MED_MODEL_TOOL  := ../../tools/med_vectors2c.py
MED_MODEL_SRC   := $(GENERATED)/med_model_vectors.c
MED_MODEL_HDR   := $(GENERATED)/med_model_vectors.h

# Ogg 端到端对拍：测试落盘 .ogg 后由独立 Python 校验器复核（坏页文件必须被拒）
OGG_CHECK := ../../tools/ogg_check.py

# libopus roundtrip（M3 rec_pipe）：pkg-config 检测宿主 libopus，有才编入 test_rec_pipe；
# 无库则跳过并打印醒目提示（CI 已装 libopus-dev，不允许静默跳过）
OPUS_CFLAGS := $(shell pkg-config --cflags opus 2>/dev/null)
OPUS_LIBS   := $(shell pkg-config --libs opus 2>/dev/null)
HAVE_OPUS   := $(shell pkg-config --exists opus > /dev/null 2>&1 && echo 1)
PIPE_SRCS   := $(AUDIO)/opus_enc.c $(AUDIO)/rec_pipe.c
PIPE_HDRS   := $(AUDIO)/opus_enc.h $(AUDIO)/rec_pipe.h

SRCS := $(PROTO)/crc16.c $(PROTO)/buzz_proto.c $(PROTO)/buzz_reasm.c $(AUDIO)/ogg_writer.c $(AUDIO)/wav_writer.c $(AUDIO)/rec_meta.c $(SYS)/rtc.c $(BLE)/buzz_server.c $(STORAGE)/file_index.c $(VECTOR_SRC) $(DELETE_VECTOR_SRC) $(FW_VECTOR_SRC) $(MED_VECTOR_SRC)
HDRS := $(PROTO)/crc16.h $(PROTO)/buzz_proto.h $(PROTO)/buzz_reasm.h $(AUDIO)/ogg_writer.h $(AUDIO)/wav_writer.h $(AUDIO)/rec_meta.h $(SYS)/rtc.h $(BLE)/buzz_server.h $(STORAGE)/file_index.h $(VECTOR_HDR) $(DELETE_VECTOR_HDR) $(FW_VECTOR_HDR) $(MED_VECTOR_HDR) test.h
TESTS := test_crc16 test_frame test_reasm test_vector_replay test_ogg_writer test_wav_writer test_rec_meta test_server test_file_index test_dl test_keyd test_beep test_rec_meter test_rec_journal test_settings test_sync_marks test_diag_history test_diag_power test_power test_power_guard test_rec_intent test_rtc test_device_model test_ble_policy test_fw_update test_fw_image test_fw_bridge test_fw_health_policy test_ui_format test_buzz_sdcard_format test_audio_lifecycle test_lpm_policy test_med_model test_med_store test_med_proto test_med_store_esp test_med_service test_hanoi_model test_orient_policy test_metronome_model test_metronome_service test_pwrw_review test_pwrw_model test_pwrw_test test_pwrw_export test_pwrw_log_ring test_pwrw_test_esp test_touch_hold

ifeq ($(HAVE_OPUS),1)
TESTS += test_rec_pipe
endif

FONT_CHECK := ../tools/check_font_charset.py

.PHONY: test clean fontcheck widget_icon_check
fontcheck:
	python3 $(FONT_CHECK)

widget_icon_check:
	python3 ../tools/check_widget_icons.py

test: $(TESTS) fontcheck widget_icon_check
	@for t in $(TESTS); do ./$(BUILD)/$$t || exit 1; done
	@echo "--- ogg_check 对拍 ---"
	python3 $(OGG_CHECK) $(BUILD)/test_e2e.ogg
ifeq ($(HAVE_OPUS),1)
	python3 $(OGG_CHECK) $(BUILD)/test_pipe.ogg
else
	@echo "!!! pkg-config 未找到 libopus：test_rec_pipe 已跳过（CI 已装 libopus-dev，不会走到这里）!!!"
endif
	@if python3 $(OGG_CHECK) $(BUILD)/test_bad_page.ogg > /dev/null 2>&1; then \
		echo "反向验证失败：坏页通过校验"; exit 1; \
	else \
		echo "反向验证通过：坏页被正确拒绝"; \
	fi
	@python3 verify_pwrw_samples.py $(BUILD)

# keyd/beep（M5.2）：纯逻辑单测，仅链各自 sys 源码，独立显式规则
test_keyd: test_keyd.c $(SYS)/keyd.c $(SYS)/keyd.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/keyd.c

test_beep: test_beep.c $(SYS)/beep.c $(SYS)/beep.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/beep.c

test_hanoi_model: test_hanoi_model.c $(HANOI)/hanoi_model.c $(HANOI)/hanoi_model.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(HANOI) -o $(BUILD)/$@ $< $(HANOI)/hanoi_model.c

METRO_CORE_SRCS := $(METRO)/metronome_model.c $(METRO)/metronome_seq.c $(METRO)/metronome_service.c
METRO_CORE_HDRS := $(METRO)/metronome_model.h $(METRO)/metronome_seq.h $(METRO)/metronome_service.h

test_metronome_model: test_metronome_model.c $(METRO)/metronome_model.c $(METRO)/metronome_seq.c $(METRO_CORE_HDRS) test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(METRO) -o $(BUILD)/$@ test_metronome_model.c $(METRO)/metronome_model.c $(METRO)/metronome_seq.c -lm

test_metronome_service: test_metronome_service.c $(METRO_CORE_SRCS) $(METRO_CORE_HDRS) test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(METRO) -o $(BUILD)/$@ test_metronome_service.c $(METRO_CORE_SRCS) -lm

# rec_meter（M5.3）：电平算法，仅链自身（-lm 数学库）
test_rec_meter: test_rec_meter.c $(AUDIO)/rec_meter.c $(AUDIO)/rec_meter.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(AUDIO) -o $(BUILD)/$@ $< $(AUDIO)/rec_meter.c -lm

# rec_journal（M5.3）：序列化/恢复决策纯逻辑，依赖 proto/crc16
test_rec_journal: test_rec_journal.c $(AUDIO)/rec_journal.c $(AUDIO)/rec_journal.h $(PROTO)/crc16.c test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(AUDIO) -I$(PROTO) -o $(BUILD)/$@ $< $(AUDIO)/rec_journal.c $(PROTO)/crc16.c

# settings / sync_marks（M5.4）：设置框架与已同步标记纯逻辑（存储回调注入；settings 校验用 sqrtf，Linux 需 -lm）
test_settings: test_settings.c $(SYS)/settings.c $(SYS)/settings.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/settings.c -lm

test_sync_marks: test_sync_marks.c $(SYS)/sync_marks.c $(SYS)/sync_marks.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/sync_marks.c

test_diag_history: test_diag_history.c $(SYS)/diag_history.c $(SYS)/diag_history.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/diag_history.c

test_diag_power: test_diag_power.c $(SYS)/diag_power.c $(SYS)/diag_power.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/diag_power.c

UI := ../main/ui
test_device_model: test_device_model.c $(UI)/device_model.c $(UI)/device_model.h $(BLE)/buzz_ble_policy.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -pthread -I$(UI) -I$(BLE) -o $(BUILD)/$@ $< $(UI)/device_model.c -pthread

# ui_format（桌面/手表共享格式化）：纯逻辑，仅链自身
test_ui_format: test_ui_format.c $(UI)/ui_format.c $(UI)/ui_format.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(UI) -o $(BUILD)/$@ $< $(UI)/ui_format.c

test_ble_policy: test_ble_policy.c $(BLE)/buzz_ble_policy.c $(BLE)/buzz_ble_policy.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(BLE) -o $(BUILD)/$@ $< $(BLE)/buzz_ble_policy.c

# fw_update：直接编译真实 OTA 状态机；Flash、签名、供电和恢复均由宿主 mock 注入
test_fw_update: test_fw_update.c $(OTA)/fw_update.c $(OTA)/fw_update.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(OTA) -o $(BUILD)/$@ $< $(OTA)/fw_update.c

test_fw_image: test_fw_image.c $(OTA)/fw_image.c $(OTA)/fw_image.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(OTA) -o $(BUILD)/$@ $< $(OTA)/fw_image.c

test_fw_health_policy: test_fw_health_policy.c $(OTA)/fw_health_policy.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(OTA) -o $(BUILD)/$@ $<

test_fw_bridge: test_fw_bridge.c $(OTA)/buzz_fw.c $(OTA)/buzz_fw.h $(OTA)/fw_update.c $(OTA)/fw_update.h $(OTA)/fw_update_esp.h $(SRCS) test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Istubs -I../main -I$(OTA) -I$(PROTO) -I$(AUDIO) -I$(BLE) -I$(STORAGE) -I$(SYS) -I$(GENERATED) \
	    -o $(BUILD)/$@ $< $(OTA)/buzz_fw.c $(OTA)/fw_update.c $(SRCS)

# buzz_dl：直接编译真实下载状态机；BLE/录音/同步标记与 ESP 日志/时钟由宿主 mock 注入
test_dl: test_dl.c $(BLE)/buzz_dl.c $(BLE)/buzz_dl.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Istubs -I../main -I$(PROTO) -I$(AUDIO) -I$(BLE) -I$(STORAGE) -I$(SYS) \
	    -o $(BUILD)/$@ $< $(BLE)/buzz_dl.c

# buzz_sdcard_format：直接编译真实存储格式化边界；板级挂载与 IDF VFS 格式化由宿主
# mock 注入（防 2.16 手动格式化"已挂载直接拒绝"回归）
test_buzz_sdcard_format: test_buzz_sdcard_format.c $(STORAGE)/buzz_sdcard.c $(STORAGE)/buzz_sdcard.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Istubs -I$(STORAGE) -I$(AUDIO) -I$(PROTO) -I$(SYS) \
	    -o $(BUILD)/$@ $< $(STORAGE)/buzz_sdcard.c

# PR0 音频实例生命周期：真实 buzz_audio.c/beep_play.c 源码 + esp_codec_dev/BSP/FreeRTOS 故障注入桩
test_audio_lifecycle: test_audio_lifecycle.c $(AUDIO)/buzz_audio.c $(AUDIO)/buzz_audio.h $(SYS)/beep_play.c $(SYS)/beep_play.h $(SYS)/beep.c test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Istubs -I$(AUDIO) -I$(SYS) -o $(BUILD)/$@ $< \
	    $(AUDIO)/buzz_audio.c $(SYS)/beep_play.c $(SYS)/beep.c stubs/freertos_stubs.c -lm

# 熄屏电源策略纯逻辑 FSM（LOW_POWER_PLAN.md §5）：零 ESP 依赖直接编译
test_lpm_policy: test_lpm_policy.c $(SYS)/lpm_policy.c $(SYS)/lpm_policy.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/lpm_policy.c

# 屏幕 0°/180° 姿态判定纯逻辑（自动迟滞去抖、手动锁定、轴向映射）：零 ESP 依赖直接编译
test_orient_policy: test_orient_policy.c $(SYS)/orient_policy.c $(SYS)/orient_policy.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/orient_policy.c

# power（M5.4 二阶段）：电量平滑/低电阈值纯逻辑（-lm 数学库）
test_power: test_power.c $(SYS)/power.c $(SYS)/power.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/power.c -lm

test_power_guard: test_power_guard.c $(SYS)/power_guard.c $(SYS)/power_guard.h $(SYS)/power.c $(SYS)/power.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/power_guard.c $(SYS)/power.c -lm

test_rec_intent: test_rec_intent.c $(SYS)/rec_intent.c $(SYS)/rec_intent.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/rec_intent.c

# rtc（M5.4 三阶段，v0.2 TIME_SET）：BCD/日历/epoch+时区换算纯逻辑；
# json i64 用例链 buzz_server.c（宿主全量 SRCS 已含）
test_rtc: test_rtc.c $(SYS)/rtc.c $(SYS)/rtc.h $(BLE)/buzz_server.c test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -I$(BLE) -I$(PROTO) -o $(BUILD)/$@ $< $(SYS)/rtc.c $(BLE)/buzz_server.c $(PROTO)/crc16.c $(PROTO)/buzz_proto.c $(PROTO)/buzz_reasm.c $(AUDIO)/ogg_writer.c $(AUDIO)/wav_writer.c

# med_model（W1 T1.4）：用药模型纯逻辑（校验/occurrence/聚合/合并全序/提醒状态机/摘要）；
# 摘要与合并向量与 Swift 共享（med-model-vectors.json → med_model_vectors.c）；
# 向量中的 plan JSON 经 med_proto_parse_plan_json 解析，故一并链入编解码源。
test_med_model: test_med_model.c $(MED)/med_model.c $(MED)/med_model.h $(MED)/med_proto.c $(MED)/med_store.c $(PROTO)/med_json.c $(PROTO)/crc16.c $(MED_MODEL_SRC) $(MED_MODEL_HDR) test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(MED) -I$(PROTO) -I$(GENERATED) -o $(BUILD)/$@ $< $(MED)/med_model.c $(MED)/med_proto.c $(MED)/med_store.c $(PROTO)/med_json.c $(PROTO)/crc16.c $(MED_MODEL_SRC)

# med_store（W1 T1.4）：硬件无关存储编码/事务/淘汰/确认水位（内存回调注入）
test_med_store: test_med_store.c $(MED)/med_store.c $(MED)/med_store.h $(MED)/med_model.c $(MED)/med_model.h $(PROTO)/crc16.c $(PROTO)/crc16.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(MED) -I$(PROTO) -o $(BUILD)/$@ $< $(MED)/med_store.c $(MED)/med_model.c $(PROTO)/crc16.c

# med_proto（W1 T1.4）：MED_* 全部命令编解码（med_json/med_store/med_model）
test_med_proto: test_med_proto.c $(MED)/med_proto.c $(MED)/med_proto.h $(MED)/med_store.c $(MED)/med_store.h $(MED)/med_model.c $(MED)/med_model.h $(PROTO)/med_json.c $(PROTO)/med_json.h $(PROTO)/crc16.c $(PROTO)/crc16.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(MED) -I$(PROTO) -o $(BUILD)/$@ $< $(MED)/med_proto.c $(MED)/med_store.c $(MED)/med_model.c $(PROTO)/med_json.c $(PROTO)/crc16.c

# med_service（W1 T2.2）：服务状态机/延迟落盘/时间护栏（注入时钟与存储）
test_med_service: test_med_service.c $(MED)/med_service.c $(MED)/med_service.h $(MED)/med_proto.c $(MED)/med_store.c $(MED)/med_model.c $(MED)/med_snapshot.h $(PROTO)/med_json.c $(PROTO)/crc16.c $(SYS)/rtc.c $(SYS)/rtc.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(MED) -I$(PROTO) -I$(SYS) -o $(BUILD)/$@ $< $(MED)/med_service.c $(MED)/med_proto.c $(MED)/med_store.c $(MED)/med_model.c $(PROTO)/med_json.c $(PROTO)/crc16.c $(SYS)/rtc.c

# med_store_esp（W1 T2.1）：NVS 适配器（stubs/nvs.h 声明 + 测试内假 NVS 实现）
test_med_store_esp: test_med_store_esp.c $(MED)/med_store_esp.c $(MED)/med_store_esp.h $(MED)/med_store.c $(MED)/med_store.h $(MED)/med_model.c $(MED)/med_model.h $(PROTO)/crc16.c $(PROTO)/crc16.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Istubs -I$(MED) -I$(PROTO) -o $(BUILD)/$@ $< $(MED)/med_store_esp.c $(MED)/med_store.c $(MED)/med_model.c $(PROTO)/crc16.c

# test_rec_pipe 需额外 libopus 头/库与 -lm（数学库），独立显式规则，不走下方模式规则
ifeq ($(HAVE_OPUS),1)
test_rec_pipe: test_rec_pipe.c $(SRCS) $(PIPE_SRCS) $(HDRS) $(PIPE_HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(OPUS_CFLAGS) -I$(PROTO) -I$(AUDIO) -I$(SYS) -I$(GENERATED) \
	    -o $(BUILD)/test_rec_pipe $< $(SRCS) $(PIPE_SRCS) $(OPUS_LIBS) -lm
endif

# W2 Phase 0 电源与诊断纯逻辑（issue #35）：零 esp_* 依赖直接编译；model 复用 review 文案，test 需 -lm 数学库
test_pwrw_review: test_pwrw_review.c $(SYS)/pwrw_review.c $(SYS)/pwrw_review.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/pwrw_review.c

test_pwrw_model: test_pwrw_model.c $(SYS)/pwrw_model.c $(SYS)/pwrw_review.c $(SYS)/pwrw_model.h $(SYS)/pwrw_review.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/pwrw_model.c $(SYS)/pwrw_review.c

test_pwrw_test: test_pwrw_test.c $(SYS)/pwrw_test.c $(SYS)/pwrw_test.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/pwrw_test.c -lm

test_pwrw_test_esp: test_pwrw_test_esp.c $(SYS)/pwrw_test_esp.c $(SYS)/pwrw_test_esp.h $(SYS)/pwrw_test.c $(SYS)/pwrw_test.h $(SYS)/rtc.c test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DBEECORD_HAS_PWR_WIDGET=1 -DBEECORD_HAS_METRONOME=1 \
	    -Istubs-pwrw -Istubs -I../main -I$(MED) -I$(PROTO) -I$(SYS) \
	    -o $(BUILD)/$@ $< $(SYS)/pwrw_test_esp.c $(SYS)/pwrw_test.c $(SYS)/rtc.c -lm

test_pwrw_export: test_pwrw_export.c $(SYS)/pwrw_export.c $(SYS)/pwrw_export.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/pwrw_export.c

test_pwrw_log_ring: test_pwrw_log_ring.c $(SYS)/pwrw_log_ring.c $(SYS)/pwrw_log_ring.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SYS) -o $(BUILD)/$@ $< $(SYS)/pwrw_log_ring.c

test_touch_hold: test_touch_hold.c $(UI)/touch_hold.c $(UI)/touch_hold.h test.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(UI) -o $(BUILD)/$@ $< $(UI)/touch_hold.c

# test_rec_pipe/keyd/beep 从模式规则中剔除，避免与上方显式规则重复给配方（macOS make 3.81 下同）
$(filter-out test_rec_pipe test_keyd test_beep test_rec_meter test_rec_journal test_settings test_sync_marks test_diag_history test_diag_power test_power test_power_guard test_rec_intent test_rtc test_device_model test_ble_policy test_fw_update test_fw_image test_fw_bridge test_fw_health_policy test_dl test_ui_format test_buzz_sdcard_format test_audio_lifecycle test_lpm_policy test_med_model test_med_store test_med_proto test_med_store_esp test_med_service test_hanoi_model test_orient_policy test_metronome_model test_metronome_service test_pwrw_review test_pwrw_model test_pwrw_test test_pwrw_export test_pwrw_log_ring test_pwrw_test_esp test_touch_hold,$(TESTS)): %: %.c $(SRCS) $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(PROTO) -I$(AUDIO) -I$(BLE) -I$(STORAGE) -I$(SYS) -I$(GENERATED) -o $(BUILD)/$@ $< $(SRCS)

# 生成物一次产出 .c/.h 两个文件：.h 仅作同批声明，避免 macOS make 3.81 双跑生成
$(VECTOR_HDR): $(VECTOR_SRC)
$(VECTOR_SRC): $(VECTOR_JSON) $(VECTOR_TOOL)
	@mkdir -p $(GENERATED)
	python3 $(VECTOR_TOOL) $(VECTOR_JSON) $(GENERATED)

$(DELETE_VECTOR_HDR): $(DELETE_VECTOR_SRC)
$(DELETE_VECTOR_SRC): $(DELETE_VECTOR_JSON) $(VECTOR_TOOL)
	@mkdir -p $(GENERATED)
	python3 $(VECTOR_TOOL) $(DELETE_VECTOR_JSON) $(GENERATED)

$(FW_VECTOR_HDR): $(FW_VECTOR_SRC)
$(FW_VECTOR_SRC): $(FW_VECTOR_JSON) $(VECTOR_TOOL)
	@mkdir -p $(GENERATED)
	python3 $(VECTOR_TOOL) $(FW_VECTOR_JSON) $(GENERATED)

$(MED_VECTOR_HDR): $(MED_VECTOR_SRC)
$(MED_VECTOR_SRC): $(MED_VECTOR_JSON) $(VECTOR_TOOL)
	@mkdir -p $(GENERATED)
	python3 $(VECTOR_TOOL) $(MED_VECTOR_JSON) $(GENERATED)

$(MED_MODEL_HDR): $(MED_MODEL_SRC)
$(MED_MODEL_SRC): $(MED_MODEL_JSON) $(MED_MODEL_TOOL)
	@mkdir -p $(GENERATED)
	python3 $(MED_MODEL_TOOL) $(MED_MODEL_JSON) $(GENERATED)

clean:
	rm -rf $(BUILD) $(GENERATED)
