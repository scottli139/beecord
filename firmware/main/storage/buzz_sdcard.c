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
        char full[280];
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
    if (s_mounted) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGW(TAG, "explicit format requested");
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
