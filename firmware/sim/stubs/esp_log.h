// 宿主仿真日志桩：ESP_LOGx → stderr（带级别与 tag，便于仿真期观察真实日志路径）。
#ifndef ESP_LOG_H
#define ESP_LOG_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_LOGI(tag, fmt, ...) fprintf(stderr, "I [%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) fprintf(stderr, "W [%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGE(tag, fmt, ...) fprintf(stderr, "E [%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void)0)

#ifdef __cplusplus
}
#endif

#endif // ESP_LOG_H
