#pragma once
#include "esp_err.h"
#include "kv_net_protocol.h"
typedef struct { esp_err_t error; int status; bool valid; size_t response_bytes; } kv_http_result_t;
kv_http_result_t kv_http_request(const kv_net_config_t *config,const char *id,kv_http_operation_t operation,uint64_t uptime_s);
