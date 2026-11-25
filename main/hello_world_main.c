#include <inttypes.h>
#include "esp_log.h"
#include "kv_buttons.h"
#include "kv_audio.h"
#include "kv_console.h"
#include "kv_network.h"
#include "kv_messaging.h"

static const char *TAG="kid_voices";

static void handle_button(const kv_button_event_t *event)
{
    kv_voice_control_t control;
    switch (event->button) {
    case KV_BUTTON_SET:
        if (event->type==KV_BUTTON_PRESSED) control=KV_SET_DOWN;
        else if (event->type==KV_BUTTON_RELEASED) control=KV_SET_UP;
        else return; /* Hold cannot re-arm SET after stop/limit. */
        break;
    case KV_BUTTON_MODE:
        if (event->type==KV_BUTTON_PRESSED) control=KV_MODE_DOWN;
        else if (event->type==KV_BUTTON_RELEASED) control=KV_MODE_UP;
        else if (event->type==KV_BUTTON_LONG_PRESSED) control=KV_MODE_LONG;
        else return;
        break;
    case KV_BUTTON_VOLP:
    case KV_BUTTON_VOLM:
        if (event->type!=KV_BUTTON_PRESSED) return;
        control=event->button==KV_BUTTON_VOLP?KV_VOLUME_UP:KV_VOLUME_DOWN;
        break;
    default: return;
    }
    esp_err_t rc=kv_audio_control(control);
    if (rc!=ESP_OK) ESP_LOGW(TAG,"Control unavailable: %s STATE=%s",esp_err_to_name(rc),kv_voice_state_name(kv_audio_state()));
}
void app_main(void)
{
    ESP_LOGW(TAG,"KID VOICES - OPENWA MVP");
    ESP_LOGW(TAG,"DEMO READY FIX");
    esp_err_t rc=kv_buttons_init();
    if (rc!=ESP_OK) {
        ESP_LOGE(TAG,"Buttons initialization failed: %s",esp_err_to_name(rc));
        return;
    }
    rc=kv_audio_init();
    if (rc!=ESP_OK) ESP_LOGE(TAG,"Audio initialization failed: %s; buttons remain active",esp_err_to_name(rc));
    rc=kv_network_init();
    if (rc!=ESP_OK) ESP_LOGE(TAG,"Network task unavailable: %s; audio/storage remain active",esp_err_to_name(rc));
    rc=kv_messaging_init();
    if (rc!=ESP_OK) ESP_LOGE(TAG,"Voice messaging unavailable: %s; validated audio/network retained",esp_err_to_name(rc));
    rc=kv_console_init();
    if (rc!=ESP_OK) ESP_LOGE(TAG,"Serial console initialization failed: %s",esp_err_to_name(rc));
    ESP_LOGI(TAG,"SET hold=record, release=process/save/test-send when enabled (max5s); MODE short=newest INCOMING, hold1500ms=reference; VOL+/- manual60..86; SET during playback only stops; serial: storage/messages");
    QueueHandle_t queue=kv_buttons_get_event_queue();
    kv_button_event_t event;
    while (true) {
        if (xQueueReceive(queue,&event,portMAX_DELAY)==pdTRUE) {
            handle_button(&event);
            ESP_LOGI(TAG,"%s %s tick=%" PRIu32,kv_button_name(event.button),
                kv_button_event_name(event.type),(uint32_t)event.tick);
        }
    }
}
