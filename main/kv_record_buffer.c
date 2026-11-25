#include "kv_record_buffer.h"
#include <string.h>

bool kv_record_buffer_init(kv_record_buffer_t *b, int16_t *data, size_t capacity)
{
    if (!b || !data || !capacity || capacity > KV_RECORD_MAX_SAMPLES) return false;
    memset(b, 0, sizeof(*b));
    b->data = data;
    b->capacity = capacity;
    return true;
}
void kv_pcm_stats_add(kv_pcm_stats_t *s, int16_t sample)
{
    int32_t value = sample;
    unsigned magnitude = value < 0 ? (unsigned)-value : (unsigned)value;
    if (magnitude > s->peak) s->peak = magnitude;
    s->sum_squares += (uint64_t)((int64_t)value * value);
    ++s->samples;
    s->nonzero += value != 0;
    s->saturated += magnitude >= 32760; /* within 8 codes of a PCM16 rail */
}
size_t kv_record_append(kv_record_buffer_t *b, const int16_t *wire, size_t words, unsigned slot)
{
    if (!b || !b->data || !wire || slot >= KV_RECORD_SLOTS || words % KV_RECORD_SLOTS ||
        b->samples > b->capacity || b->capacity > KV_RECORD_MAX_SAMPLES) return 0;
    size_t frames = words / KV_RECORD_SLOTS;
    if (frames > b->capacity - b->samples) return 0;
    for (size_t n = 0; n < frames; ++n) {
        for (unsigned c = 0; c < KV_RECORD_SLOTS; ++c)
            kv_pcm_stats_add(&b->slots[c], wire[n * KV_RECORD_SLOTS + c]);
        b->data[b->samples++] = wire[n * KV_RECORD_SLOTS + slot];
    }
    return frames;
}
int16_t kv_record_play_sample(int16_t sample, unsigned peak, unsigned limit)
{
    if (!limit || limit > 32767 || peak > 32768) return 0;
    int32_t value = sample;
    if (peak > limit) value = (int32_t)((int64_t)value * limit / peak);
    if (value > (int32_t)limit) value = (int32_t)limit;
    if (value < -(int32_t)limit) value = -(int32_t)limit;
    return (int16_t)value;
}
