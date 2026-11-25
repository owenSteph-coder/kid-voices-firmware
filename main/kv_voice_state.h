#pragma once
#include <stdbool.h>

typedef enum { KV_IDLE, KV_RECORDING, KV_MESSAGE_READY, KV_PLAYING, KV_ERROR } kv_voice_state_t;
typedef enum {
    KV_SET_DOWN, KV_SET_UP, KV_MODE_DOWN, KV_MODE_LONG, KV_MODE_UP,
    KV_VOLUME_UP, KV_VOLUME_DOWN, KV_TONE_REQUEST
} kv_voice_control_t;
typedef enum {
    KV_ACTION_NONE, KV_ACTION_RECORD, KV_ACTION_PLAY_MESSAGE,
    KV_ACTION_PLAY_REFERENCE, KV_ACTION_STOP, KV_ACTION_VOLUME_UP,
    KV_ACTION_VOLUME_DOWN, KV_ACTION_NO_MESSAGE, KV_ACTION_TONE
} kv_voice_action_t;
typedef struct {
    kv_voice_state_t state;
    bool has_message, set_held, mode_held, mode_valid, mode_long, stop_requested;
} kv_voice_machine_t;

void kv_voice_machine_init(kv_voice_machine_t *machine);
kv_voice_action_t kv_voice_control(kv_voice_machine_t *machine, kv_voice_control_t control);
void kv_voice_finished(kv_voice_machine_t *machine, bool success, bool recorded_samples);
const char *kv_voice_state_name(kv_voice_state_t state);
