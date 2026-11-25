#include "kv_audio_pcm.h"
#include "kv_wav.h"
#include <string.h>

static uint16_t le16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static bool read_memory(void *ctx,size_t offset,void *dst,size_t bytes)
{
    const kv_pcm_view_t *memory=ctx;
    if (offset>memory->frames || bytes>memory->frames-offset) return false;
    memcpy(dst,memory->data+offset,bytes);
    return true;
}
bool kv_pcm_wav_parse(const uint8_t *wav,size_t bytes,kv_pcm_view_t *out)
{
    if (!out) return false;
    memset(out,0,sizeof(*out));
    if (!wav) return false;
    kv_pcm_view_t memory={.data=wav,.frames=bytes};
    kv_wav_info_t info;
    if (!kv_wav_scan(read_memory,&memory,bytes,&info)) return false;
    out->data=wav+info.data_offset;
    out->frames=info.data_bytes/2;
    out->sample_rate=info.sample_rate;
    return true;
}
int16_t kv_pcm_read(const kv_pcm_view_t *pcm, size_t frame)
{
    if (!pcm || !pcm->data || frame >= pcm->frames) return 0;
    return (int16_t)le16(pcm->data + 2 * frame);
}

float kv_pcm_envelope(size_t frame, size_t total, size_t fade, size_t stop_frame)
{
    if (frame >= total || fade < 2) return 0;
    float env = 1;
    if (frame < fade) env = (float)frame / (fade - 1);
    size_t remaining = total - 1 - frame;
    if (remaining < fade) {
        float tail = (float)remaining / (fade - 1);
        if (tail < env) env = tail;
    }
    if (stop_frame != SIZE_MAX && frame >= stop_frame) {
        size_t elapsed = frame - stop_frame;
        float stop = elapsed >= fade - 1 ? 0 : 1.0f - (float)elapsed / (fade - 1);
        if (stop < env) env = stop;
    }
    return env;
}

void kv_pcm_pack_right(int16_t sample, int16_t frame[4])
{
    frame[0] = 0;
    frame[1] = 0;
    frame[2] = sample;
    frame[3] = 0;
}
