#include "buzz_sdcard.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#include "board.h"
#include "esp_log.h"
#include "file_index.h"
#include "rec_meta_esp.h"

static const char *TAG = "buzz_sdcard";
static bool s_mounted;
static esp_err_t s_last_error = ESP_ERR_INVALID_STATE;

#define ROOT_LIST_MAX 20

static esp_err_t mount_card(bool format_if_mount_failed)
{
    return board_sdcard_mount(format_if_mount_failed);
}

esp_err_t buzz_sdcard_probe(void)
{
    s_mounted = false;
    esp_err_t ret = mount_card(false);
    if (ret != ESP_OK) {
        s_last_error = ret;
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_mounted = true;
    s_last_error = ESP_OK;
    const sdmmc_card_t *card = board_sdcard_get();
    uint64_t cap_mb = (uint64_t)card->csd.capacity * card->csd.sector_size / (1024 * 1024);
    ESP_LOGI(TAG, "mounted at %s: name=%s capacity=%" PRIu64 "MB max_freq=%" PRIu32 "kHz",
             BOARD_SD_MOUNT_POINT, card->cid.name, cap_mb, card->max_freq_khz);

    DIR *dir = opendir(BOARD_SD_MOUNT_POINT);
    if (dir == NULL) {
        ESP_LOGE(TAG, "opendir %s failed", BOARD_SD_MOUNT_POINT);
        board_sdcard_unmount();
        s_mounted = false;
        s_last_error = ESP_FAIL;
        return ESP_FAIL;
    }
    struct dirent *ent;
    int count = 0;
    while ((ent = readdir(dir)) != NULL && count < ROOT_LIST_MAX) {
        ESP_LOGI(TAG, "  %s", ent->d_name);
        count++;
    }
    if (count == 0) {
        ESP_LOGI(TAG, "  (empty)");
    }
    closedir(dir);
    return ESP_OK;
}

uint32_t buzz_sdcard_cleanup_orphans(void)
{
    if (!s_mounted) {
        return 0;
    }
    DIR *dir = opendir(BOARD_SD_MOUNT_POINT);
    if (dir == NULL) {
        ESP_LOGW(TAG, "orphan scan: opendir failed");
        return 0;
    }
    uint32_t removed = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        char full[sizeof(BOARD_SD_MOUNT_POINT) + sizeof(ent->d_name)];
        snprintf(full, sizeof(full), "%s/%s", BOARD_SD_MOUNT_POINT, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0) {
            continue;
        }
        if (!buzz_file_orphan_candidate(ent->d_name, (uint32_t)st.st_size,
                                        S_ISREG(st.st_mode))) {
            continue;
        }
        if (remove(full) == 0) {
            (void)rec_meta_remove(ent->d_name);
            removed++;
            ESP_LOGW(TAG, "removed empty recording: %s", ent->d_name);
        } else {
            ESP_LOGW(TAG, "remove empty recording failed: %s", ent->d_name);
        }
    }
    closedir(dir);
    return removed;
}

esp_err_t buzz_sdcard_format(void)
{
    ESP_LOGW(TAG, "explicit format requested");
    if (s_mounted) {
        // 已挂载健康卡（2.16 设置页手动格式化，ux-desktop §4.5）：
        // esp_vfs_fat_sdcard_format 内部先卸载、mkfs、再重挂（IDF 语义，两个
        // 目标 IDF 5.4/5.5 均具备）。注意 IDF 在"mkfs 成功但重挂失败"时也返回
        // ESP_OK（资源已回收、卡实际未挂载）——必须以根目录可打开性复核真实
        // 挂载态，不能只看返回值。
        const esp_err_t ret =
            esp_vfs_fat_sdcard_format(BOARD_SD_MOUNT_POINT, board_sdcard_get());
        DIR *dir = opendir(BOARD_SD_MOUNT_POINT);
        if (dir != NULL) {
            closedir(dir);
            s_mounted = true; // mkfs 失败时旧 FS 通常仍挂载（可显式重试）
        } else {
            // 重挂失败/资源已回收：不调用 board_sdcard_unmount（卡句柄可能已
            // 被 IDF 回收，避免悬垂解引用），仅如实标记未挂载。
            s_mounted = false;
        }
        s_last_error = ret;
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "format failed: %s (mounted=%d)", esp_err_to_name(ret),
                     (int)s_mounted);
            return ret;
        }
        if (!s_mounted) {
            ESP_LOGE(TAG, "format wrote but remount failed; card left unmounted");
            s_last_error = ESP_FAIL;
            return ESP_FAIL;
        }
        ESP_LOGI(TAG, "manual format complete (card was mounted)");
        return ESP_OK;
    }
    // 未识别卡（挂载失败候选，2.06 既有流程）：format_if_mount_failed 重挂
    esp_err_t ret = mount_card(true);
    s_last_error = ret;
    s_mounted = ret == ESP_OK;
    if (ret != ESP_OK) {
        return ret;
    }
    DIR *dir = opendir(BOARD_SD_MOUNT_POINT);
    if (dir == NULL) {
        board_sdcard_unmount();
        s_mounted = false;
        s_last_error = ESP_FAIL;
        return ESP_FAIL;
    }
    closedir(dir);
    ESP_LOGI(TAG, "format and remount complete");
    return ESP_OK;
}

bool buzz_sdcard_mounted(void)
{
    return s_mounted;
}

esp_err_t buzz_sdcard_last_error(void)
{
    return s_last_error;
}
