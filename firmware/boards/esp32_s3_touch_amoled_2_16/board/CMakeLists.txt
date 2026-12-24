idf_component_register(SRCS "board.c" "display.c" "touch.c" "touch_io.c"
                       INCLUDE_DIRS "include"
                       REQUIRES board_api esp_driver_i2s
                       PRIV_REQUIRES esp_timer)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=i2s_channel_enable")
