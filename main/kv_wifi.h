#pragma once
#include "esp_err.h"
#include "kv_net_policy.h"
typedef enum { KV_WIFI_EVENT_IP,KV_WIFI_EVENT_LOST,KV_WIFI_EVENT_OVERFLOW } kv_wifi_event_kind_t;
typedef struct { kv_wifi_event_kind_t kind; int reason; } kv_wifi_event_t;
esp_err_t kv_wifi_begin(const kv_net_config_t *config);
esp_err_t kv_wifi_stop(void);
bool kv_wifi_event(kv_wifi_event_t *event);
esp_err_t kv_wifi_info(char ip[16],int *rssi);
