// 2.16 桌面 LVGL 分配器：对象/文本/样式放 PSRAM，内部 RAM 留给 BLE 控制器与 OTA。
#include <stddef.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lvgl.h"

static const char *TAG = "lv_mem";

void lv_mem_init(void)
{
}

void lv_mem_deinit(void)
{
}

void *lv_malloc_core(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        ESP_LOGW(TAG, "PSRAM alloc %u failed, fallback internal", (unsigned)size);
        p = malloc(size);
    }
    return p;
}

void *lv_realloc_core(void *p, size_t new_size)
{
    void *q = heap_caps_realloc(p, new_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (q == NULL) {
        q = realloc(p, new_size);
    }
    return q;
}

void lv_free_core(void *p)
{
    heap_caps_free(p);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p)
{
    if (mon_p != NULL) {
        memset(mon_p, 0, sizeof(*mon_p));
    }
}

lv_result_t lv_mem_test_core(void)
{
    return LV_RESULT_OK;
}

void lv_mem_esp_init(void)
{
}
