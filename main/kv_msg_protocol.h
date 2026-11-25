#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
typedef struct { char id[33],sha[65]; uint32_t bytes; } kv_msg_inbox_t;
cJSON *kv_msg_json_parse(const char *body,size_t bytes);
bool kv_msg_receipt_valid(const cJSON *root,const char *sha,size_t bytes);
bool kv_msg_ack_valid(const cJSON *root,const char *remote);
/* -1 invalid,0 empty inbox,1 one authorized bounded message. */
int kv_msg_inbox(const cJSON *root,kv_msg_inbox_t *out);
