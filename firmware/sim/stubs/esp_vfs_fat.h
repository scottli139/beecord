// 宿主仿真 FATFS 信息桩：ui_rec 开录前检查剩余空间走这里，由 sim_backend 供数。
#ifndef ESP_VFS_FAT_H
#define ESP_VFS_FAT_H

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t esp_vfs_fat_info(const char *base_path, uint64_t *total_bytes,
                           uint64_t *free_bytes);

#ifdef __cplusplus
}
#endif

#endif // ESP_VFS_FAT_H
