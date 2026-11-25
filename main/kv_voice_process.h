#pragma once
#include "kv_audio_pcm.h"

#define KV_VOICE_PROCESS_MAX_SAMPLES 80000u
#define KV_VOICE_PROCESS_WINDOW 320u
#define KV_VOICE_PROCESS_PEAK 16384u
#define KV_VOICE_PROCESS_TARGET_RMS 4096.0
#define KV_VOICE_PROCESS_MAX_GAIN 16.0

typedef struct {
    size_t samples, saturated;
    unsigned peak;
    double dc, rms, ac_rms;
} kv_voice_metrics_t;
typedef enum {
    KV_NORMALIZE_SILENCE, KV_NORMALIZE_ENERGY,
    KV_NORMALIZE_PERIODIC, KV_NORMALIZE_STATIONARY
} kv_normalize_mode_t;
typedef struct {
    kv_voice_metrics_t raw, processed;
    kv_normalize_mode_t mode;
    double centered_peak, active_rms, noise_rms;
    double desired_gain, peak_gain, gain_cap, applied_gain;
    size_t active_samples, safety_clamps;
} kv_voice_process_report_t;

bool kv_voice_measure(const kv_pcm_view_t *pcm, kv_voice_metrics_t *metrics);
/* One offline, in-place pass per new recording. No allocation or time stretching.
 * Whole-message DC removal, RMS target, global peak and gain caps. Do not run
 * again for subsequent playbacks of the same message.
 */
bool kv_voice_process(int16_t *pcm, size_t samples, kv_voice_process_report_t *report);
const char *kv_voice_normalize_mode(kv_normalize_mode_t mode);
double kv_voice_dbfs(double rms);
