#include "board.h"

#include "esp_idf_version.h"
#include "sdmmc_cmd.h"

static sdmmc_card_t *s_card;

esp_err_t board_sdcard_mount(bool format_if_mount_failed)
{
    const esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = format_if_mount_failed,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    // 预留单扇区 DMA 缓冲，避免 BLE 启动后内部 RAM 紧张时临时分配失败。
    host.flags = SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
    host.unaligned_multi_block_rw_max_chunk_size = 1;
#endif
    const sdmmc_slot_config_t slot_config = {
        .clk = BOARD_SD_CLK,
        .cmd = BOARD_SD_CMD,
        .d0 = BOARD_SD_D0,
        .d1 = GPIO_NUM_NC,
        .d2 = GPIO_NUM_NC,
        .d3 = GPIO_NUM_NC,
        .d4 = GPIO_NUM_NC,
        .d5 = GPIO_NUM_NC,
        .d6 = GPIO_NUM_NC,
        .d7 = GPIO_NUM_NC,
        .cd = SDMMC_SLOT_NO_CD,
        .wp = SDMMC_SLOT_NO_WP,
        .width = 1,
        .flags = 0,
    };
    return esp_vfs_fat_sdmmc_mount(BOARD_SD_MOUNT_POINT, &host, &slot_config, &mount_config,
                                   &s_card);
}

esp_err_t board_sdcard_unmount(void)
{
    const esp_err_t ret = esp_vfs_fat_sdcard_unmount(BOARD_SD_MOUNT_POINT, s_card);
    if (ret == ESP_OK) {
        s_card = NULL;
    }
    return ret;
}

sdmmc_card_t *board_sdcard_get(void)
{
    return s_card;
}
