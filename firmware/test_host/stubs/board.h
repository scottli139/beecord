// 宿主测试用最小板级桩（test_buzz_sdcard_format 专用）：
// 仅提供 buzz_sdcard.c 需要的挂载点、sdmmc_card_t 最小字段与板级/VFS 函数声明；
// 函数实体由测试文件按用例注入（mock）。
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_codec_dev.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_codec_dev_handle_t board_audio_codec_microphone_init(void);
esp_codec_dev_handle_t board_audio_codec_speaker_init(void);
esp_err_t board_audio_quiesce_idle_tx(void);

// 测试挂载点：用例经 mkdir/rmdir 控制 opendir 成败（宿主真实 libc）
#define BOARD_SD_MOUNT_POINT "/tmp/buzz_sdcard_format_test"

// 最小 sdmmc_card_t：仅 buzz_sdcard.c probe 读取的字段
typedef struct {
    struct {
        uint32_t capacity;
        uint32_t sector_size;
    } csd;
    struct {
        char name[8];
    } cid;
    uint32_t max_freq_khz;
} sdmmc_card_t;

esp_err_t board_sdcard_mount(bool format_if_mount_failed);
esp_err_t board_sdcard_unmount(void);
sdmmc_card_t *board_sdcard_get(void);

// IDF FATFS 显式格式化（已挂载卡；内部先卸载再 mkfs 重挂）
esp_err_t esp_vfs_fat_sdcard_format(const char *base_path, sdmmc_card_t *card);

#ifdef __cplusplus
}
#endif

#endif // BOARD_H
