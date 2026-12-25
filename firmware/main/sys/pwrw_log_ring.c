#include "pwrw_log_ring.h"

#include <string.h>

void pwrw_log_ring_init(pwrw_log_ring_t *r, uint8_t *buf, size_t cap)
{
    if (r == NULL) {
        return;
    }
    r->buf = (buf != NULL && cap > 0u) ? buf : NULL;
    r->cap = r->buf != NULL ? cap : 0u;
    r->head_idx = 0u;
    r->next_seq = 0u;
    r->used = 0u;
    r->dropped_bytes = 0u;
}

size_t pwrw_log_ring_write(pwrw_log_ring_t *r, const void *data, size_t len)
{
    if (r == NULL || r->buf == NULL || r->cap == 0u || data == NULL || len == 0u) {
        return 0u;
    }
    const size_t old_used = r->used;
    const uint8_t *src = (const uint8_t *)data;
    size_t remaining = len;
    size_t pos = r->head_idx % r->cap;
    while (remaining > 0u) {
        size_t n = r->cap - pos;
        if (n > remaining) {
            n = remaining;
        }
        memcpy(r->buf + pos, src, n);
        pos += n;
        if (pos >= r->cap) {
            pos = 0u;
        }
        src += n;
        remaining -= n;
    }
    r->head_idx = pos;
    r->next_seq += (uint64_t)len;
    const uint64_t sum = (uint64_t)old_used + (uint64_t)len;
    if (sum > (uint64_t)r->cap) {
        r->dropped_bytes += (uint64_t)(sum - (uint64_t)r->cap);
        r->used = r->cap;
    } else {
        r->used = (size_t)sum;
    }
    return len;
}

void pwrw_log_ring_get_range(const pwrw_log_ring_t *r, uint64_t *begin_seq,
                             uint64_t *end_seq, size_t *used_bytes)
{
    if (r == NULL || r->cap == 0u) {
        if (begin_seq != NULL) {
            *begin_seq = 0u;
        }
        if (end_seq != NULL) {
            *end_seq = 0u;
        }
        if (used_bytes != NULL) {
            *used_bytes = 0u;
        }
        return;
    }
    if (begin_seq != NULL) {
        *begin_seq = r->next_seq - (uint64_t)r->used;
    }
    if (end_seq != NULL) {
        *end_seq = r->next_seq;
    }
    if (used_bytes != NULL) {
        *used_bytes = r->used;
    }
}

size_t pwrw_log_ring_copy_span(const pwrw_log_ring_t *r, uint64_t span_begin, uint64_t span_end,
                               uint64_t offset_seq, size_t want, uint64_t *out_first_seq,
                               size_t *out_missing_bytes, void *dst)
{
    if (out_first_seq != NULL) {
        *out_first_seq = 0u;
    }
    if (out_missing_bytes != NULL) {
        *out_missing_bytes = 0u;
    }
    if (r == NULL || r->cap == 0u || dst == NULL || want == 0u || span_end <= span_begin) {
        return 0u;
    }
    const uint64_t t0 = offset_seq > span_begin ? offset_seq : span_begin;
    const uint64_t tend = (want > UINT64_MAX - offset_seq)
                              ? UINT64_MAX
                              : (offset_seq + (uint64_t)want);
    const uint64_t t1 = tend < span_end ? tend : span_end;
    if (t1 <= t0) {
        return 0u;
    }
    const uint64_t target_len = t1 - t0;
    const uint64_t cur_end = r->next_seq;
    const uint64_t cur_begin = cur_end - (uint64_t)r->used;
    const uint64_t c0 = t0 > cur_begin ? t0 : cur_begin;
    const uint64_t c1 = t1 < cur_end ? t1 : cur_end;
    const size_t copied = c1 > c0 ? (size_t)(c1 - c0) : 0u;
    if (out_missing_bytes != NULL) {
        *out_missing_bytes = (size_t)(target_len - (uint64_t)copied);
    }
    if (copied == 0u) {
        return 0u;
    }
    if (out_first_seq != NULL) {
        *out_first_seq = c0;
    }

    uint8_t *out = (uint8_t *)dst;
    uint64_t s = c0;
    size_t left = copied;
    while (left > 0u) {
        const uint64_t back = (r->next_seq - s) % (uint64_t)r->cap;
        const size_t phys = (r->head_idx + r->cap - (size_t)back) % r->cap;
        size_t n = r->cap - phys;
        if (n > left) {
            n = left;
        }
        memcpy(out, r->buf + phys, n);
        out += n;
        s += (uint64_t)n;
        left -= n;
    }
    return copied;
}

bool pwrw_log_ring_find_first_uptime_ms(const uint8_t *data, size_t len, uint32_t *out_ms)
{
    if (data == NULL || len == 0u) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        if (data[i] != '(') {
            continue;
        }
        size_t ls = i;
        while (ls > 0u && data[ls - 1u] != '\n' && i - ls < 32u) {
            ls--;
        }
        if (i - ls > 12u) {
            continue;
        }
        size_t p = ls;
        while (p < i && data[p] == ' ') {
            p++;
        }
        const size_t tok_start = p;
        while (p < i && data[p] != ' ') {
            p++;
        }
        if (p == tok_start || p - tok_start > 2u) {
            continue;
        }
        while (p < i && data[p] == ' ') {
            p++;
        }
        if (p != i) {
            continue;
        }
        p = i + 1u;
        if (p >= len || data[p] < '0' || data[p] > '9') {
            continue;
        }
        uint64_t val = 0u;
        bool digits_ok = true;
        while (p < len && data[p] >= '0' && data[p] <= '9') {
            val = val * 10u + (uint64_t)(data[p] - '0');
            if (val > UINT32_MAX) {
                digits_ok = false;
                break;
            }
            p++;
        }
        if (digits_ok && p < len && data[p] == ')') {
            if (out_ms != NULL) {
                *out_ms = (uint32_t)val;
            }
            return true;
        }
    }
    return false;
}
