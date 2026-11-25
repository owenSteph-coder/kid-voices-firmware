#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdbool.h>
esp_err_t kv_messaging_init(void);
esp_err_t kv_messaging_console_register(void);
/* Snapshot lookup; no NVS or filesystem activity in the audio owner. */
const char *kv_messaging_direction(const char *local);
/* Internal bridge only: execute NVS writes in the idle audio/storage owner. */
esp_err_t kv_messaging_store_owned(const char *key,const void *payload,size_t bytes);
/* Audio/filesystem owner only; no network/RPC. Disabled test capture stays local. */
esp_err_t kv_messaging_recorded_owned(const char *id);
esp_err_t kv_messaging_new_record_owned(bool consume,char id[30]);
bool kv_messaging_reclaimable_owned(const char *id);
esp_err_t kv_messaging_heard_owned(const char *id);
esp_err_t kv_messaging_reset_owned(void);
