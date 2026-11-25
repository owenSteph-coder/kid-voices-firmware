#pragma once
#include "kv_message_manager.h"
typedef enum { KV_CMD_LIST,KV_CMD_INFO,KV_CMD_SELECT,KV_CMD_PLAY,KV_CMD_DELETE,
    KV_CMD_INIT,KV_CMD_CONFIRM_DELETE,KV_CMD_CONFIRM_INIT,KV_CMD_CANCEL } kv_storage_command_kind_t;
typedef struct { kv_storage_command_kind_t kind; char id[30]; uint32_t token; } kv_storage_command_t;
typedef struct { bool pending; kv_storage_command_kind_t kind; char id[30]; uint32_t token; uint64_t expires; } kv_storage_confirmation_t;
bool kv_storage_command_parse(int argc,const char *const *argv,kv_storage_command_t *command);
void kv_storage_confirmation_set(kv_storage_confirmation_t *c,kv_storage_command_kind_t kind,const char *id,uint32_t token,uint64_t now);
bool kv_storage_confirmation_take(kv_storage_confirmation_t *c,const kv_storage_command_t *command,uint64_t now);
