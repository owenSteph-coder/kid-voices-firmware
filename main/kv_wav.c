#include "kv_wav.h"
#include <string.h>

static uint16_t u16(const uint8_t *p) { return (uint16_t)p[0]|((uint16_t)p[1]<<8); }
uint32_t kv_wav_u32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
uint64_t kv_wav_u64(const uint8_t *p) { return kv_wav_u32(p)|((uint64_t)kv_wav_u32(p+4)<<32); }
void kv_wav_put32(uint8_t *p,uint32_t n) { for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(n>>(8*i)); }
void kv_wav_put64(uint8_t *p,uint64_t n) { for (unsigned i=0;i<8;++i) p[i]=(uint8_t)(n>>(8*i)); }
uint32_t kv_crc32(uint32_t crc,const void *data,size_t bytes)
{
    const uint8_t *p=data;
    for (size_t i=0;i<bytes;++i) {
        crc^=p[i];
        for (unsigned b=0;b<8;++b) crc=(crc>>1)^(0xedb88320u& (0u-(crc&1u)));
    }
    return crc;
}
bool kv_wav_scan(kv_wav_reader_t read,void *ctx,size_t bytes,kv_wav_info_t *out)
{
    if (!read || !out) return false;
    memset(out,0,sizeof(*out));
    uint8_t h[16];
    if (bytes<12 || !read(ctx,0,h,12) || memcmp(h,"RIFF",4) || memcmp(h+8,"WAVE",4)) return false;
    uint32_t riff=kv_wav_u32(h+4);
    if (riff<4 || (size_t)riff>bytes-8) return false;
    size_t limit=(size_t)riff+8,pos=12;
    bool fmt=false,data=false,metadata=false;
    while (pos<limit) {
        if (limit-pos<8 || !read(ctx,pos,h,8)) return false;
        uint32_t size=kv_wav_u32(h+4);
        pos+=8;
        if ((size_t)size>limit-pos) return false;
        if (!memcmp(h,"fmt ",4)) {
            if (fmt || size<16 || !read(ctx,pos,h,16) || u16(h)!=1 || u16(h+2)!=1 || u16(h+12)!=2 || u16(h+14)!=16) return false;
            uint32_t rate=kv_wav_u32(h+4);
            if (!rate || rate>UINT32_MAX/2 || kv_wav_u32(h+8)!=rate*2) return false;
            out->sample_rate=rate; fmt=true;
        } else if (!memcmp(h,"data",4)) {
            if (data || !size || (size&1)) return false;
            out->data_offset=pos; out->data_bytes=size; data=true;
        } else if (!memcmp(h,"kvmd",4)) {
            if (metadata) return false;
            metadata=true; out->metadata_offset=pos; out->metadata_bytes=size;
        }
        pos+=size;
        if (size&1) { if (pos==limit) return false; ++pos; }
    }
    out->riff_bytes=limit;
    return fmt && data;
}
void kv_wav_header(uint8_t h[44],uint32_t samples)
{
    memset(h,0,44);
    memcpy(h,"RIFF",4); kv_wav_put32(h+4,36+samples*2+KV_WAV_FOOTER_BYTES);
    memcpy(h+8,"WAVEfmt ",8); kv_wav_put32(h+16,16);
    h[20]=1; h[22]=1; kv_wav_put32(h+24,16000); kv_wav_put32(h+28,32000);
    h[32]=2; h[34]=16; memcpy(h+36,"data",4); kv_wav_put32(h+40,samples*2);
}
void kv_wav_footer(uint8_t f[36],const uint8_t device[6],uint64_t seq,uint32_t bytes,uint32_t crc)
{
    memset(f,0,36); memcpy(f,"kvmd",4); kv_wav_put32(f+4,28); kv_wav_put32(f+8,1);
    memcpy(f+12,device,6); kv_wav_put64(f+20,seq); kv_wav_put32(f+28,bytes); kv_wav_put32(f+32,crc);
}
bool kv_wav_footer_read(const uint8_t f[36],uint8_t device[6],uint64_t *seq,uint32_t *bytes,uint32_t *crc)
{
    if (memcmp(f,"kvmd",4) || kv_wav_u32(f+4)!=28 || kv_wav_u32(f+8)!=1 || f[18] || f[19]) return false;
    memcpy(device,f+12,6); *seq=kv_wav_u64(f+20); *bytes=kv_wav_u32(f+28); *crc=kv_wav_u32(f+32);
    return *seq!=0;
}
