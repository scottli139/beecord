// 宿主仿真 FreeRTOS 队列桩（实现见 sim_freertos.c：互斥锁 + 条件变量环形队列）。
#ifndef FREERTOS_QUEUE_H
#define FREERTOS_QUEUE_H

#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void *QueueHandle_t;

QueueHandle_t xQueueCreate(size_t length, size_t item_size);
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait_ticks);
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait_ticks);
uint32_t uxQueueMessagesWaiting(QueueHandle_t queue);

#ifdef __cplusplus
}
#endif

#endif // FREERTOS_QUEUE_H
