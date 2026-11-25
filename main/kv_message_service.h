#pragma once
#include "kv_storage_commands.h"
/* Called only by the audio owner, outside capture/playback DMA operations. */
void kv_message_service_start(void);
void kv_message_service_refresh(void);
bool kv_message_service_can_record(void);
bool kv_message_service_has_message(void);
kv_store_result_t kv_message_service_prepare_record(void);
void kv_message_service_played(void);
kv_store_result_t kv_message_service_save(const int16_t *pcm,size_t samples);
kv_store_result_t kv_message_service_latest(int16_t *pcm,size_t capacity,size_t *samples);
kv_store_result_t kv_message_service_execute(const kv_storage_command_t *cmd,int16_t *pcm,size_t capacity,size_t *samples,bool *play);
