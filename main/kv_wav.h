#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KV_WAV_HEADER_BYTES 44u
#define KV_WAV_FOOTER_BYTES 36u
#define KV_WAV_OVERHEAD (KV_WAV_HEADER_BYTES+KV_WAV_FOOTER_BYTES)
typedef bool (*kv_wav_reader_t)(void *ctx,size_t offset,void *dst,size_t bytes);
typedef struct {
    size_t riff_bytes,data_offset,data_bytes,metadata_offset,metadata_bytes;
    uint32_t sample_rate;
} kv_wav_info_t;
/* Shared RIFF scanner used for both embedded WAV and stored files. Mono PCM16. */
bool kv_wav_scan(kv_wav_reader_t read,void *ctx,size_t bytes,kv_wav_info_t *info);
uint32_t kv_crc32(uint32_t state,const void *data,size_t bytes);
void kv_wav_header(uint8_t header[44],uint32_t samples);
/* Footer carries version, device MAC, sequence, PCM byte count and CRC32.
 * CRC covers header+PCM+first32 footer bytes; initial/final xor = 0xffffffff.
 */
void kv_wav_footer(uint8_t footer[36],const uint8_t device[6],uint64_t sequence,uint32_t pcm_bytes,uint32_t crc);
bool kv_wav_footer_read(const uint8_t footer[36],uint8_t device[6],uint64_t *sequence,uint32_t *pcm_bytes,uint32_t *crc);
uint32_t kv_wav_u32(const uint8_t *p);
uint64_t kv_wav_u64(const uint8_t *p);
void kv_wav_put32(uint8_t *p,uint32_t value);
void kv_wav_put64(uint8_t *p,uint64_t value);
