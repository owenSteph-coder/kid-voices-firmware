#include "kv_voice_process.h"
#include "kv_record_buffer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 32000u
static int16_t data[KV_VOICE_PROCESS_MAX_SAMPLES+2];
static uint32_t random_state=12345;
static int noise(int amplitude)
{
    random_state=random_state*1664525u+1013904223u;
    return (int)((random_state>>8)%(unsigned)(2*amplitude+1))-amplitude;
}
static void voice(size_t count,int amplitude,int dc,bool pauses,int noise_peak)
{
    for (size_t i=0;i<count;++i) {
        bool active=!pauses || (i>=count/4 && i<3*count/4);
        double wave=active?amplitude*sin(6.283185307179586*200*i/16000):0;
        long value=lround(wave)+dc+(noise_peak?noise(noise_peak):0);
        assert(value>=-32768 && value<=32767);
        data[i]=(int16_t)value;
    }
}
static kv_voice_process_report_t process(size_t count)
{
    kv_voice_process_report_t r;
    assert(kv_voice_process(data,count,&r));
    assert(r.raw.samples==count && r.processed.samples==count);
    assert(isfinite(r.applied_gain) && r.applied_gain>=0 && r.applied_gain<=16);
    assert(r.processed.peak<=16384 && r.processed.saturated==0);
    assert(r.safety_clamps==0);
    assert(fabs(r.processed.dc)<=0.51);
    for (size_t i=0;i<count;++i) assert(data[i]>=-16384 && data[i]<=16384);
    return r;
}
static void reference_test(const char *path)
{
    FILE *f=fopen(path,"rb"); assert(f);
    assert(fseek(f,0,SEEK_END)==0);
    long size=ftell(f); assert(size>44);
    rewind(f);
    uint8_t *bytes=malloc((size_t)size),*saved=malloc((size_t)size);
    assert(bytes && saved && fread(bytes,1,(size_t)size,f)==(size_t)size);
    fclose(f); memcpy(saved,bytes,(size_t)size);
    kv_pcm_view_t view; assert(kv_pcm_wav_parse(bytes,(size_t)size,&view));
    kv_voice_metrics_t m; assert(kv_voice_measure(&view,&m));
    assert(m.samples==31942 && m.peak==16384 && m.rms>1700 && m.rms<1900);
    assert(memcmp(bytes,saved,(size_t)size)==0);
    printf("REF_WAV native: peak=%u RMS=%.2f RMS_dBFS=%.2f DC=%.3f\n",m.peak,m.rms,kv_voice_dbfs(m.rms),m.dc);
    free(saved); free(bytes);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    reference_test(argv[1]);
    voice(N,800,0,true,0);
    kv_voice_process_report_t low=process(N);
    assert(low.mode==KV_NORMALIZE_ENERGY && low.applied_gain>5 && low.applied_gain<10);
    assert(fabs(low.processed.rms-low.raw.ac_rms*low.applied_gain)<1);
    assert(low.processed.rms>2800 && low.processed.rms<3000);
    printf("LOW voice: RAW RMS=%.2f processed=%.2f gain=%.3f peak=%u\n",low.raw.rms,low.processed.rms,low.applied_gain,low.processed.peak);

    voice(N,200,0,true,0);
    kv_voice_process_report_t capped=process(N);
    assert(capped.mode==KV_NORMALIZE_ENERGY && fabs(capped.applied_gain-16)<1e-6);
    voice(N,800,0,false,0);
    kv_voice_process_report_t sustained=process(N);
    assert(sustained.mode==KV_NORMALIZE_PERIODIC && sustained.applied_gain>5);

    voice(N,30000,0,true,0);
    kv_voice_process_report_t high=process(N);
    assert(high.applied_gain<1 && high.raw.peak==30000);
    voice(N,800,5000,true,0);
    kv_voice_process_report_t dc=process(N);
    assert(fabs(dc.raw.dc-5000)<0.01 && dc.processed.rms>2800);

    memset(data,0,sizeof(data));
    kv_voice_process_report_t silence=process(N);
    assert(silence.mode==KV_NORMALIZE_SILENCE && silence.applied_gain==0 && silence.processed.rms==0);
    for (size_t i=0;i<80000;++i) data[i]=32767; /* >int32 sum, raw RMS is entirely DC */
    kv_voice_process_report_t constant=process(80000);
    assert(constant.raw.dc==32767 && constant.raw.saturated==80000 && constant.processed.peak==0);
    for (size_t i=0;i<N;++i) data[i]=(int16_t)(12000+noise(40));
    kv_voice_process_report_t quiet_noise=process(N);
    assert(quiet_noise.mode==KV_NORMALIZE_SILENCE && quiet_noise.processed.rms==0);
    for (size_t i=0;i<N;++i) data[i]=(int16_t)noise(400);
    kv_voice_process_report_t background=process(N);
    assert(background.mode==KV_NORMALIZE_STATIONARY && background.applied_gain<=2);
    printf("BACKGROUND: mode=%s gain=%.3f RAW RMS=%.2f processed=%.2f\n",kv_voice_normalize_mode(background.mode),background.applied_gain,background.raw.rms,background.processed.rms);
    voice(N,800,0,true,80);
    kv_voice_process_report_t speech_noise=process(N);
    assert(speech_noise.mode==KV_NORMALIZE_ENERGY && speech_noise.applied_gain>4);

    /* A full-scale transient must constrain the entire message, not clip it. */
    voice(N,800,0,true,0); data[N/2]=32767;
    kv_voice_process_report_t transient=process(N);
    assert(transient.applied_gain<1 && transient.processed.peak==16384);
    for (size_t i=0;i<80000;++i) data[i]=(i&1)?32767:-32768;
    kv_voice_process_report_t clipped=process(80000);
    assert(clipped.raw.saturated==80000 && clipped.processed.peak<=16384);
    for (size_t i=0;i<80000;++i) data[i]=-32768;
    data[79999]=32767;
    kv_voice_process_report_t asym=process(80000);
    assert(asym.centered_peak>65534 && asym.processed.peak==16384);

    /* Exhaust the input alphabet; replay uses processed samples, never RAW peak. */
    for (int i=0;i<65536;++i) data[i]=(int16_t)(i-32768);
    kv_voice_process_report_t alphabet=process(65536);
    assert(alphabet.raw.peak==32768);
    uint64_t checksum=0;
    for (unsigned pass=0;pass<2;++pass) {
        uint64_t current=0;
        for (size_t i=0;i<65536;++i) {
            int source=data[i];
            assert(source>=-16384 && source<=16384);
            int16_t frame[4];
            int16_t sample=(int16_t)(source*kv_pcm_envelope(i,65536,320,SIZE_MAX));
            kv_pcm_pack_right(sample,frame);
            assert(frame[0]==0 && frame[1]==0 && frame[2]==sample && frame[3]==0);
            current+=(uint64_t)((int64_t)sample*sample);
        }
        if (!pass) checksum=current;
        else assert(current==checksum);
    }
    const size_t lengths[]={1,2,79,80,319,320,321,31942,80000};
    for (size_t j=0;j<sizeof(lengths)/sizeof(lengths[0]);++j) {
        size_t n=lengths[j];
        voice(n,800,1000,false,0); data[n]=11111;
        kv_voice_process_report_t r=process(n);
        assert(r.processed.samples==n && data[n]==11111);
    }
    kv_voice_process_report_t empty;
    assert(kv_voice_process(NULL,0,&empty) && empty.processed.samples==0);
    data[0]=123;
    assert(!kv_voice_process(data,80001,&empty) && data[0]==123);
    assert(!kv_voice_process(NULL,1,&empty));
    assert(!kv_voice_process(data,1,NULL));
    for (unsigned run=0;run<30;++run) {
        for (size_t i=0;i<80000;++i) data[i]=(int16_t)noise(32767);
        process(80000);
    }
    puts("PASS: low/high level, sustained voice, silence, noise, clipped/asymmetric PCM, DC, RMS/peak/gain bounds, full PCM16 alphabet, duration, replay, invalid sizes and 30 full-length random messages");
    return 0;
}
