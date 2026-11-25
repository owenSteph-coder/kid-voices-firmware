#include "kv_voice_process.h"
#include <math.h>
#include <string.h>

#define SILENCE_RMS 64.0          /* -54.2dBFS, evaluated after removing DC */
#define ACTIVITY_RMS 128.0        /* -48.2dBFS minimum 20ms activity */
#define MIN_ACTIVITY_SAMPLES 960u /* 60ms prevents a lone click becoming speech */
#define STATIONARY_MAX_GAIN 2.0   /* +6dB for unclassified stationary background */
#define NOISE_OUTPUT_RMS 512.0    /* -36.1dBFS estimated floor ceiling */
#define WINDOWS ((KV_VOICE_PROCESS_MAX_SAMPLES+KV_VOICE_PROCESS_WINDOW-1)/KV_VOICE_PROCESS_WINDOW)

double kv_voice_dbfs(double rms)
{
    return rms>0?20.0*log10(rms/32768.0):-120.0;
}
bool kv_voice_measure(const kv_pcm_view_t *view, kv_voice_metrics_t *m)
{
    if (!view || !m || view->frames>KV_VOICE_PROCESS_MAX_SAMPLES ||
        (view->frames && !view->data)) return false;
    memset(m,0,sizeof(*m));
    m->samples=view->frames;
    if (!view->frames) return true;
    int64_t sum=0;
    uint64_t squares=0;
    for (size_t i=0;i<view->frames;++i) {
        int32_t x=kv_pcm_read(view,i);
        unsigned magnitude=x<0?(unsigned)-x:(unsigned)x;
        sum+=x;
        squares+=(uint64_t)((int64_t)x*x);
        if (magnitude>m->peak) m->peak=magnitude;
        m->saturated+=magnitude>=32760;
    }
    m->dc=(double)sum/view->frames;
    double mean_square=(double)squares/view->frames;
    m->rms=sqrt(mean_square);
    m->ac_rms=sqrt(fmax(0.0,mean_square-m->dc*m->dc));
    return true;
}
static void sort_levels(float *levels,size_t count)
{
    /* At most 250 entries: bounded insertion sort, no library allocation. */
    for (size_t i=1;i<count;++i) {
        float value=levels[i];
        size_t at=i;
        while (at && levels[at-1]>value) {
            levels[at]=levels[at-1];
            --at;
        }
        levels[at]=value;
    }
}
static double window_energy(const int16_t *pcm,size_t start,size_t frames,double dc)
{
    double sum=0;
    for (size_t i=0;i<frames;++i) {
        double x=(double)pcm[start+i]-dc;
        sum+=x*x;
    }
    return sum;
}
/* A bounded autocorrelation check avoids treating sustained vowels/tones as
 * stationary noise. It is an energy/periodicity heuristic, NOT a speech VAD.
 * Search an interior local maximum, not correlation near lag zero. Only one
 * strongest 20ms frame is examined; no extra waveform buffer is required.
 */
