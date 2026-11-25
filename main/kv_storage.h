#pragma once
#include "esp_err.h"
#include "kv_fs.h"

#define KV_STORAGE_LABEL "kv_messages"
#define KV_STORAGE_OFFSET 0x110000u
#define KV_STORAGE_BYTES 0xf0000u
esp_err_t kv_storage_mount(void);
/* Explicit confirmation by caller; never formats nonblank media. */
esp_err_t kv_storage_initialize_blank_confirmed(void);
bool kv_storage_mounted(void);
const kv_fs_t *kv_storage_fs(void);
void kv_storage_log_info(void);
