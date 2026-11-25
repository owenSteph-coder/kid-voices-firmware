#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/* Physical button labels, independent of the BSP's ADC identifiers. */
typedef enum {
    KV_BUTTON_SET, KV_BUTTON_MODE, KV_BUTTON_VOLP, KV_BUTTON_VOLM,
} kv_button_id_t;

typedef enum {
    KV_BUTTON_PRESSED, KV_BUTTON_RELEASED, KV_BUTTON_LONG_PRESSED,
} kv_button_event_type_t;

typedef struct {
    kv_button_id_t button;
    kv_button_event_type_t type;
    TickType_t tick;
} kv_button_event_t;

/* Initialize once from app_main. On failure, stop rather than retry. */
esp_err_t kv_buttons_init(void);
/* Module-owned queue, single consumer; NULL before successful init.
 * Capacity: 32 events. New events are dropped if the queue is full. */
QueueHandle_t kv_buttons_get_event_queue(void);
const char *kv_button_name(kv_button_id_t button);
const char *kv_button_event_name(kv_button_event_type_t type);
