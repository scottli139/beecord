// 宿主仿真 FreeRTOS 实现（sim_freertos.c）：pthread 队列与任务。
// 只覆盖固件 UI 用到的语义：定长环形队列（发送方可超时/接收方可永久阻塞）、
// 分离线程任务、毫秒延时。无线程优先级概念（宿主调度）。
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_timer.h"

#include <mach/mach_time.h>

int64_t esp_timer_get_time(void)
{
    static mach_timebase_info_data_t s_tb;
    if (s_tb.denom == 0) {
        mach_timebase_info(&s_tb);
    }
    return (int64_t)((mach_absolute_time() * s_tb.numer / s_tb.denom) / 1000ULL);
}

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    size_t item_size;
    size_t capacity;
    size_t count;
    size_t head; // 取端
    size_t tail; // 存端
    uint8_t *buf;
    pthread_mutex_t mtx;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} sim_queue_t;

QueueHandle_t xQueueCreate(size_t length, size_t item_size)
{
    sim_queue_t *q = calloc(1, sizeof(sim_queue_t));
    if (q == NULL) {
        return NULL;
    }
    q->buf = calloc(length, item_size);
    if (q->buf == NULL) {
        free(q);
        return NULL;
    }
    q->item_size = item_size;
    q->capacity = length;
    pthread_mutex_init(&q->mtx, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    pthread_cond_init(&q->not_full, NULL);
    return q;
}

static void wait_timespec(struct timespec *ts, TickType_t ticks)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += (time_t)(ticks / 1000u);
    ts->tv_nsec += (long)(ticks % 1000u) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec += 1;
        ts->tv_nsec -= 1000000000L;
    }
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait_ticks)
{
    sim_queue_t *q = queue;
    if (q == NULL || item == NULL) {
        return pdFAIL;
    }
    pthread_mutex_lock(&q->mtx);
    while (q->count == q->capacity) {
        if (wait_ticks == 0) {
            pthread_mutex_unlock(&q->mtx);
            return pdFAIL;
        }
        struct timespec ts;
        wait_timespec(&ts, wait_ticks == portMAX_DELAY ? 86400000u : wait_ticks);
        if (pthread_cond_timedwait(&q->not_full, &q->mtx, &ts) != 0) {
            pthread_mutex_unlock(&q->mtx);
            return pdFAIL;
        }
    }
    memcpy(q->buf + q->tail * q->item_size, item, q->item_size);
    q->tail = (q->tail + 1u) % q->capacity;
    q->count++;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->mtx);
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait_ticks)
{
    sim_queue_t *q = queue;
    if (q == NULL || item == NULL) {
        return pdFAIL;
    }
    pthread_mutex_lock(&q->mtx);
    while (q->count == 0u) {
        if (wait_ticks == 0) {
            pthread_mutex_unlock(&q->mtx);
            return pdFAIL;
        }
        struct timespec ts;
        wait_timespec(&ts, wait_ticks == portMAX_DELAY ? 86400000u : wait_ticks);
        if (pthread_cond_timedwait(&q->not_empty, &q->mtx, &ts) != 0) {
            pthread_mutex_unlock(&q->mtx);
            return pdFAIL;
        }
    }
    memcpy(item, q->buf + q->head * q->item_size, q->item_size);
    q->head = (q->head + 1u) % q->capacity;
    q->count--;
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->mtx);
    return pdTRUE;
}

uint32_t uxQueueMessagesWaiting(QueueHandle_t queue)
{
    sim_queue_t *q = queue;
    if (q == NULL) {
        return 0u;
    }
    pthread_mutex_lock(&q->mtx);
    const uint32_t n = (uint32_t)q->count;
    pthread_mutex_unlock(&q->mtx);
    return n;
}

typedef struct {
    pthread_mutex_t mtx;
} sim_mutex_t;

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    sim_mutex_t *m = calloc(1, sizeof(sim_mutex_t));
    if (m == NULL) {
        return NULL;
    }
    pthread_mutex_init(&m->mtx, NULL);
    return m;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t sem, TickType_t ticks)
{
    sim_mutex_t *m = sem;
    if (m == NULL) {
        return pdFALSE;
    }
    if (ticks == 0u) {
        return pthread_mutex_trylock(&m->mtx) == 0 ? pdTRUE : pdFALSE;
    }
    if (ticks == portMAX_DELAY) {
        return pthread_mutex_lock(&m->mtx) == 0 ? pdTRUE : pdFALSE;
    }
    // macOS 无 pthread_mutex_timedlock：trylock + 短休眠限时等待
    const int64_t deadline_us = esp_timer_get_time() + (int64_t)ticks * 1000LL;
    for (;;) {
        if (pthread_mutex_trylock(&m->mtx) == 0) {
            return pdTRUE;
        }
        if (esp_timer_get_time() >= deadline_us) {
            return pdFALSE;
        }
        usleep(200);
    }
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t sem)
{
    sim_mutex_t *m = sem;
    if (m == NULL) {
        return pdFALSE;
    }
    return pthread_mutex_unlock(&m->mtx) == 0 ? pdTRUE : pdFALSE;
}

typedef struct {
    void (*fn)(void *);
    void *param;
} sim_task_start_t;

static void *sim_task_trampoline(void *arg)
{
    sim_task_start_t *start = arg;
    void (*fn)(void *) = start->fn;
    void *param = start->param;
    free(start);
    fn(param);
    return NULL;
}

BaseType_t xTaskCreate(void (*task_fn)(void *), const char *name, uint32_t stack_depth,
                       void *param, uint32_t priority, TaskHandle_t *out_handle)
{
    (void)name;
    (void)stack_depth;
    (void)priority;
    if (task_fn == NULL) {
        return pdFAIL;
    }
    sim_task_start_t *start = malloc(sizeof(sim_task_start_t));
    if (start == NULL) {
        return pdFAIL;
    }
    start->fn = task_fn;
    start->param = param;
    pthread_t thread;
    if (pthread_create(&thread, NULL, sim_task_trampoline, start) != 0) {
        free(start);
        return pdFAIL;
    }
    pthread_detach(thread);
    if (out_handle != NULL) {
        *out_handle = (TaskHandle_t)(uintptr_t)thread;
    }
    return pdPASS;
}

void vTaskDelay(TickType_t ticks)
{
    usleep((useconds_t)(ticks * 1000u));
}
