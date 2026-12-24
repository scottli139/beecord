// 节拍器参数 NVS 持久化适配（仅 2.16 ESP 目标编译）：单 u32 键 metro_cfg 存于 bee_cfg 命名空间。
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int metronome_store_esp_load_u32(uint32_t *out); // 0 成功 / <0 无键或读取失败
int metronome_store_esp_save_u32(uint32_t word); // 0 成功（含 commit）/ <0 失败

#ifdef __cplusplus
}
#endif
