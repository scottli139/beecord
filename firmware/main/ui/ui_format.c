#include "ui_format.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

void ui_format_duration(uint32_t duration_ms, char *out, size_t cap)
{
    const uint32_t seconds = duration_ms / 1000u;
    const uint32_t hours = seconds / 3600u;
    const uint32_t minutes = (seconds / 60u) % 60u;
    const uint32_t secs = seconds % 60u;
    if (hours > 0u) {
        snprintf(out, cap, "%02" PRIu32 ":%02" PRIu32 ":%02" PRIu32, hours, minutes, secs);
    } else {
        snprintf(out, cap, "%02" PRIu32 ":%02" PRIu32, minutes, secs);
    }
}

void ui_format_size(uint32_t size, char *out, size_t cap)
{
    if (size >= 1024u * 1024u) {
        snprintf(out, cap, "%.1f MB", (double)size / (1024.0 * 1024.0));
    } else if (size >= 1024u) {
        snprintf(out, cap, "%" PRIu32 " KB", (size + 1023u) / 1024u);
    } else {
        snprintf(out, cap, "%" PRIu32 " B", size);
    }
}

static bool parse_digits(const char *p, size_t n, uint32_t *out)
{
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') {
            return false;
        }
        v = v * 10u + (uint32_t)(p[i] - '0');
    }
    *out = v;
    return true;
}

bool ui_format_file_date(const char *file_id, char *out, size_t cap)
{
    // 固件录音命名：REC_YYYYMMDD_HHMMSS_<后缀>.<扩展>（rec_meta/file_index 约定）
    if (file_id == NULL || strlen(file_id) < 20u || memcmp(file_id, "REC_", 4u) != 0 ||
        file_id[12] != '_' || file_id[19] != '_') {
        return false;
    }
    uint32_t year, month, day, hour, minute, second;
    if (!parse_digits(file_id + 4, 4, &year) || !parse_digits(file_id + 8, 2, &month) ||
        !parse_digits(file_id + 10, 2, &day) || !parse_digits(file_id + 13, 2, &hour) ||
        !parse_digits(file_id + 15, 2, &minute) || !parse_digits(file_id + 17, 2, &second)) {
        return false;
    }
    if (year < 2024u || year > 2099u || month < 1u || month > 12u || day < 1u || day > 31u ||
        hour > 23u || minute > 59u || second > 59u) {
        return false;
    }
    snprintf(out, cap, "%02" PRIu32 "-%02" PRIu32 " %02" PRIu32 ":%02" PRIu32, month, day,
             hour, minute);
    return true;
}
