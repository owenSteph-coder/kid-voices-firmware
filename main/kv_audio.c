/* MESSAGE STORAGE V1: preserve validated V2 capture/TDM/processing/playback.
 * Application recording/playback is exclusive; clocks and ADC/DAC stay open.
 */
#include "kv_audio.h"
#include "kv_audio_pcm.h"
#include "kv_record_buffer.h"
#include "kv_voice_process.h"
#include "kv_message_service.h"
#include "kv_transfer.h"
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "bsp/esp32_s31_korvo_1.h"
#include "driver/gpio.h"
#include "driver/i2s_tdm.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#if !CONFIG_IDF_TARGET_ESP32S31 || !SOC_I2S_SUPPORTS_TDM
#error "Kid Voices requires ESP32-S31 native TDM support"
#endif
#define RATE 16000
#define SLOTS 4
#define BLOCK 80
#define FADE 320
#define PEAK_LIMIT 16384
#define DMA_FRAMES 160
#define DMA_DESCRIPTORS 3
#define WRITE_TIMEOUT_MS 100
typedef struct { uint8_t api, reg; } level_t;
/* Default curve + BSP -3.609dB hw compensation, quantized by installed driver. */
static const level_t LEVELS[]={{60,0x9e},{64,0xa2},{68,0xa6},{72,0xaa},
                              {76,0xae},{80,0xb2},{84,0xb6},{86,0xb8}};
typedef struct {
    kv_voice_action_t action;
    unsigned level;
    bool storage_command;
    kv_storage_command_t command;
    kv_transfer_t *transfer;
} request_t;
static const char *TAG="kv_audio";
static i2s_chan_handle_t s_tx, s_rx;
static esp_codec_dev_handle_t s_codec;
static bool s_open_attempted, s_initialized, s_ready, s_capture_active;
static bool s_job_busy,s_storage_can_record,s_transfer_pending;
static unsigned s_rx_overflows;
static kv_voice_machine_t s_machine;
static kv_record_buffer_t s_recording;
static unsigned s_level;
static unsigned s_applied_level; /* Worker-owned; volume selection need not touch the codec. */
static QueueHandle_t s_requests;
static portMUX_TYPE s_lock=portMUX_INITIALIZER_UNLOCKED;
static int16_t s_block[BLOCK*SLOTS];
static kv_pcm_view_t s_voice;
static kv_voice_metrics_t s_reference_metrics;
static kv_voice_process_report_t s_process_report;
extern const uint8_t voice_start[] asm("_binary_voice_sample_wav_start");
extern const uint8_t voice_end[] asm("_binary_voice_sample_wav_end");

