#pragma once

#include <stdbool.h>
#include "board_config.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_ota_overlay_create(void);
#ifdef BOARD_UI_FORM_DESK
void ui_ota_overlay_apply_theme(void);
#endif
void ui_ota_overlay_render(void);
bool ui_ota_overlay_is_visible(void);

#ifdef __cplusplus
}
#endif
