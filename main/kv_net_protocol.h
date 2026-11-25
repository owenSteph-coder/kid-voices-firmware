#pragma once
#include "kv_net_policy.h"
#define KV_HTTP_BODY_MAX 384u
bool kv_http_response_valid(kv_http_operation_t op,const char *body,size_t bytes,const char *device_id);
bool kv_http_payload(kv_http_operation_t op,const char *id,uint64_t uptime_s,uint32_t interval_s,char *out,size_t capacity);
