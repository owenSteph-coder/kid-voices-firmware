#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KV_CONFIG_VERSION 1u
#define KV_DEVICE_ID_BYTES 16u
typedef struct {
    uint32_t version;
    char ssid[33],password[65],base_url[96],token[65];
    uint32_t heartbeat_s;
    uint8_t auto_connect;
    uint8_t reserved[3];
} kv_net_config_t;
void kv_config_defaults(kv_net_config_t *c);
bool kv_config_valid(const kv_net_config_t *c);
bool kv_wifi_credentials_valid(const char *ssid,const char *password);
bool kv_server_url_valid(const char *url);
bool kv_token_valid(const char *token);
void kv_secret_clear(void *data,size_t bytes);
void kv_device_id(char out[16],const uint8_t mac[6]);

typedef enum { KV_WIFI_DISCONNECTED,KV_WIFI_CONNECTING,KV_WIFI_CONNECTED,KV_WIFI_ERROR } kv_wifi_state_t;
typedef enum { KV_WIFI_WAIT,KV_WIFI_TRY,KV_WIFI_TIMEOUT } kv_wifi_step_t;
typedef struct { kv_wifi_state_t state; bool desired; unsigned failures; uint64_t due_ms; } kv_wifi_policy_t;
void kv_wifi_policy_init(kv_wifi_policy_t *p);
void kv_wifi_policy_connect(kv_wifi_policy_t *p,bool configured,uint64_t now);
void kv_wifi_policy_disconnect(kv_wifi_policy_t *p);
void kv_wifi_policy_lost(kv_wifi_policy_t *p,uint64_t now);
void kv_wifi_policy_ip(kv_wifi_policy_t *p);
kv_wifi_step_t kv_wifi_policy_tick(kv_wifi_policy_t *p,uint64_t now);
const char *kv_wifi_state_name(kv_wifi_state_t state);
uint32_t kv_retry_delay(unsigned failures);

typedef enum { KV_HTTP_HEALTH,KV_HTTP_REGISTER,KV_HTTP_HEARTBEAT } kv_http_operation_t;
typedef struct { bool healthy,registered; unsigned failures; uint64_t due_ms; } kv_server_policy_t;
void kv_server_policy_reset(kv_server_policy_t *p,uint64_t now);
kv_http_operation_t kv_server_policy_operation(const kv_server_policy_t *p);
void kv_server_policy_result(kv_server_policy_t *p,kv_http_operation_t op,bool ok,int status,uint64_t now,uint32_t interval_s);
