/* Derived reference, not an unmodified/hardware-certified Espressif example.
 * Sources and compatibility boundaries are recorded in ../README.md.
 * Button module copied with its tested physical mapping. No application
 * codec-register write is used. This is a long-frame Philips TDM experiment.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "board_pins.h"
#include "driver/i2s_tdm.h"
#include "driver/i2c_master.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "kv_buttons.h"

#if !CONFIG_IDF_TARGET_ESP32S31 || !SOC_I2S_SUPPORTS_TDM
#error "This reference requires ESP32-S31 TDM support; do not substitute STD"
#endif

#define RATE 16000
#define SLOTS 4
#define FRAMES 320
#define PEAK 2048
#define VOLUME 44

static const char *TAG = "audio_reference";
static i2s_chan_handle_t s_tx;
static esp_codec_dev_handle_t s_dev;
static int16_t s_pcm[FRAMES * SLOTS];
static QueueHandle_t s_requests;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_ready;
static bool s_busy;
static bool s_aborted;

static bool aborted(void)
{
    portENTER_CRITICAL(&s_lock);
    bool value = s_aborted;
    portEXIT_CRITICAL(&s_lock);
    return value;
}

static esp_err_t verify_transport(const char *phase);

static esp_err_t check(const char *op, esp_err_t rc)
{
    ESP_LOGI(TAG, "%s rc=0x%x", op, (unsigned)rc);
    return rc;
}

#define TRY(op) do { esp_err_t rc_ = check(#op, (op)); if (rc_ != ESP_OK) return rc_; } while (0)

static esp_err_t initialize(void)
{
    /* Installed official test_board.c TDM setup + adapter's explicit long
     * frame/left alignment. Simplex TX, no BSP STD channels to conflict with.
     */
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    TRY(i2s_new_channel(&channel, &s_tx, NULL));
    i2s_tdm_config_t tdm = {
        .clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
            I2S_SLOT_MODE_STEREO, I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3),
        .gpio_cfg = {
            .mclk = BSP_I2S_MCLK, .bclk = BSP_I2S_SCLK,
            .ws = BSP_I2S_LCLK, .dout = BSP_I2S_DOUT, .din = GPIO_NUM_NC,
        },
    };
    tdm.slot_cfg.total_slot = SLOTS;
    tdm.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_16BIT;
    tdm.slot_cfg.ws_width = 32;
    tdm.slot_cfg.left_align = true;
    TRY(i2s_channel_init_tdm_mode(s_tx, &tdm));
    TRY(i2s_channel_enable(s_tx));

    i2c_master_bus_handle_t bus = NULL;
    i2c_master_bus_config_t i2c = {
        .i2c_port = 0, .sda_io_num = BSP_I2C_SDA, .scl_io_num = BSP_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .flags.enable_internal_pullup = true,
    };
    TRY(i2c_new_master_bus(&i2c, &bus));
    audio_codec_i2c_cfg_t ctrl_cfg = {
        .port = 0, .bus_handle = bus, .addr = ES8389_CODEC_DEFAULT_ADDR,
    };
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&ctrl_cfg);
    const audio_codec_gpio_if_t *gpio = audio_codec_new_gpio();
    if (!ctrl || !gpio) return check("codec control/GPIO allocation", ESP_ERR_NO_MEM);
    /* Exactly the installed BSP speaker's ES8389 configuration. No guessed
     * DSP mode, no_dac_ref change, slot register or analog-register workaround.
     */
    es8389_codec_cfg_t chip_cfg = {
        .ctrl_if = ctrl, .gpio_if = gpio, .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = BSP_POWER_AMP_IO, .pa_reverted = false, .master_mode = false,
        .hw_gain = {.pa_voltage = 5.0, .codec_dac_voltage = 3.3},
    };
    const audio_codec_if_t *chip = es8389_codec_new(&chip_cfg);
    if (!chip) return check("es8389_codec_new", ESP_FAIL);
    audio_codec_i2s_cfg_t data_cfg = {.port = 0, .tx_handle = s_tx};
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&data_cfg);
    if (!data) return check("audio_codec_new_i2s_data", ESP_FAIL);
    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = chip, .data_if = data,
    };
    s_dev = esp_codec_dev_new(&dev_cfg);
    if (!s_dev) return check("esp_codec_dev_new", ESP_ERR_NO_MEM);
    TRY(esp_codec_dev_set_out_vol(s_dev, VOLUME));
    esp_codec_dev_sample_info_t format = {
        .sample_rate = RATE, .bits_per_sample = 16, .channel = SLOTS,
        .channel_mask = 0x0f,
    };
    TRY(esp_codec_dev_open(s_dev, &format));
    return verify_transport("AFTER_CODEC_OPEN");
}

