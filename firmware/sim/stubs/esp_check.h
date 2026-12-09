// 宿主仿真 esp_check 桩：ESP_RETURN_ON_FALSE / ESP_RETURN_ON_ERROR。
#ifndef ESP_CHECK_H
#define ESP_CHECK_H

#include "esp_err.h"
#include "esp_log.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_RETURN_ON_FALSE(cond, err_code, tag, fmt, ...)                                     \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            ESP_LOGE(tag, fmt, ##__VA_ARGS__);                                                 \
            return err_code;                                                                   \
        }                                                                                      \
    } while (0)

#define ESP_RETURN_ON_ERROR(expr, tag, fmt, ...)                                               \
    do {                                                                                       \
        const esp_err_t rc_ = (expr);                                                          \
        if (rc_ != ESP_OK) {                                                                   \
            ESP_LOGE(tag, fmt, ##__VA_ARGS__);                                                 \
            return rc_;                                                                        \
        }                                                                                      \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif // ESP_CHECK_H
