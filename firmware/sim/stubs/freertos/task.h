// 宿主仿真 FreeRTOS 任务桩（实现见 sim_freertos.c：pthread 分离线程）。
#ifndef FREERTOS_TASK_H
#define FREERTOS_TASK_H

#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void *TaskHandle_t;

BaseType_t xTaskCreate(void (*task_fn)(void *), const char *name, uint32_t stack_depth,
                       void *param, uint32_t priority, TaskHandle_t *out_handle);
void vTaskDelay(TickType_t ticks);

#ifdef __cplusplus
}
#endif

#endif // FREERTOS_TASK_H
