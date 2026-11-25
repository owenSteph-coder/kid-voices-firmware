#include "kv_audio_pcm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc,char **argv)
{
    assert(argc==2);
    FILE *file=fopen(argv[1],"rb");
    assert(file);
    fseek(file,0,SEEK_END);
    long length=ftell(file);
    assert(length>44);
    rewind(file);
    uint8_t *bytes=malloc((size_t)length);
    assert(bytes && fread(bytes,1,(size_t)length,file)==(size_t)length);
    fclose(file);
    kv_pcm_view_t view;
    assert(kv_pcm_wav_parse(bytes,(size_t)length,&view));
    assert(view.sample_rate==16000 && view.frames==31942);
    unsigned peak=0,nonzero=0;
    for (size_t n=0;n<view.frames;++n) {
        int sample=kv_pcm_read(&view,n);
        unsigned magnitude=sample<0?-sample:sample;
        if (magnitude>peak) peak=magnitude;
        nonzero+=sample!=0;
        int16_t frame[4];
        kv_pcm_pack_right((int16_t)sample,frame);
        assert(frame[0]==0 && frame[1]==0 && frame[2]==sample && frame[3]==0);
    }
    assert(peak==16384 && nonzero>view.frames/2);
    assert(kv_pcm_read(&view,view.frames)==0);
    /* Every truncated input is rejected, never treated as a partial voice. */
    for (size_t n=0;n<(size_t)length;++n) assert(!kv_pcm_wav_parse(bytes,n,&view));
    uint8_t saved=bytes[20]; bytes[20]=3;
    assert(!kv_pcm_wav_parse(bytes,(size_t)length,&view)); /* float PCM unsupported */
    bytes[20]=saved;
    saved=bytes[22]; bytes[22]=2;
    assert(!kv_pcm_wav_parse(bytes,(size_t)length,&view)); /* stereo unsupported */
    bytes[22]=saved;
    saved=bytes[40]; bytes[40]=255;
    assert(!kv_pcm_wav_parse(bytes,(size_t)length,&view)); /* odd data size */
    bytes[40]=saved;
    /* Valid padded unknown chunk before fmt/data. */
    uint8_t *padded=calloc(1,(size_t)length+10);
    memcpy(padded,bytes,12); memcpy(padded+12,"JUNK\1\0\0\0",8);
    memcpy(padded+22,bytes+12,(size_t)length-12);
    uint32_t riff=(uint32_t)length+2;
    for (unsigned k=0;k<4;++k) padded[4+k]=(uint8_t)(riff>>(8*k));
    assert(kv_pcm_wav_parse(padded,(size_t)length+10,&view));
    assert(view.frames==31942);
    assert(kv_pcm_envelope(0,16000,320,SIZE_MAX)==0);
    assert(kv_pcm_envelope(15999,16000,320,SIZE_MAX)==0);
    assert(kv_pcm_envelope(320,16000,320,SIZE_MAX)==1);
    assert(kv_pcm_envelope(1919,16000,320,1600)==0);
    for (size_t n=0;n<16000;++n) {
        float natural=kv_pcm_envelope(n,16000,320,SIZE_MAX);
        float stop=kv_pcm_envelope(n,16000,320,1600);
        assert(natural>=0 && natural<=1 && stop>=0 && stop<=natural);
        if (n>=1919) assert(stop==0);
    }
    free(bytes); free(padded);
    puts("PASS: embedded voice, all truncations, RIFF padding, rejected formats, right slot, fade and cancellation bounds");
    return 0;
}
