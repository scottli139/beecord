// 按键 GPIO 板级绑定（keyd_gpio.c，M5.2）。
#include "keyd_gpio.h"

#include <stdio.h>

#include "board.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "keyd.h"
#include "ui/ui_task.h"

static const char *TAG = "keyd";

#define KEYD_POLL_MS 10
#define KEYD_TASK_STACK 2560
#define KEYD_TASK_PRIO 2

typedef struct {
    bool enabled;
    gpio_num_t gpio;
    int active_level;
} keyd_gpio_desc_t;

static const keyd_gpio_desc_t s_gpio[KEYD_KEY_COUNT] = {
    [KEYD_KEY_BOOT] = {
        .enabled = BOARD_KEY_BOOT_ENABLED,
        .gpio = BOARD_KEY_BOOT_GPIO,
        .active_level = BOARD_KEY_BOOT_ACTIVE_LEVEL,
    },
    [KEYD_KEY_PWR] = {
        .enabled = BOARD_KEY_PWR_ENABLED,
        .gpio = BOARD_KEY_PWR_GPIO,
        .active_level = BOARD_KEY_PWR_ACTIVE_LEVEL,
    },
    [KEYD_KEY_KEY3] = {
        .enabled = BOARD_KEY_KEY3_ENABLED,
        .gpio = BOARD_KEY_KEY3_GPIO,
        .active_level = BOARD_KEY_KEY3_ACTIVE_LEVEL,
    },
};
static keyd_t s_keys[KEYD_KEY_COUNT];

static const char *s_key_names[KEYD_KEY_COUNT] = {
    [KEYD_KEY_BOOT] = "BOOT",
    [KEYD_KEY_PWR] = "PWR",
    [KEYD_KEY_KEY3] = "KEY3", // 2.16 录音键
};
static const char *s_evt_names[] = {
    [KEYD_EVENT_NONE] = "none",
    [KEYD_EVENT_CLICK] = "click",
    [KEYD_EVENT_DOUBLE_CLICK] = "double_click",
    [KEYD_EVENT_LONG_PRESS_1_5S] = "long_press_1.5s",
    [KEYD_EVENT_LONG_PRESS_4_5S] = "long_press_4.5s",
};

static void keyd_poll_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(KEYD_POLL_MS));
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);

        for (int k = 0; k < KEYD_KEY_COUNT; k++) {
            const keyd_gpio_desc_t *desc = &s_gpio[k];
            const bool pressed = desc->enabled && gpio_get_level(desc->gpio) == desc->active_level;
            keyd_event_t ev = keyd_feed(&s_keys[k], pressed, now_ms);
            if (ev == KEYD_EVENT_NONE) {
                continue;
            }
            ESP_LOGI(TAG, "key=%s event=%s", s_key_names[k], s_evt_names[ev]);
            ui_msg_t msg = {
                .src = UI_MSG_SRC_KEY,
                .code = k,
                .value = (int32_t)ev,
            };
            ui_msg_post(&msg);
        }
    }
}

esp_err_t keyd_gpio_init(void)
{
    for (int k = 0; k < KEYD_KEY_COUNT; k++) {
        keyd_init(&s_keys[k], NULL);
    }

    uint64_t pin_mask = 0;
    for (int k = 0; k < KEYD_KEY_COUNT; k++) {
        if (s_gpio[k].enabled) {
            pin_mask |= 1ULL << s_gpio[k].gpio;
        }
    }
    if (pin_mask == 0) {
        ESP_LOGW(TAG, "no key mapping on %s; physical key actions disabled", BOARD_NAME);
        return ESP_OK;
    }

    const gpio_config_t io = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "key gpio config failed");

    for (int k = 0; k < KEYD_KEY_COUNT; k++) {
        if (k == KEYD_KEY_PWR && BOARD_KEY_PWR_VIA_PMIC) {
            ESP_LOGI(TAG, "PWR using AXP2101 PKEY_SHORT_IRQ");
            continue;
        }
        if (s_gpio[k].enabled) {
            ESP_LOGI(TAG, "%s(GPIO%d)=%d", s_key_names[k], s_gpio[k].gpio,
                     (int)gpio_get_level(s_gpio[k].gpio));
        } else {
            ESP_LOGW(TAG, "%s not mapped on %s", s_key_names[k], BOARD_NAME);
        }
    }

    BaseType_t ok = xTaskCreate(keyd_poll_task, "keyd_poll", KEYD_TASK_STACK, NULL,
                                KEYD_TASK_PRIO, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "keyd poll task create failed");
    return ESP_OK;
}

void keyd_gpio_dump_levels(void)
{
    for (int k = 0; k < KEYD_KEY_COUNT; k++) {
        const keyd_gpio_desc_t *desc = &s_gpio[k];
        if (k == KEYD_KEY_PWR && BOARD_KEY_PWR_VIA_PMIC) {
            printf("PWR(AXP2101 IRQ)=enabled\n");
            continue;
        }
        if (desc->gpio == GPIO_NUM_NC) {
            printf("%s=unmapped\n", s_key_names[k]);
            continue;
        }
        printf("%s(GPIO%d)=%d%s\n", s_key_names[k], desc->gpio,
               (int)gpio_get_level(desc->gpio),
               desc->enabled ? "" : " action=unmapped");
    }
}
