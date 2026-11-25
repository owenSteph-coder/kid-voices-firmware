#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t frames;
    uint32_t sample_rate;
} kv_pcm_view_t;

/* Bounded RIFF parser: PCM mono16 only, skips unknown and padded chunks. */
bool kv_pcm_wav_parse(const uint8_t *wav, size_t bytes, kv_pcm_view_t *out);
int16_t kv_pcm_read(const kv_pcm_view_t *pcm, size_t frame);
float kv_pcm_envelope(size_t frame, size_t total, size_t fade, size_t stop_frame);
void kv_pcm_pack_right(int16_t sample, int16_t frame[4]);
