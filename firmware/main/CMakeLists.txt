# 板型 UI 形态选择（顶层 CMakeLists 的 BEECORD_BOARD 缓存变量在此可见）：
# 2.06 = 手表 tileview 页面（scr_*/ui_task）；2.16 = 桌面固定导航页面（desktop/desk_*）。
# 公共业务（协议/录音/存储/设置/RTC/电源/BLE 策略）与 UI 基础设施两板完全共享。
if(BEECORD_BOARD STREQUAL "esp32_s3_touch_amoled_2_16")
    set(BEECORD_UI_FORM_SRCS
        "ui/desktop/desk_task.c"
        "ui/desktop/desk_shell.c"
        "ui/desktop/desk_home.c"
        "ui/desktop/desk_list.c"
        "ui/desktop/desk_widgets.c"
        "ui/desktop/desk_wcard.c"
        "ui/desktop/desk_med.c"
        "ui/desktop/desk_sync.c"
        "ui/desktop/desk_settings.c"
        "ui/desktop/desk_appearance.c"
        "ui/desktop/desk_rec.c"
        "ui/desktop/desk_overlay.c"
        "ui/desktop/desk_model.c"
        "ui/desktop/desk_icons.c"
        "ui/desktop/desk_console.c"
        "ui/touch_hold.c"
        "ui/desktop/desk_theme.c"
        "ui/desktop/lv_mem_esp.c")
    set(BEECORD_UI_FORM_INCLUDES "ui/desktop")
    # v0.6 用药提醒：硬件无关模型/存储/协议编解码仅 2.16 构建编入（W1 P1 T1.4）
    set(BEECORD_MED_SRCS
        "med/med_model.c"
        "med/med_store.c"
        "med/med_proto.c"
        "med/med_store_esp.c"
        "med/med_service.c"
        "ui/fonts/ui_font_med13.c"
        "ui/fonts/ui_font_med16.c"
        "proto/med_json.c")
    set(BEECORD_MED_INCLUDES "med")
    # 2.16 汉诺塔与贴纸位图资产（纯模型与静态图像，不含协议；仅 2.16 编入）
    set(BEECORD_HANOI_SRCS
        "hanoi/hanoi_model.c"
        "ui/desktop/desk_hanoi.c"
        "ui/desktop/widget_icons.c")
    set(BEECORD_HANOI_INCLUDES "hanoi")
    # W5 机械风节拍器（纯模型/音序器/服务＋会话 PCM 流仲裁＋机械风详情页）：仅 2.16 编入
    set(BEECORD_METRONOME_SRCS
        "metronome/metronome_model.c"
        "metronome/metronome_seq.c"
        "metronome/metronome_service.c"
        "metronome/metronome_runtime.c"
        "metronome/metronome_store_esp.c"
        "ui/desktop/desk_metronome.c")
    set(BEECORD_METRONOME_INCLUDES "metronome")
    # 屏幕方向自动 0°/180° 翻转（QMI8658 重力判定 + MADCTL 硬件翻转）：仅 2.16 编入
    set(BEECORD_ORIENT_SRCS
        "sys/orient_policy.c"
        "sys/orient_service.c")
    # W2 电源与诊断（跟踪 issue #35）：纯逻辑＋后台桥＋日志环＋全量导出，仅 2.16 编入
    set(BEECORD_PWRW_SRCS
        "sys/pwrw_model.c"
        "sys/pwrw_review.c"
        "sys/pwrw_test.c"
        "sys/pwrw_test_esp.c"
        "sys/pwrw_export.c"
        "sys/pwrw_log_ring.c"
        "sys/pwrw_log_ring_esp.c"
        "sys/pwrw_bridge_esp.c"
        "sys/pwrw_export_esp.c"
        "ui/desktop/desk_pwr.c"
        "ui/fonts/ui_font_num36.c")
else()
    set(BEECORD_UI_FORM_SRCS
        "ui/ui_task.c"
        "ui/scr_home.c"
        "ui/scr_shell.c"
        "ui/scr_format.c"
        "ui/ui_model.c"
        "ui/ui_console.c"
        "ui/ui_shutdown.c"
        "ui/scr_rec.c")
    set(BEECORD_UI_FORM_INCLUDES "")
    set(BEECORD_MED_SRCS "")
    set(BEECORD_MED_INCLUDES "")
    set(BEECORD_HANOI_SRCS "")
    set(BEECORD_HANOI_INCLUDES "")
    set(BEECORD_METRONOME_SRCS "")
    set(BEECORD_METRONOME_INCLUDES "")
    set(BEECORD_ORIENT_SRCS "")
    set(BEECORD_PWRW_SRCS "")
endif()