static bool stopped(void)
{
    portENTER_CRITICAL(&s_lock);
    bool stop=s_machine.stop_requested;
    portEXIT_CRITICAL(&s_lock);
    return stop;
}
static esp_err_t codec_result(const char *op,int rc)
{
    if (rc!=ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG,"%s: codec_rc=0x%x",op,(unsigned)rc);
        return ESP_FAIL;
    }
    return ESP_OK;
}
#define TRY(op) do { esp_err_t rc_=(op); if (rc_!=ESP_OK) { \
    ESP_LOGE(TAG,"%s: %s (0x%x)",#op,esp_err_to_name(rc_),(unsigned)rc_); return rc_; } } while (0)
static esp_err_t read_reg(int reg,int *value)
{
    return codec_result("read_reg",esp_codec_dev_read_reg(s_codec,reg,value));
}
/* 1.5.11's output mute erroneously dispatches to ADC0x20. DAC0x40 bits1:0
 * are documented serial mutes (ES8389 DS rev1.0 p26), used by the corrected
 * upstream DAC mute. Preserve other bits; no analog/reserved writes here.
 */
static esp_err_t dac_mute(bool mute)
{
    int before,after;
    TRY(read_reg(0x40,&before));
    int desired=(before&~0x03)|(mute?3:0);
    TRY(codec_result("DAC mute write",esp_codec_dev_write_reg(s_codec,0x40,desired)));
    TRY(read_reg(0x40,&after));
    return after==desired?ESP_OK:ESP_ERR_INVALID_STATE;
}
static void fault_close(void)
{
    if (s_codec && s_open_attempted) {
        (void)dac_mute(true);
        (void)codec_result("codec close after fault",esp_codec_dev_close(s_codec));
        s_open_attempted=false;
    }
    portENTER_CRITICAL(&s_lock);
    s_ready=false;
    s_capture_active=false;
    kv_voice_finished(&s_machine,false,false);
    portEXIT_CRITICAL(&s_lock);
}
static esp_err_t verify_state(unsigned level,bool muted,bool verbose)
{
    if (level>=sizeof(LEVELS)/sizeof(LEVELS[0])) return ESP_ERR_INVALID_ARG;
    for (unsigned direction=0;direction<2;++direction) {
    i2s_chan_info_t info;
    TRY(i2s_channel_get_info(direction?s_rx:s_tx,&info));
    if (info.mode!=I2S_COMM_MODE_TDM || !info.mode_cfg) return ESP_ERR_INVALID_STATE;
    const i2s_tdm_config_t *cfg=info.mode_cfg;
    if (cfg->clk_cfg.sample_rate_hz!=RATE || cfg->slot_cfg.total_slot!=SLOTS ||
        cfg->slot_cfg.data_bit_width!=I2S_DATA_BIT_WIDTH_16BIT ||
        cfg->slot_cfg.slot_bit_width!=I2S_SLOT_BIT_WIDTH_16BIT ||
        cfg->slot_cfg.slot_mask!=0x0f || cfg->slot_cfg.ws_width!=32 ||
        cfg->slot_cfg.slot_mode!=I2S_SLOT_MODE_STEREO ||
        cfg->slot_cfg.ws_pol || !cfg->slot_cfg.bit_shift ||
        !cfg->slot_cfg.left_align || cfg->slot_cfg.bit_order_lsb ||
        abs((int)info.bclk_hz-RATE*SLOTS*16)>RATE*SLOTS*16/1000) return ESP_ERR_INVALID_STATE;
    if (verbose) ESP_LOGI(TAG,"ACTUAL_I2S=%s TDM_PHILIPS_LONG fs=%u slots=4 data/slot=16/16 WSwidth=32 BCLK=%u MCLK_pin=NC",
                         direction?"RX":"TX",(unsigned)cfg->clk_cfg.sample_rate_hz,(unsigned)info.bclk_hz);
    }
    const struct { uint8_t reg,mask,expected; } checks[]={
        {0x02,0xc0,0x40},{0x05,0xff,0x45},{0x06,0xff,0x24},
        {0x20,0xff,0x60},{0x23,0xf7,0x80},{0x24,0xff,0x6a},{0x25,0xff,0x0a},{0x26,0xff,0xbf},
        {0x27,0xff,0xbf},{0x28,0xff,0xbf},{0x2a,0xf0,0},{0x2b,0xc0,0},
        {0x40,0xff,muted?0x63:0x60},{0x44,0x3f,0},{0x45,0xef,0x03},
        {0x46,0xff,LEVELS[level].reg},{0x47,0xff,LEVELS[level].reg},
        {0x49,0x70,0},{0x61,0xe0,0xe0},{0x69,0,0},{0xf0,0x0c,0x08},
        {0xf1,0,0},{0xf4,0,0},{0x64,0xbf,0x8f},{0x72,0x7f,0x1a},{0x73,0x7f,0x1a},
    };
    for (size_t i=0;i<sizeof(checks)/sizeof(checks[0]);++i) {
        int value;
        TRY(read_reg(checks[i].reg,&value));
        if (verbose || (value&checks[i].mask)!=checks[i].expected)
            ESP_LOGI(TAG,"ES8389 reg=%02x read=%02x mask=%02x expected=%02x",checks[i].reg,value,checks[i].mask,checks[i].expected);
        if ((value&checks[i].mask)!=checks[i].expected) return ESP_ERR_INVALID_STATE;
    }
    TRY(gpio_input_enable(BSP_POWER_AMP_IO));
    gpio_io_config_t pa;
    TRY(gpio_get_io_config(BSP_POWER_AMP_IO,&pa));
    if (!pa.oe || !pa.ie || gpio_get_level(BSP_POWER_AMP_IO)!=1) return ESP_ERR_INVALID_STATE;
    if (verbose) ESP_LOGI(TAG,"PA pad=1 (supply not measured); right source=normal; SEL2 meaning not overridden");
    return ESP_OK;
}
static esp_err_t write_exact(size_t frames,size_t *written)
{
    size_t bytes=frames*SLOTS*sizeof(int16_t),done=0;
    esp_err_t rc=i2s_channel_write(s_tx,s_block,bytes,&done,WRITE_TIMEOUT_MS);
    *written+=done;
    if (rc!=ESP_OK || done!=bytes) {
        ESP_LOGE(TAG,"I2S write requested=%u driver_written=%u rc=0x%x",(unsigned)bytes,(unsigned)done,(unsigned)rc);
        return rc==ESP_OK?ESP_ERR_INVALID_SIZE:rc;
    }
    return ESP_OK;
}
static esp_err_t drain_silence(size_t *bytes)
{
    memset(s_block,0,sizeof(s_block));
    for (int n=0;n<10;++n) TRY(write_exact(BLOCK,bytes));
    vTaskDelay(pdMS_TO_TICKS(40));
    return ESP_OK;
}
static esp_err_t playback(request_t request)
{
    if (request.level>=sizeof(LEVELS)/sizeof(LEVELS[0])) return ESP_ERR_INVALID_ARG;
    const level_t level=LEVELS[request.level];
    bool message=request.action==KV_ACTION_PLAY_MESSAGE;
    bool reference=request.action==KV_ACTION_PLAY_REFERENCE;
    size_t total=message?s_recording.samples:(reference?s_voice.frames:RATE);
    if (message && !total) return ESP_ERR_INVALID_SIZE;
    if (stopped()) return ESP_OK;
    TRY(codec_result("set_out_vol",esp_codec_dev_set_out_vol(s_codec,level.api)));
    s_applied_level=request.level;
    TRY(verify_state(request.level,true,true));
    if (stopped()) return ESP_OK;
    size_t wire_bytes=0,silence_bytes=0,generated=0,stop_at=SIZE_MAX;
    uint64_t sum_sq=0;
    unsigned peak=0;
    TRY(dac_mute(false));
    TRY(verify_state(request.level,false,false));
    ESP_LOGI(TAG,"PLAY %s: volume=%u DAC46/47=%02x/%02x gain=%.1fdB peak_limit=%d; SET stops",
             message?"RAM_MESSAGE":(reference?"VOICE_WAV":"TONE440"),level.api,level.reg,level.reg,
             (double)(-95.5f+0.5f*level.reg),PEAK_LIMIT);
    for (size_t base=0;base<total;base+=BLOCK) {
        if (stop_at==SIZE_MAX && stopped()) {
            if (base==0) break;
            stop_at=base;
        }
        size_t frames=total-base<BLOCK?total-base:BLOCK;
        for (size_t i=0;i<frames;++i) {
            size_t n=base+i;
            /* The offline processor already bounded the whole RAM message.
             * Do not attenuate again using the RAW recording peak (V1 helper).
             */
            int source=message?s_recording.data[n]:
                (reference?kv_pcm_read(&s_voice,n):(int)(PEAK_LIMIT*sinf(6.28318530718f*440*n/RATE)));
            if (source>PEAK_LIMIT || source< -PEAK_LIMIT) {
                ESP_LOGE(TAG,"PCM outside limit: frame=%u sample=%d",(unsigned)n,source);
                return ESP_ERR_INVALID_STATE;
            }
            int sample=(int)(source*kv_pcm_envelope(n,total,FADE,stop_at));
            unsigned magnitude=sample<0?-sample:sample;
            if (magnitude>peak) peak=magnitude;
            sum_sq+=(uint64_t)((int64_t)sample*sample);
            ++generated;
            kv_pcm_pack_right((int16_t)sample,&s_block[SLOTS*i]);
        }
        TRY(write_exact(frames,&wire_bytes));
        if (stop_at!=SIZE_MAX && base+frames>=stop_at+FADE) break;
    }
    TRY(drain_silence(&silence_bytes));
    TRY(dac_mute(true));
    TRY(verify_state(request.level,true,false));
    float peak_db=peak?20*log10f((float)peak/32768):-120;
    float rms_db=sum_sq && generated?10*log10f((float)sum_sq/generated/(32768.0f*32768.0f)):-120;
    float gain=-95.5f+0.5f*level.reg;
    ESP_LOGI(TAG,"DONE rc=0 I2S_driver_bytes=%u silence=%u generated=%u peak=%u peak_dBFS=%.2f rms_dBFS=%.2f DAC_gain=%.1fdB estimated_peak_after_DAC=%.2fdBFS (includes scale -0.1dB, excludes PA); stopped=%u audible_unverified",
             (unsigned)wire_bytes,(unsigned)silence_bytes,(unsigned)generated,peak,
             (double)peak_db,(double)rms_db,(double)gain,(double)(peak_db+gain-0.1f),(unsigned)stopped());
    return ESP_OK;
}
static bool rx_overflow(i2s_chan_handle_t channel,i2s_event_data_t *event,void *ctx)
{
    (void)channel; (void)event; (void)ctx;
    portENTER_CRITICAL_ISR(&s_lock);
    if (s_capture_active) ++s_rx_overflows;
    portEXIT_CRITICAL_ISR(&s_lock);
    return false;
}
static esp_err_t read_exact(size_t frames)
{
    size_t bytes=frames*SLOTS*sizeof(int16_t),done=0;
    esp_err_t rc=i2s_channel_read(s_rx,s_block,bytes,&done,20);
    if (rc!=ESP_OK || done!=bytes) {
        ESP_LOGE(TAG,"RX requested=%u read=%u rc=0x%x",(unsigned)bytes,(unsigned)done,(unsigned)rc);
        return rc==ESP_OK?ESP_ERR_INVALID_SIZE:rc;
    }
    return ESP_OK;
}
static void log_metrics(const char *label,const kv_voice_metrics_t *m,double gain,const char *pga)
{
    ESP_LOGI(TAG,"%s samples=%u duration_ms=%u peak=%u RMS=%.2f RMS_dBFS=%.2f AC_RMS=%.2f DC=%.3f PGA_dB=%s digital_gain=%.4f gain_dB=%.2f normalization_factor=%.4f saturated=%u",
        label,(unsigned)m->samples,(unsigned)(m->samples*1000/RATE),m->peak,
        m->rms,kv_voice_dbfs(m->rms),m->ac_rms,m->dc,pga,gain,
        gain>0?20*log10(gain):-120.0,gain,(unsigned)m->saturated);
}
static esp_err_t process_message(void)
{
    if (!kv_voice_process(s_recording.data,s_recording.samples,&s_process_report)) return ESP_ERR_INVALID_STATE;
    const kv_voice_process_report_t *r=&s_process_report;
    log_metrics("REC_RAW",&r->raw,1.0,"24.5");
    log_metrics("REC_PROCESSED",&r->processed,r->applied_gain,"24.5");
    ESP_LOGI(TAG,"NORMALIZE mode=%s target_active_RMS=4096 desired=%.4f peak_factor=%.4f gain_cap=%.4f max_gain=16 actual=%.4f noise_est_RMS=%.2f active_ms=%u safety_clamps=%u",
        kv_voice_normalize_mode(r->mode),r->desired_gain,r->peak_gain,r->gain_cap,r->applied_gain,
        r->noise_rms,(unsigned)(r->active_samples*1000/RATE),(unsigned)r->safety_clamps);
    ESP_LOGI(TAG,"REC_COMPARE REF_RMS_dBFS=%.2f raw_minus_REF_dB=%.2f processed_minus_REF_dB=%.2f (whole message, pauses included)",
        kv_voice_dbfs(s_reference_metrics.rms),kv_voice_dbfs(r->raw.rms)-kv_voice_dbfs(s_reference_metrics.rms),
        kv_voice_dbfs(r->processed.rms)-kv_voice_dbfs(s_reference_metrics.rms));
    if (r->mode==KV_NORMALIZE_SILENCE) ESP_LOGW(TAG,"Silence/near-silence: message muted, original duration retained");
    if (r->mode==KV_NORMALIZE_STATIONARY) ESP_LOGW(TAG,"Stationary/unclassified content: digital boost limited to 2x");
    if (r->raw.saturated) ESP_LOGW(TAG,"RAW capture near rails; normalization cannot repair ADC clipping");
    if (r->processed.samples!=s_recording.samples || r->processed.peak>PEAK_LIMIT) return ESP_ERR_INVALID_STATE;
    return ESP_OK;
}
static esp_err_t record_message(void)
{
    int16_t *data=s_recording.data;
    if (!kv_record_buffer_init(&s_recording,data,KV_RECORD_MAX_SAMPLES)) return ESP_ERR_INVALID_STATE;
    TRY(verify_state(s_applied_level,true,false));
    /* RX remains enabled to keep ownership in sync with codec_dev. Discard more
     * than its 30ms DMA backlog; no stale audio from idle/playback is stored.
     * The ES8389 driver leaves serial TDM+DAC reference enabled. We select ADC1,
     * not a DAC reference: fig2e order is CH1,CH3,CH2,CH4; first WS-low word=ADC1.
     */
    for (int n=0;n<10 && !stopped();++n) TRY(read_exact(BLOCK));
    ESP_LOGI(TAG,"REC_START MIC1/U6 ADC1 RX_slot=0 gain_API=24 actual_PGA=24.5dB mono16/16000 max_samples=80000 bytes=160000; release SET to finish");
    portENTER_CRITICAL(&s_lock);
    s_rx_overflows=0;
    s_capture_active=true;
    portEXIT_CRITICAL(&s_lock);
    int64_t start=esp_timer_get_time();
    esp_err_t rc=ESP_OK;
    while (!stopped() && s_recording.samples<KV_RECORD_MAX_SAMPLES && esp_timer_get_time()-start<5000000) {
        size_t remaining=KV_RECORD_MAX_SAMPLES-s_recording.samples;
        size_t frames=remaining<BLOCK?remaining:BLOCK;
        rc=read_exact(frames);
        if (rc!=ESP_OK) break;
        if (kv_record_append(&s_recording,s_block,frames*SLOTS,KV_RECORD_MIC_SLOT)!=frames) {
            rc=ESP_ERR_INVALID_SIZE;
            break;
        }
    }
    portENTER_CRITICAL(&s_lock);
    s_capture_active=false;
    unsigned overflows=s_rx_overflows;
    portEXIT_CRITICAL(&s_lock);
    if (overflows) {
        ESP_LOGE(TAG,"RX DMA queue overflow during capture: %u; message rejected",overflows);
        rc=ESP_ERR_INVALID_STATE;
    }
    if (rc==ESP_OK) rc=verify_state(s_applied_level,true,false);
    const kv_pcm_stats_t *selected=&s_recording.slots[KV_RECORD_MIC_SLOT];
    double rms=selected->samples?sqrt((double)selected->sum_squares/selected->samples):0;
    ESP_LOGI(TAG,"REC_DONE rc=0x%x samples=%u bytes=%u duration_ms=%u peak=%u RMS=%.2f RMS_dBFS=%.2f saturated=%u/%u wall_ms=%u reason=%s",
        (unsigned)rc,(unsigned)s_recording.samples,(unsigned)(s_recording.samples*sizeof(int16_t)),
        (unsigned)(s_recording.samples*1000/RATE),selected->peak,rms,rms>0?20*log10(rms/32768):-120.0,
        (unsigned)selected->saturated,(unsigned)selected->samples,(unsigned)((esp_timer_get_time()-start)/1000),
        rc!=ESP_OK?"error":(stopped()?"SET_release":"5s_limit"));
    for (unsigned c=0;c<SLOTS;++c) {
        const kv_pcm_stats_t *stats=&s_recording.slots[c];
        double slot_rms=stats->samples?sqrt((double)stats->sum_squares/stats->samples):0;
        ESP_LOGI(TAG,"RX slot=%u peak=%u RMS=%.2f nonzero=%u saturated=%u%s",c,stats->peak,
            slot_rms,(unsigned)stats->nonzero,(unsigned)stats->saturated,c==KV_RECORD_MIC_SLOT?" SELECTED_ADC1":" diagnostic_only");
    }
    if (selected->samples && !selected->nonzero) ESP_LOGW(TAG,"All-zero MIC1 capture: check ADC/slot/wiring with physical test");
    if (selected->saturated) ESP_LOGW(TAG,"Capture near PCM16 rails; no automatic gain increase; move farther from microphone");
    if (rc==ESP_OK) rc=process_message();
    else {
        kv_pcm_view_t partial={.data=(const uint8_t *)s_recording.data,.frames=s_recording.samples,.sample_rate=RATE};
        kv_voice_metrics_t raw;
        if (kv_voice_measure(&partial,&raw)) log_metrics("REC_RAW invalid_capture",&raw,1.0,"24.5");
    }
    return rc;
}
static void audio_task(void *unused)
{
    (void)unused;
    request_t request;
    while (true) {
        if (xQueueReceive(s_requests,&request,portMAX_DELAY)!=pdTRUE) continue;
        if (request.transfer) {
            kv_message_service_transfer(request.transfer);
            if (request.transfer->op!=KV_X_READ && request.transfer->op!=KV_X_WRITE && request.transfer->op!=KV_X_INFO && request.transfer->op!=KV_X_PERSIST &&
                request.transfer->op!=KV_X_NEW_PEEK && request.transfer->op!=KV_X_NEW_DONE)
                kv_message_service_refresh();
            bool has=kv_message_service_has_message(),can=kv_message_service_can_record();
            portENTER_CRITICAL(&s_lock);
            s_machine.has_message=has; s_storage_can_record=can; s_transfer_pending=false;
            if (s_machine.state==KV_IDLE || s_machine.state==KV_MESSAGE_READY) s_machine.state=has?KV_MESSAGE_READY:KV_IDLE;
            portEXIT_CRITICAL(&s_lock);
            xSemaphoreGive(request.transfer->done);
            continue;
        }
        esp_err_t rc=ESP_OK;
        if (kv_audio_state()==KV_ERROR) rc=ESP_ERR_INVALID_STATE;
        if (request.storage_command) {
            bool play=false; size_t samples=0;
            kv_store_result_t result=kv_message_service_execute(&request.command,s_recording.data,
                KV_RECORD_MAX_SAMPLES,&samples,&play);
            if (result==KV_STORE_OK && play) {
                s_recording.samples=samples;
                rc=playback((request_t){.action=KV_ACTION_PLAY_MESSAGE,.level=request.level});
                if(rc==ESP_OK && !stopped()) kv_message_service_played();
            } else rc=ESP_OK; /* Filesystem/command errors do not disable the codec. */
        } else if (rc==ESP_OK && request.action==KV_ACTION_RECORD) {
            kv_store_result_t space=kv_message_service_prepare_record();
            if(space==KV_STORE_OK) {
                rc=record_message();
                if (rc==ESP_OK && s_recording.samples) (void)kv_message_service_save(s_recording.data,s_recording.samples);
            } else ESP_LOGW(TAG,"Recording deferred: storage=%s (no unsent/unheard message deleted)",kv_store_result_name(space));
        } else if (rc==ESP_OK && request.action==KV_ACTION_PLAY_MESSAGE) {
            size_t samples=0;
            kv_store_result_t result=kv_message_service_latest(s_recording.data,KV_RECORD_MAX_SAMPLES,&samples);
            if (result==KV_STORE_OK) { s_recording.samples=samples; rc=playback(request); if(rc==ESP_OK && !stopped()) kv_message_service_played(); }
            else ESP_LOGW(TAG,"No playable saved message: %s",kv_store_result_name(result));
        } else if (rc==ESP_OK) rc=playback(request);
        if (rc!=ESP_OK) {
            ESP_LOGE(TAG,"Audio fault: %s; disabled until reset",esp_err_to_name(rc));
            fault_close();
        }
        kv_message_service_refresh();
        bool has_message=kv_message_service_has_message();
        bool can_record=kv_message_service_can_record();
        portENTER_CRITICAL(&s_lock);
        kv_voice_state_t before=s_machine.state;
        s_machine.has_message=has_message;
        kv_voice_finished(&s_machine,rc==ESP_OK,has_message);
        if (s_machine.state==KV_IDLE || s_machine.state==KV_MESSAGE_READY)
            s_machine.state=has_message?KV_MESSAGE_READY:KV_IDLE;
        kv_voice_state_t after=s_machine.state;
        s_storage_can_record=can_record;
        s_job_busy=false;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG,"STATE %s -> %s",kv_voice_state_name(before),kv_voice_state_name(after));
        ESP_LOGI(TAG,"Worker stack minimum free=%u bytes",(unsigned)uxTaskGetStackHighWaterMark(NULL));
    }
}
static esp_err_t initialize(void)
{
    if (!kv_pcm_wav_parse(voice_start,(size_t)(voice_end-voice_start),&s_voice) ||
        s_voice.sample_rate!=RATE || s_voice.frames>8*RATE) return ESP_ERR_INVALID_SIZE;
    unsigned voice_peak=0;
    for (size_t n=0;n<s_voice.frames;++n) {
        int sample=kv_pcm_read(&s_voice,n);
        unsigned magnitude=sample<0?-sample:sample;
        if (magnitude>PEAK_LIMIT) return ESP_ERR_INVALID_SIZE;
        if (magnitude>voice_peak) voice_peak=magnitude;
    }
    if (!voice_peak) return ESP_ERR_INVALID_STATE;
    if (!kv_voice_measure(&s_voice,&s_reference_metrics)) return ESP_ERR_INVALID_SIZE;
    log_metrics("REF_WAV",&s_reference_metrics,1.0,"n/a");
    ESP_LOGI(TAG,"Embedded voice PCM16 mono16k: frames=%u peak=%u (WAV header skipped)",(unsigned)s_voice.frames,voice_peak);
    TRY(bsp_i2c_init());
    i2s_chan_config_t channel=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
    channel.auto_clear=true;
    channel.dma_desc_num=DMA_DESCRIPTORS;
    channel.dma_frame_num=DMA_FRAMES;
    TRY(i2s_new_channel(&channel,&s_tx,&s_rx));
    i2s_tdm_config_t tdm={
        .clk_cfg=I2S_TDM_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg=I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO,0x0f),
        .gpio_cfg={.mclk=BSP_I2S_MCLK,.bclk=BSP_I2S_SCLK,.ws=BSP_I2S_LCLK,.dout=BSP_I2S_DOUT,.din=BSP_I2S_DSIN},
    };
    tdm.slot_cfg.total_slot=SLOTS;
    tdm.slot_cfg.slot_bit_width=I2S_SLOT_BIT_WIDTH_16BIT;
    tdm.slot_cfg.ws_width=32;
    tdm.slot_cfg.left_align=true;
    TRY(i2s_channel_init_tdm_mode(s_tx,&tdm));
    TRY(i2s_channel_init_tdm_mode(s_rx,&tdm));
    const i2s_event_callbacks_t callbacks={.on_recv_q_ovf=rx_overflow};
    TRY(i2s_channel_register_event_callback(s_rx,&callbacks,NULL));
    TRY(i2s_channel_enable(s_tx));
    TRY(i2s_channel_enable(s_rx));
    audio_codec_i2c_cfg_t ctrl_cfg={.port=BSP_I2C_NUM,.bus_handle=bsp_i2c_get_handle(),.addr=ES8389_CODEC_DEFAULT_ADDR};
    const audio_codec_ctrl_if_t *ctrl=audio_codec_new_i2c_ctrl(&ctrl_cfg);
    const audio_codec_gpio_if_t *gpio=audio_codec_new_gpio();
    if (!ctrl || !gpio) return ESP_ERR_NO_MEM;
    es8389_codec_cfg_t chip_cfg={
        .ctrl_if=ctrl,.gpio_if=gpio,.codec_mode=ESP_CODEC_DEV_WORK_MODE_BOTH,
        .pa_pin=BSP_POWER_AMP_IO,.pa_reverted=false,.master_mode=false,
        .hw_gain={.pa_voltage=5.0,.codec_dac_voltage=3.3},
    };
    const audio_codec_if_t *chip=es8389_codec_new(&chip_cfg);
    if (!chip) return ESP_FAIL;
    audio_codec_i2s_cfg_t data_cfg={.port=I2S_NUM_0,.tx_handle=s_tx,.rx_handle=s_rx};
    const audio_codec_data_if_t *data=audio_codec_new_i2s_data(&data_cfg);
    if (!data) return ESP_ERR_NO_MEM;
    esp_codec_dev_cfg_t dev_cfg={.dev_type=ESP_CODEC_DEV_TYPE_IN_OUT,.codec_if=chip,.data_if=data};
    s_codec=esp_codec_dev_new(&dev_cfg);
    if (!s_codec) return ESP_ERR_NO_MEM;
    TRY(codec_result("initial moderate volume",esp_codec_dev_set_out_vol(s_codec,LEVELS[0].api)));
    esp_codec_dev_sample_info_t format={.sample_rate=RATE,.bits_per_sample=16,.channel=SLOTS,.channel_mask=0x0f};
    s_open_attempted=true;
    TRY(codec_result("codec open once",esp_codec_dev_open(s_codec,&format)));
    TRY(dac_mute(true));
    TRY(codec_result("mic gain",esp_codec_dev_set_in_gain(s_codec,24.0f)));
    TRY(verify_state(0,true,true));
    size_t silence=0;
    TRY(drain_silence(&silence));
    return ESP_OK;
}
esp_err_t kv_audio_init(void)
{
    if (s_initialized) return ESP_ERR_INVALID_STATE;
    s_initialized=true;
    kv_voice_machine_init(&s_machine);
    esp_err_t rc=initialize();
    if (rc==ESP_OK) {
        ESP_LOGI(TAG,"RAM before message: internal_free=%u largest=%u psram_free=%u need=%u",
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),(unsigned)KV_RECORD_MAX_BYTES);
        int16_t *message=NULL;
#if defined(CONFIG_SPIRAM) && CONFIG_SPIRAM
        message=heap_caps_malloc(KV_RECORD_MAX_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#endif
        if (!message) message=heap_caps_malloc(KV_RECORD_MAX_BYTES,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        if (!message) rc=ESP_ERR_NO_MEM;
        else if (!kv_record_buffer_init(&s_recording,message,KV_RECORD_MAX_SAMPLES)) {
            heap_caps_free(message);
            rc=ESP_ERR_INVALID_STATE;
        }
    }
    if (rc==ESP_OK) {
        kv_message_service_start();
        s_storage_can_record=kv_message_service_can_record();
        s_machine.has_message=kv_message_service_has_message();
        s_machine.state=s_machine.has_message?KV_MESSAGE_READY:KV_IDLE;
        /* One bounded storage block plus one human audio request. A transfer
         * never consumes SET/MODE gestures or reserves the human busy flag. */
        s_requests=xQueueCreate(2,sizeof(request_t));
        if (!s_requests) rc=ESP_ERR_NO_MEM;
    }
    if (rc==ESP_OK && xTaskCreate(audio_task,"kv_audio",6144,NULL,4,NULL)!=pdPASS) rc=ESP_ERR_NO_MEM;
    if (rc!=ESP_OK) { fault_close(); return rc; }
    portENTER_CRITICAL(&s_lock);
    s_ready=true;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG,"MESSAGE STORAGE READY: STATE=%s level=60 manual60..86 RAM=%u free_internal=%u can_record=%u; SET=record/process/save/test-send when enabled MODE=latest INCOMING, long=reference",
        kv_voice_state_name(s_machine.state),(unsigned)KV_RECORD_MAX_BYTES,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)s_storage_can_record);
    return ESP_OK;
}
esp_err_t kv_audio_control(kv_voice_control_t control)
{
    portENTER_CRITICAL(&s_lock);
    bool ready=s_ready;
    kv_voice_state_t before=s_machine.state;
    if (ready && s_job_busy && (before==KV_IDLE || before==KV_MESSAGE_READY)) {
        /* Consume gestures begun during a filesystem job, including releases. */
        if (control==KV_SET_DOWN) { s_machine.set_held=true; s_machine.mode_valid=false; }
        if (control==KV_SET_UP) s_machine.set_held=false;
        if (control==KV_MODE_DOWN) { s_machine.mode_held=true; s_machine.mode_valid=false; }
        if (control==KV_MODE_UP) s_machine.mode_held=s_machine.mode_valid=s_machine.mode_long=false;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (ready && control==KV_SET_DOWN && !s_machine.set_held &&
        (before==KV_IDLE || before==KV_MESSAGE_READY) && !s_storage_can_record) {
        s_machine.set_held=true; s_machine.mode_valid=false;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGW(TAG,"Permanent recording unavailable/full. Use storage/messages; no previous messages deleted");
        return ESP_ERR_INVALID_STATE;
    }
    kv_voice_action_t action=ready?kv_voice_control(&s_machine,control):KV_ACTION_NONE;
    if (action==KV_ACTION_VOLUME_UP && s_level+1<sizeof(LEVELS)/sizeof(LEVELS[0])) ++s_level;
    if (action==KV_ACTION_VOLUME_DOWN && s_level>0) --s_level;
    kv_voice_state_t after=s_machine.state;
    request_t cmd={.action=action,.level=s_level};
    bool starts=action==KV_ACTION_RECORD || action==KV_ACTION_PLAY_MESSAGE ||
        action==KV_ACTION_PLAY_REFERENCE || action==KV_ACTION_TONE;
    if (starts) s_job_busy=true;
    portEXIT_CRITICAL(&s_lock);
    if (!ready) return ESP_ERR_INVALID_STATE;
    if (before!=after) ESP_LOGI(TAG,"STATE %s -> %s",kv_voice_state_name(before),kv_voice_state_name(after));
    if (action==KV_ACTION_NO_MESSAGE) ESP_LOGI(TAG,"No received message available; wait for the authorized WhatsApp reply");
    if (action==KV_ACTION_STOP) ESP_LOGI(TAG,"%s",control==KV_SET_DOWN?
        "SET stops playback; this press cannot start a recording":"SET released; finish recording");
    if (action==KV_ACTION_VOLUME_UP || action==KV_ACTION_VOLUME_DOWN)
        ESP_LOGI(TAG,"Manual volume selection=%u; applied on next playback",kv_audio_volume());
    if (action==KV_ACTION_RECORD || action==KV_ACTION_PLAY_MESSAGE ||
        action==KV_ACTION_PLAY_REFERENCE || action==KV_ACTION_TONE) {
        if (xQueueSend(s_requests,&cmd,0)!=pdTRUE) {
            portENTER_CRITICAL(&s_lock);
            kv_voice_finished(&s_machine,false,false);
            s_ready=false;
            s_job_busy=false;
            portEXIT_CRITICAL(&s_lock);
            ESP_LOGE(TAG,"Audio request queue full; STATE=ERROR");
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}
esp_err_t kv_audio_storage_command(const kv_storage_command_t *command)
{
    if (!command) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_lock);
    bool play=command->kind==KV_CMD_PLAY;
    bool accept=s_requests && !s_job_busy && s_machine.state!=KV_RECORDING && s_machine.state!=KV_PLAYING && (!play || s_ready);
    if (accept && play) accept=kv_voice_control(&s_machine,KV_TONE_REQUEST)==KV_ACTION_TONE;
    request_t request={.storage_command=true,.command=*command,.level=s_level};
    if (accept) s_job_busy=true;
    portEXIT_CRITICAL(&s_lock);
    if (!accept) return ESP_ERR_INVALID_STATE;
    if (xQueueSend(s_requests,&request,0)==pdTRUE) return ESP_OK;
    portENTER_CRITICAL(&s_lock);
    s_job_busy=false;
    kv_voice_finished(&s_machine,false,false);
    portEXIT_CRITICAL(&s_lock);
    return ESP_FAIL;
}
esp_err_t kv_audio_request_tone(void) { return kv_audio_control(KV_TONE_REQUEST); }
esp_err_t kv_audio_transfer(kv_transfer_t *q)
{
    if (!q || !q->done) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_lock);
    bool accept=s_ready && s_requests && !s_job_busy && !s_transfer_pending && (s_machine.state==KV_IDLE || s_machine.state==KV_MESSAGE_READY);
    if (accept) s_transfer_pending=true;
    portEXIT_CRITICAL(&s_lock);
    if (!accept) return ESP_ERR_INVALID_STATE;
    request_t command={.transfer=q};
    if (xQueueSend(s_requests,&command,0)!=pdTRUE) {
        portENTER_CRITICAL(&s_lock); s_transfer_pending=false; portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    /* Request is a persistent worker-owned object, never a temporary pointer.
     * Only that network worker waits; audio does one bounded local operation. */
    return xSemaphoreTake(q->done,portMAX_DELAY)==pdTRUE?ESP_OK:ESP_FAIL;
}
kv_voice_state_t kv_audio_state(void)
{
    portENTER_CRITICAL(&s_lock);
    kv_voice_state_t value=s_machine.state;
    portEXIT_CRITICAL(&s_lock);
    return value;
}
unsigned kv_audio_volume(void)
{
    portENTER_CRITICAL(&s_lock);
    unsigned value=LEVELS[s_level].api;
    portEXIT_CRITICAL(&s_lock);
    return value;
}
