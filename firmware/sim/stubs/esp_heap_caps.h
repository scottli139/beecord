// 宿主仿真堆信息桩：desk_task 启动日志读取内部 RAM 余量，宿主无意义返回 0。
#ifndef ESP_HEAP_CAPS_H
#define ESP_HEAP_CAPS_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MALLOC_CAP_INTERNAL 0x0004u
#define MALLOC_CAP_SPIRAM 0x0400u
#define MALLOC_CAP_8BIT 0x0002u

static inline size_t heap_caps_get_free_size(uint32_t caps)
{
    (void)caps;
    return 0u;
}

static inline void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}

static inline void heap_caps_free(void *ptr)
{
    free(ptr);
}

#ifdef __cplusplus
}
#endif

#endif // ESP_HEAP_CAPS_H
