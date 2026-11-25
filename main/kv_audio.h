#pragma once
#include "esp_err.h"
#include "kv_voice_state.h"
#include "kv_storage_commands.h"

/* Single worker owns the duplex I2S pair and one ES8389 instance, opened once. */
esp_err_t kv_audio_init(void);
esp_err_t kv_audio_control(kv_voice_control_t control);
kv_voice_state_t kv_audio_state(void);
/* Retained diagnostic API; MODE short plays the newest committed WAV. */
esp_err_t kv_audio_request_tone(void);
unsigned kv_audio_volume(void);
esp_err_t kv_audio_storage_command(const kv_storage_command_t *command);
