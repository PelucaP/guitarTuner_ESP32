/*
 * MAX4466 ADC1 DMA + esp-dsp biquad notch (50/100 Hz) + McLeod Pitch Method (NSDF).
 *
 * Based on the validated pitch-test prototype, adapted for Chilean 50 Hz mains
 * and coordinated with motor_task via EventGroup so motor chopping noise is
 * never fed into the pitch estimator.
 */
#include "pitch_detector.h"

#include <math.h>
#include <string.h>

#include "dsps_biquad.h"
#include "dsps_biquad_gen.h"
#include "dsps_dotprod.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/task.h"

#include "board_pins.h"

#define ADC_SAMPLE_HZ   20000           /* adc_continuous floor on classic ESP32 */
#define WINDOW          2048            /* 102.4 ms -> ~8.4 periods of E2 */
#define FRAME_BYTES     512             /* multiple of 4; 256 samples */

#define F_MIN           70.0f           /* below drop-D 73.4 Hz */
#define F_MAX           1400.0f         /* above E6 1318.5 Hz */
#define LAG_MIN         14              /* ADC_SAMPLE_HZ / F_MAX */
#define LAG_MAX         285             /* ADC_SAMPLE_HZ / F_MIN */
#define MPM_K           0.90f           /* first key max >= K * best */
#define CLARITY_MIN     0.82f           /* rejects room speech / non-tonal noise */
#define RMS_MIN_MV      8               /* minimum calibrated RMS level */

#define MAINS_HZ        50              /* Chilean AC grid frequency */
#define NOTCH_Q         10.0f           /* sharp notch so A2 (110 Hz) is preserved */

static const char *TAG = "pitch";

static adc_continuous_handle_t s_adc;
static adc_cali_handle_t s_cali;

/* Static DSP buffers (no dynamic allocation in the real-time loop). */
static uint8_t s_frame[FRAME_BYTES] __attribute__((aligned(4)));
static int16_t s_raw[WINDOW];
static adc_continuous_data_t s_parsed[FRAME_BYTES / SOC_ADC_DIGI_RESULT_BYTES];

static float s_x[WINDOW];
static float s_scratch[WINDOW];
static float s_sq[WINDOW + 1];
static float s_nsdf[LAG_MAX + 2];

static float s_notch1_coef[5];
static float s_notch2_coef[5];
static float s_notch1_w[2];
static float s_notch2_w[2];

static void reset_filters(void)
{
    memset(s_notch1_w, 0, sizeof(s_notch1_w));
    memset(s_notch2_w, 0, sizeof(s_notch2_w));
}

/*
 * McLeod Pitch Method over a DC-free window.
 * nsdf(tau) = 2 * sum(x[j] * x[j + tau]) / sum(x[j]^2 + x[j + tau]^2)
 */
static float detect_pitch(const float *v, float *clarity)
{
    float best = 0.0f;

    for (int tau = LAG_MIN - 1; tau <= LAG_MAX + 1; tau++) {
        float ac = 0.0f;
        ESP_ERROR_CHECK(dsps_dotprod_f32(v, &v[tau], &ac, WINDOW - tau));
        float m = s_sq[WINDOW - tau] + (s_sq[WINDOW] - s_sq[tau]);
        s_nsdf[tau] = (m > 1e-6f) ? (2.0f * ac / m) : 0.0f;
        if (s_nsdf[tau] > best) {
            best = s_nsdf[tau];
        }
    }
    *clarity = best;

    if (best < CLARITY_MIN) {
        return 0.0f;
    }

    /* First (shortest-lag) strong local maximum avoids octave-down errors. */
    float thresh = MPM_K * best;
    for (int tau = LAG_MIN; tau <= LAG_MAX; tau++) {
        if (s_nsdf[tau] < thresh || s_nsdf[tau] <= s_nsdf[tau - 1] || s_nsdf[tau] < s_nsdf[tau + 1]) {
            continue;
        }
        float y0 = s_nsdf[tau - 1];
        float y1 = s_nsdf[tau];
        float y2 = s_nsdf[tau + 1];
        float den = y0 - 2.0f * y1 + y2;
        float d = 0.0f;
        if (fabsf(den) > 1e-6f) {
            d = 0.5f * (y0 - y2) / den;
            if (d > 0.5f) {
                d = 0.5f;
            } else if (d < -0.5f) {
                d = -0.5f;
            }
        }
        return (float)ADC_SAMPLE_HZ / ((float)tau + d);
    }
    return 0.0f;
}