static bool periodic_window(const int16_t *pcm,size_t frames,double dc)
{
    if (frames<KV_VOICE_PROCESS_WINDOW) return false;
    double previous_previous=0,previous=0;
    for (unsigned lag=32;lag<=240;++lag) {
        double cross=0,e1=0,e2=0;
        for (size_t i=lag;i<frames;++i) {
            double a=pcm[i]-dc,b=pcm[i-lag]-dc;
            cross+=a*b; e1+=a*a; e2+=b*b;
        }
        double correlation=e1>0 && e2>0?cross/sqrt(e1*e2):0;
        if (lag>=34 && previous>0.75 && previous>previous_previous && previous>=correlation) return true;
        previous_previous=previous;
        previous=correlation;
    }
    return false;
}
bool kv_voice_process(int16_t *pcm,size_t samples,kv_voice_process_report_t *r)
{
    if (!r || samples>KV_VOICE_PROCESS_MAX_SAMPLES || (samples && !pcm)) return false;
    memset(r,0,sizeof(*r));
    kv_pcm_view_t view={.data=(const uint8_t *)pcm,.frames=samples,.sample_rate=16000};
    if (!kv_voice_measure(&view,&r->raw)) return false;
    if (!samples) return true;
    /* A 1000-byte bounded workspace. Float energy ranking is sufficient;
     * means, squares, DC subtraction and final gain use wide arithmetic.
     */
    float levels[WINDOWS];
    size_t count=0,strongest_start=0,strongest_frames=0;
    double strongest_rms=0;
    for (size_t start=0;start<samples;start+=KV_VOICE_PROCESS_WINDOW) {
        size_t frames=samples-start;
        if (frames>KV_VOICE_PROCESS_WINDOW) frames=KV_VOICE_PROCESS_WINDOW;
        double rms=sqrt(window_energy(pcm,start,frames,r->raw.dc)/frames);
        levels[count++]=(float)rms;
        if (frames==KV_VOICE_PROCESS_WINDOW && rms>strongest_rms) {
            strongest_rms=rms; strongest_start=start; strongest_frames=frames;
        }
        for (size_t i=0;i<frames;++i) {
            double magnitude=fabs((double)pcm[start+i]-r->raw.dc);
            if (magnitude>r->centered_peak) r->centered_peak=magnitude;
        }
    }
    sort_levels(levels,count);
    r->noise_rms=levels[(count-1)/5]; /* p20; can contain speech, not a measured noise floor */
    double threshold=fmax(ACTIVITY_RMS,2.0*r->noise_rms),active_energy=0;
    for (size_t start=0;start<samples;start+=KV_VOICE_PROCESS_WINDOW) {
        size_t frames=samples-start;
        if (frames>KV_VOICE_PROCESS_WINDOW) frames=KV_VOICE_PROCESS_WINDOW;
        double energy=window_energy(pcm,start,frames,r->raw.dc);
        if (energy>=threshold*threshold*frames) {
            active_energy+=energy; r->active_samples+=frames;
        }
    }
    r->gain_cap=KV_VOICE_PROCESS_MAX_GAIN;
    if (r->active_samples>=MIN_ACTIVITY_SAMPLES) {
        r->mode=KV_NORMALIZE_ENERGY;
        r->active_rms=sqrt(active_energy/r->active_samples);
        r->gain_cap=fmin(r->gain_cap,fmax(STATIONARY_MAX_GAIN,
            NOISE_OUTPUT_RMS/fmax(1.0,r->noise_rms)));
    } else if (strongest_rms>=ACTIVITY_RMS && periodic_window(pcm+strongest_start,strongest_frames,r->raw.dc)) {
        r->mode=KV_NORMALIZE_PERIODIC;
        r->active_rms=strongest_rms;
    } else {
        r->mode=KV_NORMALIZE_STATIONARY;
        r->active_rms=r->raw.ac_rms;
        r->gain_cap=STATIONARY_MAX_GAIN;
    }
    bool silence=r->raw.ac_rms<SILENCE_RMS && r->active_samples<MIN_ACTIVITY_SAMPLES && r->mode!=KV_NORMALIZE_PERIODIC;
    if (silence || r->centered_peak==0) {
        r->mode=KV_NORMALIZE_SILENCE;
        r->applied_gain=0;
    } else {
        r->desired_gain=KV_VOICE_PROCESS_TARGET_RMS/fmax(1.0,r->active_rms);
        r->peak_gain=KV_VOICE_PROCESS_PEAK/r->centered_peak;
        r->applied_gain=fmin(r->desired_gain,fmin(r->peak_gain,r->gain_cap));
    }
    if (!isfinite(r->applied_gain) || r->applied_gain<0 || r->applied_gain>KV_VOICE_PROCESS_MAX_GAIN) return false;
    for (size_t i=0;i<samples;++i) {
        double y=((double)pcm[i]-r->raw.dc)*r->applied_gain;
        long value=lround(y); /* magnitude bounded before integer conversion */
        if (value>(long)KV_VOICE_PROCESS_PEAK) { value=KV_VOICE_PROCESS_PEAK; ++r->safety_clamps; }
        if (value<-(long)KV_VOICE_PROCESS_PEAK) { value=-(long)KV_VOICE_PROCESS_PEAK; ++r->safety_clamps; }
        pcm[i]=(int16_t)value;
    }
    return kv_voice_measure(&view,&r->processed);
}
const char *kv_voice_normalize_mode(kv_normalize_mode_t mode)
{
    switch (mode) {
    case KV_NORMALIZE_SILENCE: return "silence";
    case KV_NORMALIZE_ENERGY: return "energy";
    case KV_NORMALIZE_PERIODIC: return "periodic";
    case KV_NORMALIZE_STATIONARY: return "stationary_limited";
    default: return "unknown";
    }
}
