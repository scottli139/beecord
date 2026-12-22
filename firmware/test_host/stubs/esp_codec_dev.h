#ifndef ESP_CODEC_DEV_H
#define ESP_CODEC_DEV_H

typedef void *esp_codec_dev_handle_t;

typedef struct {
    uint32_t sample_rate;
    uint32_t channel;
    uint32_t bits_per_sample;
    uint32_t channel_mask;
} esp_codec_dev_sample_info_t;

#define ESP_CODEC_DEV_OK 0
#define ESP_CODEC_DEV_DRV_ERR 2
#define ESP_CODEC_DEV_WRITE_FAIL 3

int esp_codec_dev_open(esp_codec_dev_handle_t handle, esp_codec_dev_sample_info_t *fs);
int esp_codec_dev_close(esp_codec_dev_handle_t handle);
int esp_codec_dev_set_in_gain(esp_codec_dev_handle_t codec, float db_value);
int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t codec, int volume);
int esp_codec_dev_write(esp_codec_dev_handle_t codec, void *data, int len);
void esp_codec_dev_delete(esp_codec_dev_handle_t codec);

#endif