idf_component_register(SRCS "main.c"
                            "proto/crc16.c"
                            "proto/buzz_proto.c"
                            "proto/buzz_reasm.c"
                            "audio/ogg_writer.c"
                            "audio/wav_writer.c"
                            "audio/opus_enc.c"
                            "audio/rec_pipe.c"
                            "audio/rec_meter.c"
                            "audio/rec_journal.c"
                            "audio/rec_journal_esp.c"
                            "audio/rec_meta.c"
                            "audio/rec_meta_esp.c"
                            "audio/buzz_audio.c"
                            "audio/buzz_recorder.c"
                            "storage/buzz_sdcard.c"
                            "storage/board_sdcard.c"
                            "storage/file_index.c"
                            "ble/buzz_ble.c"
                            "ble/buzz_ble_policy.c"
                            "ble/buzz_gatt.c"
                            "ble/buzz_server.c"
                            "ble/buzz_cmds.c"
                            "ble/buzz_dl.c"
                            "ota/fw_update.c"
                            "ota/fw_update_esp.c"
                            "ota/fw_image.c"
                            "ota/buzz_fw.c"
                            "ota/fw_health.c"
                            "ui/device_model.c"
                            "ui/theme.c"
                            "ui/ui_format.c"
                            "ui/ota_overlay.c"
                            "ui/screen_pwr.c"
                            "ui/ui_snapshot.c"
                            "ui/touch_indev.c"
                            "ui/ui_rec.c"
                            "ui/ui_toast.c"
                            "ui/fonts/ui_font_cjk10.c"
                            "ui/fonts/ui_font_cjk11.c"
                            "ui/fonts/ui_font_cjk12.c"
                            "ui/fonts/ui_font_cjk13.c"
                            "ui/fonts/ui_font_cjk13b.c"
                            "ui/fonts/ui_font_cjk14.c"
                            "ui/fonts/ui_font_cjk15b.c"
                            "ui/fonts/ui_font_cjk16.c"
                            "ui/fonts/ui_font_cjk16b.c"
                            "ui/fonts/ui_font_cjk18b.c"
                            "ui/fonts/ui_font_brand25.c"
                            "ui/fonts/ui_font_num56.c"
                            "ui/fonts/ui_font_num64.c"
                            "sys/keyd.c"
                            "sys/beep.c"
                            "sys/keyd_gpio.c"
                            "sys/beep_play.c"
                            "sys/lpm_policy.c"
                            "sys/lpm_service.c"
                            "sys/settings.c"
                            "sys/settings_esp.c"
                            "sys/sync_marks.c"
                            "sys/sync_marks_esp.c"
                            "sys/diag_history.c"
                            "sys/diag_power.c"
                            "sys/diag_esp.c"
                            "sys/power.c"
                            "sys/power_guard.c"
                            "sys/rec_intent.c"
                            "sys/power_axp.c"
                            "sys/rtc.c"
                            "sys/rtc_pcf.c"
                            "console_cmd.c"
                            ${BEECORD_UI_FORM_SRCS}
                            ${BEECORD_MED_SRCS}
                            ${BEECORD_HANOI_SRCS}
                            ${BEECORD_METRONOME_SRCS}
                            ${BEECORD_ORIENT_SRCS}
                            ${BEECORD_PWRW_SRCS}
                       INCLUDE_DIRS "."
                                    "proto"
                                    "audio"
                                    "storage"
                                    "ble"
                                    "ui"
                                    ${BEECORD_UI_FORM_INCLUDES}
                                    "sys"
                                    "ota"
                                    ${BEECORD_MED_INCLUDES}
                                    ${BEECORD_HANOI_INCLUDES}
                                    ${BEECORD_METRONOME_INCLUDES})

# lv_font_conv 生成字体按 LV_LVGL_H_INCLUDE_SIMPLE 选择 include 风格：
# 定义后走 #include "lvgl.h"（本工程各 LVGL 集成组件均使用 simple 风格）
target_compile_definitions(${COMPONENT_LIB} PUBLIC LV_LVGL_H_INCLUDE_SIMPLE)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_BOARD_ID="${BEECORD_BOARD}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_IMAGE_NAME="${BEECORD_IMAGE_NAME}")
if(BEECORD_DIAG_TEST_COMMANDS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_DIAG_TEST_COMMANDS=1)
endif()
if(BEECORD_UI_INJECT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_UI_INJECT=1)
endif()

# 2.16 桌面端默认熄屏 30s（ux-desktop-2.16.md §4.5；settings.c 缺省 10s 保持手表不变）
if(BEECORD_BOARD STREQUAL "esp32_s3_touch_amoled_2_16")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SETTINGS_DEFAULT_SCREEN_OFF_S=30u)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_FILE_INDEX_CRC_BUF_INTERNAL=1)
    # v0.6 用药提醒（MED_* 协议常量/路由/独立入向重组器与 med/ 实现）：仅 2.16 构建启用；
    # 2.06 共享协议文件中的相关代码全部由该宏包住，保持行为与产物不变。
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_HAS_MED=1)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_HAS_HANOI=1)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_HAS_METRONOME=1)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BEECORD_HAS_PWR_WIDGET=1)
    if(CONFIG_PM_ENABLE AND CONFIG_FREERTOS_USE_TICKLESS_IDLE)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=vApplicationSleep" "-Wl,--wrap=esp_light_sleep_start")
    endif()
endif()
