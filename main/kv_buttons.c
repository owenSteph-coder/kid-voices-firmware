#include "kv_buttons.h"
#include "bsp/esp32_s31_korvo_1.h"
#include "iot_button.h"

static QueueHandle_t s_queue;
static bool s_initialized;
static bool s_init_attempted;
static button_handle_t s_buttons[BSP_BUTTON_NUM];

typedef struct {
    bsp_button_t bsp_id;
    kv_button_id_t id;
} button_binding_t;

static const button_binding_t s_bindings[] = {
    /* BSP 1.1.0 identifiers differ from the physical labels on the tested
     * ESP32-S31-Korvo-1 V1.1. Translate here, before publishing events.
     * Keep BSP handle indices and ADC thresholds unchanged. See BUTTONS.md.
     */
    {BSP_BUTTON_VOLP, KV_BUTTON_SET},
    {BSP_BUTTON_VOLM, KV_BUTTON_MODE},
    {BSP_BUTTON_MODE, KV_BUTTON_VOLM},
    {BSP_BUTTON_SET, KV_BUTTON_VOLP},
};

/* Called by button's timer task, not an ISR. Never block here. */
static void on_button(void *handle, void *user_data)
{
    const button_binding_t *binding = user_data;
    kv_button_event_t event = {
        .button = binding->id,
        .tick = xTaskGetTickCount(),
    };
    switch (iot_button_get_event(handle)) {
    case BUTTON_PRESS_DOWN: event.type = KV_BUTTON_PRESSED; break;
    case BUTTON_PRESS_UP: event.type = KV_BUTTON_RELEASED; break;
    case BUTTON_LONG_PRESS_START: event.type = KV_BUTTON_LONG_PRESSED; break;
    default: return;
    }
    (void)xQueueSend(s_queue, &event, 0);
}

esp_err_t kv_buttons_init(void)
{
    if (s_init_attempted) {
        return ESP_ERR_INVALID_STATE;
    }
    s_init_attempted = true;
    s_queue = xQueueCreate(32, sizeof(kv_button_event_t));
    if (!s_queue) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = bsp_iot_button_create(s_buttons, NULL, BSP_BUTTON_NUM);
    if (err != ESP_OK) {
        return err;
    }
    const button_event_t events[] = {
        BUTTON_PRESS_DOWN, BUTTON_PRESS_UP, BUTTON_LONG_PRESS_START,
    };
    for (size_t i = 0; i < sizeof(s_bindings) / sizeof(s_bindings[0]); ++i) {
        for (size_t j = 0; j < sizeof(events) / sizeof(events[0]); ++j) {
            err = iot_button_register_cb(s_buttons[s_bindings[i].bsp_id],
                                        events[j], NULL, on_button,
                                        (void *)&s_bindings[i]);
            if (err != ESP_OK) {
                return err;
            }
        }
    }
    s_initialized = true;
    return ESP_OK;
}

QueueHandle_t kv_buttons_get_event_queue(void)
{
    return s_initialized ? s_queue : NULL;
}

const char *kv_button_name(kv_button_id_t button)
{
    switch (button) {
    case KV_BUTTON_SET: return "SET";
    case KV_BUTTON_MODE: return "MODE";
    case KV_BUTTON_VOLP: return "VOLP";
    case KV_BUTTON_VOLM: return "VOLM";
    default: return "UNKNOWN";
    }
}

const char *kv_button_event_name(kv_button_event_type_t type)
{
    switch (type) {
    case KV_BUTTON_PRESSED: return "PRESSED";
    case KV_BUTTON_RELEASED: return "RELEASED";
    case KV_BUTTON_LONG_PRESSED: return "LONG_PRESSED";
    default: return "UNKNOWN";
    }
}
