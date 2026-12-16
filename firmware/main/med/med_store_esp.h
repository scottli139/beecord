// 用药提醒 NVS 存储适配（med_store_esp.h，W1 T2.1）。
// 把 med_store 的 load/save/erase 回调接到 NVS 命名空间 "bee_med"：
// 键名 plan / meta / rem / dYYYYMMDD（均 ≤15 字符）；写失败可见；容量诊断。
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "esp_err.h"
#include "med_store.h"

typedef struct {
    uint32_t used_entries;
    uint32_t free_entries;
    uint32_t available_entries;
    uint32_t total_entries;
} med_store_esp_stats_t;

// 打开命名空间（幂等）；须在 nvs_flash_init 之后调用。
esp_err_t med_store_esp_init(void);

// 返回绑定到 NVS 的 med_store io 表（静态生命周期；ctx 忽略）。
// 未初始化时 load/save/erase 失败（返回 <0），不触碰 NVS。
const med_store_io_t *med_store_esp_io(void);

// 容量诊断（nvs_get_stats 的全局条目统计；失败时清零）。
void med_store_esp_get_stats(med_store_esp_stats_t *out);

#ifdef __cplusplus
}
#endif
