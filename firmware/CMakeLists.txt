cmake_minimum_required(VERSION 3.16)

option(BEECORD_OTA "Build signed A/B OTA images (requires a signing key)" OFF)
option(BEECORD_DIAG_TEST_COMMANDS "Enable destructive diagnostics test commands" OFF)
option(BEECORD_UI_INJECT "Enable non-destructive 2.16 LVGL touch injection test commands" OFF)
set(BEECORD_OTA_SIGNING_KEY "" CACHE FILEPATH "RSA-3072 PEM key used only for the selected OTA build")

set(BEECORD_BOARD "esp32_s3_touch_amoled_2_06" CACHE STRING "Beecord target board")
set(BEECORD_SUPPORTED_BOARDS
    esp32_s3_touch_amoled_2_06
    esp32_s3_touch_amoled_2_16)
set_property(CACHE BEECORD_BOARD PROPERTY STRINGS ${BEECORD_SUPPORTED_BOARDS})
if(NOT BEECORD_BOARD IN_LIST BEECORD_SUPPORTED_BOARDS)
    message(FATAL_ERROR
        "Unsupported BEECORD_BOARD='${BEECORD_BOARD}'. Choose one of: ${BEECORD_SUPPORTED_BOARDS}")
endif()
if(DEFINED BEECORD_CONFIGURED_BOARD AND
   NOT BEECORD_CONFIGURED_BOARD STREQUAL BEECORD_BOARD)
    message(FATAL_ERROR
        "Build directory is bound to '${BEECORD_CONFIGURED_BOARD}', not '${BEECORD_BOARD}'. "
        "Use a separate -B build directory for each board.")
endif()
set(BEECORD_CONFIGURED_BOARD "${BEECORD_BOARD}" CACHE INTERNAL "Board bound to this build directory")

if(BEECORD_BOARD STREQUAL "esp32_s3_touch_amoled_2_06")
    set(BEECORD_IMAGE_NAME beecord-amoled-2.06)
else()
    set(BEECORD_IMAGE_NAME beecord-amoled-2.16)
endif()
set(BEECORD_BOARD_DIR "${CMAKE_CURRENT_LIST_DIR}/boards/${BEECORD_BOARD}")
set(SDKCONFIG_DEFAULTS
    "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${BEECORD_BOARD_DIR}/sdkconfig.defaults")
if(BEECORD_OTA)
    if(NOT BEECORD_OTA_SIGNING_KEY OR NOT EXISTS "${BEECORD_OTA_SIGNING_KEY}")
        message(FATAL_ERROR "BEECORD_OTA requires an existing RSA-3072 BEECORD_OTA_SIGNING_KEY")
    endif()
    file(TO_CMAKE_PATH "${BEECORD_OTA_SIGNING_KEY}" BEECORD_OTA_SIGNING_KEY_CMAKE)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/sdkconfig.ota-signing.defaults.in"
                   "${CMAKE_BINARY_DIR}/sdkconfig.ota-signing.defaults" @ONLY)
    list(APPEND SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.ota.defaults"
        "${CMAKE_BINARY_DIR}/sdkconfig.ota-signing.defaults")
endif()
if(NOT SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
set(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.${BEECORD_BOARD}.lock")
list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/boards/board_api"
    "${BEECORD_BOARD_DIR}/board")
message(STATUS "Beecord board: ${BEECORD_BOARD}")
message(STATUS "Beecord sdkconfig: ${SDKCONFIG}")
message(STATUS "Beecord dependency lock: ${DEPENDENCIES_LOCK}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${DEPENDENCIES_LOCK}")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/main/fw_version.h" BEECORD_FW_VERSION_LINE
     REGEX "^#define FW_VERSION ")
string(REGEX MATCH "\"[^\"]+\"" BEECORD_FW_VERSION_QUOTED "${BEECORD_FW_VERSION_LINE}")
string(REPLACE "\"" "" BEECORD_FW_VERSION "${BEECORD_FW_VERSION_QUOTED}")
set(PROJECT_VER "${BEECORD_FW_VERSION}")
project(${BEECORD_IMAGE_NAME})

# micro-opus 组件（M3）：libopus SILK 在 GCC 12+ -O2 下触发已知的
# maybe-uninitialized 误报（libopus 上游同样存在，NLSF2A cos_LSF_QA），
# IDF 默认 -Werror 会据此失败；仅对该组件把此警告降级为不报错，
# 其余组件与本项目代码保持 -Werror 零警告门禁。
idf_component_get_property(micro_opus_lib esphome__micro-opus COMPONENT_LIB)
target_compile_options(${micro_opus_lib} PRIVATE -Wno-error=maybe-uninitialized)
