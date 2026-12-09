idf_component_register(SRCS "board.c" "display.c" "touch.c" "touch_io.c"
                       INCLUDE_DIRS "include"
                       REQUIRES board_api esp_driver_i2s)
