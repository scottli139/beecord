#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FW_HEALTH_REQUIRED_PASSES 3u
#define FW_HEALTH_MAX_SAMPLES 15u

typedef enum {
    FW_HEALTH_CONTINUE = 0,
    FW_HEALTH_CONFIRM,
    FW_HEALTH_ROLLBACK,
} fw_health_result_t;

typedef struct {
    uint8_t consecutive;
    uint8_t samples;
} fw_health_progress_t;

static inline fw_health_result_t fw_health_policy_next(fw_health_progress_t *progress, bool healthy)
{
    progress->samples++;
    progress->consecutive = healthy ? progress->consecutive + 1u : 0u;
    if (progress->consecutive >= FW_HEALTH_REQUIRED_PASSES) {
        return FW_HEALTH_CONFIRM;
    }
    return progress->samples >= FW_HEALTH_MAX_SAMPLES ? FW_HEALTH_ROLLBACK : FW_HEALTH_CONTINUE;
}
