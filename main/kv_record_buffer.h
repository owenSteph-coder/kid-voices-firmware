#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KV_RECORD_RATE 16000u
#define KV_RECORD_SLOTS 4u
#define KV_RECORD_MIC_SLOT 0u /* ADC1/MIC1: first word of WS low; ES8389 fig2a/2e. */
#define KV_RECORD_MAX_SAMPLES (5u * KV_RECORD_RATE)
#define KV_RECORD_MAX_BYTES (KV_RECORD_MAX_SAMPLES * sizeof(int16_t))
typedef struct {
    uint64_t sum_squares;
    size_t samples, nonzero, saturated;
    unsigned peak;
} kv_pcm_stats_t;
typedef struct {
    int16_t *data;
    size_t capacity, samples;
    kv_pcm_stats_t slots[KV_RECORD_SLOTS];
} kv_record_buffer_t;

bool kv_record_buffer_init(kv_record_buffer_t *buffer, int16_t *data, size_t capacity);
/* Returns frames stored. Rejects partial frames, bad slot or insufficient space atomically. */
size_t kv_record_append(kv_record_buffer_t *buffer, const int16_t *wire, size_t words, unsigned slot);
void kv_pcm_stats_add(kv_pcm_stats_t *stats, int16_t sample);
/* Attenuate only when required to retain the established playback peak limit. */
int16_t kv_record_play_sample(int16_t sample, unsigned recording_peak, unsigned limit);