esp_err_t pitch_detector_init(void)
{
    adc_continuous_handle_cfg_t hcfg = {
        .max_store_buf_size = 8192,     /* ~205 ms DMA ring buffer */
        .conv_frame_size = FRAME_BYTES,
    };
    ESP_RETURN_ON_ERROR(adc_continuous_new_handle(&hcfg, &s_adc), TAG, "adc handle failed");

    adc_digi_pattern_config_t pattern = {
        .atten = ADC_ATTEN_DB_12,
        .channel = PIN_MIC_ADC_CHANNEL,
        .unit = PIN_MIC_ADC_UNIT,
        .bit_width = SOC_ADC_DIGI_MAX_BITWIDTH,
    };
    adc_continuous_config_t cfg = {
        .pattern_num = 1,
        .adc_pattern = &pattern,
        .sample_freq_hz = ADC_SAMPLE_HZ,
        .conv_mode = ADC_CONV_SINGLE_UNIT_1,
    };
    ESP_RETURN_ON_ERROR(adc_continuous_config(s_adc, &cfg), TAG, "adc config failed");

    adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = PIN_MIC_ADC_UNIT,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .default_vref = 1100,           /* fallback if eFuse VRef is absent */
    };
    ESP_RETURN_ON_ERROR(adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali), TAG, "adc cali failed");

    ESP_RETURN_ON_ERROR(adc_continuous_start(s_adc), TAG, "adc start failed");

    /* Normalised notch frequencies (fs = 1.0), unity depth. */
    ESP_RETURN_ON_ERROR(
        dsps_biquad_gen_notch_f32(s_notch1_coef, (float)MAINS_HZ / ADC_SAMPLE_HZ, 0.0f, NOTCH_Q),
        TAG, "notch1 init failed");
    ESP_RETURN_ON_ERROR(
        dsps_biquad_gen_notch_f32(s_notch2_coef, 2.0f * (float)MAINS_HZ / ADC_SAMPLE_HZ, 0.0f, NOTCH_Q),
        TAG, "notch2 init failed");
    reset_filters();

    ESP_LOGI(TAG, "ADC1_CH%d @ %d Hz, window=%d, notches=%d+%d Hz (Q=%.1f)",
             PIN_MIC_ADC_CHANNEL, ADC_SAMPLE_HZ, WINDOW, MAINS_HZ, 2 * MAINS_HZ, NOTCH_Q);
    return ESP_OK;
}

void pitch_detector_discard_frame(void)
{
    uint32_t n = 0;
    (void)adc_continuous_read(s_adc, s_frame, FRAME_BYTES, &n, 20);
    reset_filters();
}

bool pitch_detector_read(pitch_sample_t *out, EventGroupHandle_t sync_eg)
{
    memset(out, 0, sizeof(*out));

    int fill = 0;
    while (fill < WINDOW) {
        if (sync_eg && (xEventGroupGetBits(sync_eg) & SYNC_MOTOR_MOVING_BIT)) {
            pitch_detector_discard_frame();
            return false;
        }

        uint32_t n = 0;
        esp_err_t err = adc_continuous_read(s_adc, s_frame, FRAME_BYTES, &n, 200);
        if (err != ESP_OK) {
            if (err != ESP_ERR_TIMEOUT) {
                ESP_LOGW(TAG, "adc read: %s", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            continue;
        }

        uint32_t ns = 0;
        ESP_ERROR_CHECK(adc_continuous_parse_data(s_adc, s_frame, n, s_parsed, &ns));
        for (uint32_t i = 0; i < ns && fill < WINDOW; i++) {
            if (s_parsed[i].valid && s_parsed[i].channel == PIN_MIC_ADC_CHANNEL) {
                s_raw[fill++] = (int16_t)s_parsed[i].raw_data;
            }
        }
    }

    if (sync_eg && (xEventGroupGetBits(sync_eg) & SYNC_MOTOR_MOVING_BIT)) {
        reset_filters();
        return false;
    }

    for (int i = 0; i < WINDOW; i++) {
        s_x[i] = (float)s_raw[i];
    }
    ESP_ERROR_CHECK(dsps_biquad_f32(s_x, s_scratch, WINDOW, s_notch1_coef, s_notch1_w));
    ESP_ERROR_CHECK(dsps_biquad_f32(s_scratch, s_x, WINDOW, s_notch2_coef, s_notch2_w));

    float sum = 0.0f;
    for (int i = 0; i < WINDOW; i++) {
        sum += s_x[i];
    }
    float mean = sum / (float)WINDOW;

    s_sq[0] = 0.0f;
    for (int i = 0; i < WINDOW; i++) {
        s_x[i] -= mean;
        s_sq[i + 1] = s_sq[i] + s_x[i] * s_x[i];
    }

    int rms_codes = (int)lroundf(sqrtf(s_sq[WINDOW] / (float)WINDOW));
    int bias = (int)lroundf(mean);
    int dc_mv = 0;
    int hi_mv = 0;
    int hi = (bias + rms_codes < 4095) ? (bias + rms_codes) : 4095;
    if (bias < 0) {
        bias = 0;
    }
    ESP_ERROR_CHECK(adc_cali_raw_to_voltage(s_cali, bias, &dc_mv));
    ESP_ERROR_CHECK(adc_cali_raw_to_voltage(s_cali, hi, &hi_mv));
    int rms_mv = hi_mv - dc_mv;

    out->rms_mv = rms_mv;
    out->dc_mv = dc_mv;

    if (rms_mv < RMS_MIN_MV) {
        out->has_signal = false;
        out->valid = false;
        return true;
    }

    out->has_signal = true;
    float clarity = 0.0f;
    float f = detect_pitch(s_x, &clarity);
    out->clarity = clarity;
    out->hz = f;
    out->valid = (f >= F_MIN * 0.5f && f <= F_MAX);
    return true;
}