static esp_err_t verify_transport(const char *phase)
{
    i2s_chan_info_t info;
    TRY(i2s_channel_get_info(s_tx, &info));
    if (info.mode != I2S_COMM_MODE_TDM) return check("expected TDM, refusing STD fallback", ESP_ERR_NOT_SUPPORTED);
    if (!info.mode_cfg) return check("missing TDM configuration readback", ESP_FAIL);
    const i2s_tdm_config_t *active = info.mode_cfg;
    ESP_LOGI(TAG, "%s ACTUAL_I2S_MODE=TDM BCLK=%u internal_MCLK=%u Hz, slots=%u data=%u slot_bits=%u WSwidth=%u mask=0x%x",
             phase, (unsigned)info.bclk_hz, (unsigned)info.mclk_hz,
             (unsigned)active->slot_cfg.total_slot, (unsigned)active->slot_cfg.data_bit_width,
             (unsigned)active->slot_cfg.slot_bit_width, (unsigned)active->slot_cfg.ws_width,
             (unsigned)active->slot_cfg.slot_mask);
    if (active->clk_cfg.sample_rate_hz != RATE || active->slot_cfg.total_slot != SLOTS ||
        active->slot_cfg.data_bit_width != I2S_DATA_BIT_WIDTH_16BIT ||
        active->slot_cfg.slot_bit_width != I2S_SLOT_BIT_WIDTH_16BIT ||
        active->slot_cfg.slot_mode != I2S_SLOT_MODE_STEREO ||
        active->slot_cfg.ws_width != 32 || active->slot_cfg.slot_mask != 0x0f ||
        active->slot_cfg.ws_pol || !active->slot_cfg.bit_shift ||
        !active->slot_cfg.left_align || active->slot_cfg.bit_order_lsb) {
        return check("TDM configuration changed unexpectedly", ESP_ERR_INVALID_STATE);
    }
    /* Divider quantization is permitted within 0.1%; this is driver-reported
     * clock information, not a physical frequency measurement.
     */
    int clock_error = (int)info.bclk_hz - RATE * SLOTS * 16;
    if (abs(clock_error) > RATE * SLOTS * 16 / 1000) return check("BCLK outside 0.1% tolerance", ESP_ERR_INVALID_STATE);
    TRY(gpio_input_enable(BSP_POWER_AMP_IO));
    int pa = gpio_get_level(BSP_POWER_AMP_IO);
    ESP_LOGI(TAG, "PA pad=%d expected=1", pa);
    if (!pa) return check("PA LOW", ESP_ERR_INVALID_STATE);
    /* Read, never override, codec format/slot/volume/route. Public open in
     * 1.5.11 ignores some nested errors; these logs are not acoustic proof.
     */
    const int regs[] = {0x02, 0x05, 0x06, 0x40, 0x44, 0x45, 0x46, 0x47, 0x49, 0x61, 0x69, 0xf0, 0xf1, 0xf4};
    for (unsigned i = 0; i < sizeof(regs) / sizeof(regs[0]); ++i) {
        int value = 0;
        TRY(esp_codec_dev_read_reg(s_dev, regs[i], &value));
        ESP_LOGI(TAG, "ES8389 reg=%02x read=%02x", regs[i], value);
        if (regs[i] == 0x40 && value != 0x60) return check("expected PCM16 normal I2S unmuted", ESP_ERR_INVALID_STATE);
        if ((regs[i] == 0x46 || regs[i] == 0x47) && value != 0x8e) return check("expected volume44 DAC gain 0x8e", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x44 && (value & 0x3f)) return check("unexpected DAC source/mix", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x45 && (value & 0xef) != 0x03) return check("unexpected DAC scale/inversion", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x49 && (value & 0x70)) return check("unexpected DAC slot selection", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x61 && (value & 0xef) != 0xe9) return check("DAC analog reference not ready", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0xf0 && (value & 0x04)) return check("unexpected ADC loopback into DAC", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x02 && (value & 0xc0) != 0x40) return check("expected BCLK-derived codec clock", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x05 && value != 0x45) return check("unexpected 64fs clock coefficient 05", ESP_ERR_INVALID_STATE);
        if (regs[i] == 0x06 && value != 0x24) return check("unexpected 64fs clock coefficient 06", ESP_ERR_INVALID_STATE);
    }
    ESP_LOGI(TAG, "%s VERIFIED: ESP32=TDM_LONG_PHILIPS ES8389_REG40=60 PCM16_NORMAL_PHILIPS slot_selector=0; fs=16000 slots=4 bits=16 WSwidth=32 BCLK_expected=1024000 MCLK=NC volume=44 peak=2048", phase);
    return ESP_OK;
}

