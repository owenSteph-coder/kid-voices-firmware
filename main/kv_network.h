#pragma once
#include "esp_err.h"
#include "kv_net_policy.h"
typedef enum { KV_NET_WIFI_STATUS,KV_NET_WIFI_CONFIG,KV_NET_CONNECT,KV_NET_DISCONNECT,
    KV_NET_FORGET_PREVIEW,KV_NET_FORGET_CONFIRM,KV_NET_SERVER_CONFIG,KV_NET_SERVER_STATUS,
    KV_NET_PING,KV_NET_INTERVAL } kv_network_command_kind_t;
typedef struct {
    kv_network_command_kind_t kind;
    char ssid[33],password[65],url[96],token[65];
    uint32_t value;
} kv_network_command_t;
esp_err_t kv_network_init(void);
/* Queue copy only; no NVS/HTTP/driver calls in the console or audio task. */
esp_err_t kv_network_submit(const kv_network_command_t *command);
