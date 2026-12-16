#pragma once

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_ota_overlay_create(void);
void ui_ota_overlay_render(void);
bool ui_ota_overlay_is_visible(void);

#ifdef __cplusplus
}
#endif