static esp_err_t write_exact(size_t *total)
{
    size_t done = 0;
    esp_err_t rc = i2s_channel_write(s_tx, s_pcm, sizeof(s_pcm), &done, 1000);
    *total += done;
    if (rc != ESP_OK || done != sizeof(s_pcm)) {
        ESP_LOGE(TAG, "I2S write requested=%u actual=%u rc=0x%x", (unsigned)sizeof(s_pcm), (unsigned)done, (unsigned)rc);
        return rc != ESP_OK ? rc : ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

static esp_err_t tone(void)
{
    if (aborted()) return ESP_OK;
    size_t tone_bytes = 0, silence_bytes = 0;
    unsigned right_nonzero = 0;
    int stop_frame = -1;
    for (int base = 0; base < RATE; base += FRAMES) {
        if (stop_frame < 0 && aborted()) {
            if (base == 0) return ESP_OK;
            stop_frame = base;
        }
        memset(s_pcm, 0, sizeof(s_pcm));
        for (int i = 0; i < FRAMES; ++i) {
            int n = base + i;
            float ramp = n < 80 ? n / 80.0f : n >= RATE - 80 ? (RATE - 1 - n) / 80.0f : 1.0f;
            if (stop_frame >= 0) ramp = fminf(ramp, fmaxf(0.0f, 1.0f - (float)(n - stop_frame) / 80));
            /* Codec is normal I2S: right window begins when WS becomes high.
             * Long frame has slots0/1 WS-low, slots2/3 WS-high. The DAC's
             * first16 bits in the high window are slot2; others remain zero.
             */
            s_pcm[SLOTS * i + 2] = (int16_t)(PEAK * ramp * sinf(6.28318530718f * 440 * n / RATE));
            right_nonzero += s_pcm[SLOTS * i + 2] != 0;
        }
        esp_err_t rc = write_exact(&tone_bytes);
        if (rc != ESP_OK) return rc;
        if (stop_frame >= 0) break;
    }
    memset(s_pcm, 0, sizeof(s_pcm));
    for (int i = 0; i < 5; ++i) {
        esp_err_t rc = write_exact(&silence_bytes);
        if (rc != ESP_OK) return rc;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "TDM V1 right/J15: I2S_write_rc=0x0 driver_written_tone_bytes=%u silence=%u right_nonzero=%u left_payload=0 volume=44 peak=2048 aborted=%u; wire/audio unverified",
             (unsigned)tone_bytes, (unsigned)silence_bytes, right_nonzero, (unsigned)aborted());
    return ESP_OK;
}

static void audio_task(void *arg)
{
    (void)arg;
    uint8_t request;
    while (true) {
        if (xQueueReceive(s_requests, &request, portMAX_DELAY) != pdTRUE) continue;
        esp_err_t rc = ESP_OK;
        if (!aborted()) rc = verify_transport("BEFORE_TONE");
        if (rc == ESP_OK && !aborted()) {
            ESP_LOGI(TAG, "TDM V1 tone start: 440 Hz, at most1s, volume=44 peak=2048; SET aborts");
            rc = tone();
        }
        if (rc == ESP_OK) rc = verify_transport("AFTER_TONE");
        if (rc != ESP_OK) {
            ESP_LOGE(TAG, "TDM V1 playback failed rc=0x%x; disabled until reset", (unsigned)rc);
            (void)check("esp_codec_dev_close (fault)", esp_codec_dev_close(s_dev));
        }
        portENTER_CRITICAL(&s_lock);
        s_busy = false;
        if (rc != ESP_OK) s_ready = false;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG, "TDM V1 idle; aborted=%u; MODE repeats same fixed level unless aborted", (unsigned)aborted());
    }
}

void app_main(void)
{
    ESP_LOGW(TAG, "KID VOICES - TDM EXPERIMENTAL V1");
    ESP_LOGW(TAG, "Long-frame Philips experiment; no DSP-A switch or board-certification claim");
    esp_err_t rc = check("kv_buttons_init", kv_buttons_init());
    if (rc != ESP_OK) return;
    rc = initialize();
    if (rc == ESP_OK) {
        s_requests = xQueueCreate(1, sizeof(uint8_t));
        if (!s_requests) rc = check("audio queue allocation", ESP_ERR_NO_MEM);
    }
    if (rc == ESP_OK) {
        rc = check("audio task creation", xTaskCreate(audio_task, "tdm_audio", 6144, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    }
    if (rc == ESP_OK) {
        portENTER_CRITICAL(&s_lock);
        s_ready = true;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG, "TDM V1 READY: MODE one tone, SET latched abort, VOL+/- log only; no automatic playback");
    } else {
        ESP_LOGE(TAG, "TDM V1 initialization failed rc=0x%x; buttons active, audio disabled", (unsigned)rc);
        if (s_dev) (void)check("esp_codec_dev_close (init fault)", esp_codec_dev_close(s_dev));
    }
    kv_button_event_t event;
    while (true) {
        if (xQueueReceive(kv_buttons_get_event_queue(), &event, portMAX_DELAY) != pdTRUE) continue;
        if (event.button == KV_BUTTON_SET && event.type == KV_BUTTON_PRESSED) {
            portENTER_CRITICAL(&s_lock);
            s_aborted = true;
            portEXIT_CRITICAL(&s_lock);
            ESP_LOGW(TAG, "SET: TDM V1 aborted until reset; next block +5ms fade +DMA latency");
        }
        ESP_LOGI(TAG, "%s %s", kv_button_name(event.button), kv_button_event_name(event.type));
        if (event.button == KV_BUTTON_MODE && event.type == KV_BUTTON_PRESSED) {
            portENTER_CRITICAL(&s_lock);
            bool accept = s_ready && !s_busy && !s_aborted;
            if (accept) s_busy = true;
            portEXIT_CRITICAL(&s_lock);
            uint8_t request = 1;
            if (accept && xQueueSend(s_requests, &request, 0) != pdTRUE) {
                portENTER_CRITICAL(&s_lock);
                s_busy = false;
                portEXIT_CRITICAL(&s_lock);
                ESP_LOGE(TAG, "TDM V1 queue send failed");
            } else if (!accept) ESP_LOGI(TAG, "MODE ignored: busy, aborted or unavailable");
        }
    }
}
