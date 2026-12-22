#include <stdint.h>

#include "freertos/semphr.h"
#include "freertos/task.h"

static int s_sem_pool[16];
static int s_sem_used;
static uint32_t s_take_count;
static uint32_t s_give_count;
static uint32_t s_delay_count;

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    if (s_sem_used >= (int)(sizeof(s_sem_pool) / sizeof(s_sem_pool[0]))) {
        return NULL;
    }
    return &s_sem_pool[s_sem_used++];
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t sem, TickType_t ticks)
{
    (void)sem;
    (void)ticks;
    s_take_count++;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t sem)
{
    (void)sem;
    s_give_count++;
    return pdTRUE;
}

void vTaskDelay(TickType_t ticks)
{
    (void)ticks;
    s_delay_count++;
}

uint32_t test_rtos_sem_take_count(void)
{
    return s_take_count;
}

uint32_t test_rtos_sem_give_count(void)
{
    return s_give_count;
}

uint32_t test_rtos_delay_count(void)
{
    return s_delay_count;
}
