#ifndef ESP_LOG_H
#define ESP_LOG_H

static inline void esp_host_log(const char *tag, const char *format, ...)
{
    (void)tag;
    (void)format;
}

#define ESP_LOGI(tag, format, ...) esp_host_log((tag), (format), ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) esp_host_log((tag), (format), ##__VA_ARGS__)
#define ESP_LOGE(tag, format, ...) esp_host_log((tag), (format), ##__VA_ARGS__)
#define ESP_LOGD(tag, format, ...) esp_host_log((tag), (format), ##__VA_ARGS__)

#endif
