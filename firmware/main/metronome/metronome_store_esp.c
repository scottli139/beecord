#include "metronome_store_esp.h"

#include "nvs.h"

#define METRO_NVS_NS "bee_cfg"
#define METRO_NVS_KEY "metro_cfg"

int metronome_store_esp_load_u32(uint32_t *out)
{
    if (out == NULL) {
        return -1;
    }
    nvs_handle_t h = 0;
    if (nvs_open(METRO_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return -1;
    }
    const esp_err_t ret = nvs_get_u32(h, METRO_NVS_KEY, out);
    nvs_close(h);
    return ret == ESP_OK ? 0 : -1;
}

int metronome_store_esp_save_u32(uint32_t word)
{
    nvs_handle_t h = 0;
    if (nvs_open(METRO_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return -1;
    }
    esp_err_t ret = nvs_set_u32(h, METRO_NVS_KEY, word);
    if (ret == ESP_OK) {
        ret = nvs_commit(h);
    }
    nvs_close(h);
    return ret == ESP_OK ? 0 : -1;
}
