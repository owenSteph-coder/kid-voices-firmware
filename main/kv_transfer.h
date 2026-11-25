#pragma once
#include "kv_message_manager.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
typedef enum { KV_X_INFO,KV_X_READ,KV_X_RESERVE,KV_X_BEGIN,KV_X_WRITE,KV_X_COMMIT,KV_X_ABORT,KV_X_PERSIST,
               KV_X_NEW_PEEK,KV_X_NEW_DONE,KV_X_RESET_DEMO } kv_transfer_op_t;
typedef struct {
    kv_transfer_op_t op;
    char id[30];
    size_t offset,bytes,total,samples;
    uint8_t data[1024];
    kv_store_result_t result;
    SemaphoreHandle_t done;
    const void *payload;
    size_t payload_bytes;
    const char *key;
} kv_transfer_t;
/* One persistent request, owned by messaging worker until audio acknowledges.
 * No network I/O executes in the audio owner. Busy capture/playback fails fast. */
esp_err_t kv_audio_transfer(kv_transfer_t *request);
void kv_message_service_transfer(kv_transfer_t *request);
