#include "pwrw_log_ring_esp.h"

#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sys/pwrw_log_ring.h"

static DRAM_ATTR pwrw_log_ring_t s_ring;
static portMUX_TYPE s_ring_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t *s_ring_buf;
static volatile bool s_ring_ready;
static vprintf_like_t s_orig_vprintf;
static volatile uint32_t s_isr_skip_count;

static int pwrw_log_vprintf(const char *fmt, va_list ap)
{
    vprintf_like_t orig = s_orig_vprintf;
    va_list ap_ring;
    va_copy(ap_ring, ap);
    const int ret = (orig != NULL) ? orig(fmt, ap) : vprintf(fmt, ap);

    if (!s_ring_ready || fmt == NULL) {
        va_end(ap_ring);
        return ret;
    }
    if (xPortInterruptedFromISRContext()) {
        __atomic_add_fetch(&s_isr_skip_count, 1u, __ATOMIC_RELAXED);
        va_end(ap_ring);
        return ret;
    }

    char line[192];
    const int n = vsnprintf(line, sizeof(line), fmt, ap_ring);
    va_end(ap_ring);
    if (n <= 0) {
        return ret;
    }
    size_t len = (size_t)n;
    if (len >= sizeof(line) - 1u) {
        len = sizeof(line) - 2u;
    }
    if (line[len - 1u] != '\n') {
        line[len++] = '\n';
    }
    portENTER_CRITICAL(&s_ring_mux);
    (void)pwrw_log_ring_write(&s_ring, line, len);
    portEXIT_CRITICAL(&s_ring_mux);
    return ret;
}

void pwrw_log_ring_esp_init_early(void)
{
    if (__atomic_load_n(&s_ring_ready, __ATOMIC_ACQUIRE)) {
        return;
    }
#if BEECORD_LOG_RING_SIZE == 0
    return;
#else
    uint8_t *buf = heap_caps_malloc((size_t)BEECORD_LOG_RING_SIZE,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        ESP_LOGW("pwrw", "log ring PSRAM alloc %u failed, degraded disabled",
                 (unsigned)BEECORD_LOG_RING_SIZE);
        return;
    }
    portENTER_CRITICAL(&s_ring_mux);
    pwrw_log_ring_init(&s_ring, buf, (size_t)BEECORD_LOG_RING_SIZE);
    s_ring_buf = buf;
    portEXIT_CRITICAL(&s_ring_mux);
    vprintf_like_t prev = esp_log_set_vprintf(&pwrw_log_vprintf);
    s_orig_vprintf = prev != NULL ? prev : (vprintf_like_t)vprintf;
    __atomic_store_n(&s_ring_ready, true, __ATOMIC_RELEASE);
    ESP_LOGI("pwrw", "PSRAM log ring enabled (%u bytes)", (unsigned)BEECORD_LOG_RING_SIZE);
#endif
}

void pwrw_log_ring_esp_snapshot_begin(pwrw_log_ring_esp_snap_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->enabled = __atomic_load_n(&s_ring_ready, __ATOMIC_ACQUIRE) && s_ring_buf != NULL;
    if (!out->enabled) {
        return;
    }
    portENTER_CRITICAL(&s_ring_mux);
    uint64_t begin_seq = 0u, end_seq = 0u;
    size_t used_bytes = 0u;
    pwrw_log_ring_get_range(&s_ring, &begin_seq, &end_seq, &used_bytes);
    out->begin_seq = begin_seq;
    out->end_seq = end_seq;
    out->used_bytes = (uint32_t)used_bytes;
    out->capacity_bytes = (uint32_t)s_ring.cap;
    out->dropped_bytes = s_ring.dropped_bytes;
    out->isr_skipped_count = __atomic_load_n(&s_isr_skip_count, __ATOMIC_RELAXED);
    portEXIT_CRITICAL(&s_ring_mux);
}

size_t pwrw_log_ring_esp_copy_chunk(uint64_t span_begin, uint64_t span_end, uint64_t offset_seq,
                                    size_t want, uint64_t *out_first_seq,
                                    size_t *out_missing_bytes, uint8_t *dst)
{
    if (!__atomic_load_n(&s_ring_ready, __ATOMIC_ACQUIRE) || s_ring_buf == NULL || dst == NULL) {
        if (out_first_seq != NULL) {
            *out_first_seq = 0u;
        }
        if (out_missing_bytes != NULL) {
            *out_missing_bytes = 0u;
        }
        return 0u;
    }
    portENTER_CRITICAL(&s_ring_mux);
    const size_t n = pwrw_log_ring_copy_span(&s_ring, span_begin, span_end, offset_seq, want,
                                             out_first_seq, out_missing_bytes, dst);
    portEXIT_CRITICAL(&s_ring_mux);
    return n;
}
