// 用药提醒 NVS 存储适配实现（med_store_esp.c，W1 T2.1）。
// 键名限制与原子写语义：save/erase 均 nvs_set_blob/nvs_erase_key + nvs_commit，
// 失败返回 -1 由 med_store 回滚并映射到协议错误码。
#include "med_store_esp.h"

#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "med_esp";
#define NVS_NS "bee_med"
// 与 med_store.c 的键规则保持一致：plan/meta/rem 或 d<YYYYMMDD>
#define KEY_MAX_LEN 15u

static nvs_handle_t s_h;
static bool s_opened;

static bool key_valid(const char *key)
{
    if (key == NULL) {
        return false;
    }
    const size_t n = strlen(key);
    if (n == 0u || n > KEY_MAX_LEN) {
        return false;
    }
    if (strcmp(key, "plan") == 0 || strcmp(key, "meta") == 0 || strcmp(key, "rem") == 0) {
        return true;
    }
    if (n == 9u && key[0] == 'd') {
        for (size_t i = 1u; i < 9u; i++) {
            if (key[i] < '0' || key[i] > '9') {
                return false;
            }
        }
        return true;
    }
    return false;
}

static int esp_load(void *ctx, const char *key, uint8_t *buf, uint32_t cap)
{
    (void)ctx;
    if (!s_opened || !key_valid(key) || buf == NULL || cap == 0u) {
        return -1;
    }
    size_t len = cap;
    if (nvs_get_blob(s_h, key, buf, &len) != ESP_OK) {
        return -1;
    }
    if (len > cap) {
        return -1;
    }
    return (int)len;
}

static int esp_save(void *ctx, const char *key, const uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (!s_opened || !key_valid(key) || buf == NULL || len == 0u) {
        return -1;
    }
    if (nvs_set_blob(s_h, key, buf, len) != ESP_OK) {
        return -1;
    }
    return nvs_commit(s_h) == ESP_OK ? 0 : -1;
}

static int esp_erase(void *ctx, const char *key)
{
    (void)ctx;
    if (!s_opened || !key_valid(key)) {
        return -1;
    }
    const esp_err_t err = nvs_erase_key(s_h, key);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        return -1;
    }
    return nvs_commit(s_h) == ESP_OK ? 0 : -1;
}

const med_store_io_t *med_store_esp_io(void)
{
    static const med_store_io_t io = {
        .load = esp_load,
        .save = esp_save,
        .erase = esp_erase,
    };
    return &io;
}

void med_store_esp_get_stats(med_store_esp_stats_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    nvs_stats_t st;
    memset(&st, 0, sizeof(st));
    if (nvs_get_stats(NULL, &st) != ESP_OK) {
        return;
    }
    out->used_entries = (uint32_t)st.used_entries;
    out->free_entries = (uint32_t)st.free_entries;
    out->available_entries = (uint32_t)st.available_entries;
    out->total_entries = (uint32_t)st.total_entries;
}

esp_err_t med_store_esp_init(void)
{
    if (s_opened) {
        return ESP_OK; // 幂等
    }
    const esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &s_h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs open %s failed (%s)", NVS_NS, esp_err_to_name(err));
        s_h = 0;
        s_opened = false;
        return err;
    }
    s_opened = true;
    med_store_esp_stats_t st;
    med_store_esp_get_stats(&st);
    ESP_LOGI(TAG, "ns=%s ready used=%u free=%u total=%u", NVS_NS,
             (unsigned)st.used_entries, (unsigned)st.free_entries,
             (unsigned)st.total_entries);
    return ESP_OK;
}
