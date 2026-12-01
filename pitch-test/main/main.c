/*
 * Guitar tuner front end - ESP32-D0WD-V3 (WROOM-32E), MAX4466 OUT -> GPIO34.
 *
 * Everything except the detector itself is an Espressif-official building block:
 *
 *   Capture   adc_continuous + adc_continuous_parse_data
 *             $IDF_PATH/examples/peripherals/adc/continuous_read
 *   Level     adc_cali line fitting (eFuse VRef) -> real millivolts
 *   Filter    esp-dsp: dsps_biquad_gen_notch_f32 + dsps_biquad_f32 (LX6 asm)
 *             managed_components/espressif__esp-dsp/examples/iir
 *   Correlate esp-dsp: dsps_dotprod_f32 (LX6 asm), NSDF numerator
 *             managed_components/espressif__esp-dsp/examples/dotprod
 *   Display   esp_lcd SSD1306 over I2C + LVGL 9.2
 *             $IDF_PATH/examples/peripherals/lcd/i2c_oled
 *
 * Espressif publishes no pitch/tuner library, so the detector is McLeod's MPM
 * (NSDF + first key maximum + parabolic interpolation) on top of the above.
 * Result goes to the OLED, not to the serial monitor.
 *
 * Chain: 20 kHz DMA -> 2048-sample window (102 ms) -> mains notch ->
 * DC removal -> MPM over lags 14..285 (70..1400 Hz) -> note + cents.
 *
 * GPIO34 is ADC1_CH6: no strapping, not shared with the radio, and eFuse VRef
 * calibration applies. VCC of the MAX4466 must be 3V3; its output idles at
 * ~Vcc/2. Mains hum is the accuracy killer: 60 Hz at half the guitar's
 * amplitude pulls the NSDF peak ~12 cents sharp. Set MAINS_HZ to 50 where the
 * grid is 50 Hz.
 */

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "dsps_biquad.h"
#include "dsps_biquad_gen.h"
#include "dsps_dotprod.h"
#include "lvgl.h"

#include "ui.h"

#define MIC_ADC_UNIT    ADC_UNIT_1
#define MIC_ADC_CHANNEL ADC_CHANNEL_6   /* GPIO34 = ADC1_CH6 */

#define ADC_SAMPLE_HZ 20000             /* adc_continuous floor on ESP32 */
#define WINDOW        2048              /* 102 ms -> ~8 periods of E2 */
#define FRAME_BYTES   512               /* multiple of 4; 256 samples */

#define F_MIN       70.0f               /* below drop-D 73.4 Hz */
#define F_MAX       1400.0f             /* above E6 1318.5 Hz */
#define LAG_MIN     14                  /* ADC_SAMPLE_HZ / F_MAX */
#define LAG_MAX     285                 /* ADC_SAMPLE_HZ / F_MIN */
#define MPM_K       0.90f               /* first key max >= K * best */
#define CLARITY_MIN 0.80f               /* below this: no pitch */
#define RMS_MIN_MV  5

#define MAINS_HZ 60                     /* 50 where the grid is 50 Hz */
#define NOTCH_Q  8.0f                   /* ~MAINS_HZ/Q wide */

#define PIN_SDA             21
#define PIN_SCL             22

#define LCD_H_RES           128
#define LCD_V_RES           64
#define LCD_I2C_ADDR        0x3C
#define LCD_I2C_HZ          (400 * 1000)
#define LCD_CMD_BITS        8
#define LCD_PARAM_BITS      8
#define LCD_DC_BIT_OFFSET   6

#define LVGL_TICK_MS        5
#define LVGL_PALETTE_SIZE   8
#define LVGL_TASK_STACK     (4 * 1024)
#define LVGL_TASK_PRIO      2

static const char *TAG = "pitch";
static const char *NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F",
                                    "F#", "G", "G#", "A", "A#", "B"};

/* Filtered, DC-free analysis window and its prefix sums of squares, rebuilt
 * every window. sq[] turns the NSDF denominator into two lookups. */
static float x[WINDOW];
static float scratch[WINDOW];
static float sq[WINDOW + 1];

static float notch1_coef[5], notch2_coef[5];
static float notch1_w[2], notch2_w[2];

/* One buffer for the whole frame: LVGL is set to full-refresh mode. */
static uint8_t oled_buffer[LCD_H_RES * LCD_V_RES / 8];

static bool on_color_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata, void *ctx)
{
    (void)io;
    (void)edata;
    lv_display_flush_ready((lv_display_t *)ctx);
    return false;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    esp_lcd_panel_handle_t panel = lv_display_get_user_data(disp);
    /* LVGL reserves 2 x 4 bytes at the start of the buffer for a palette. */
    px_map += LVGL_PALETTE_SIZE;

    uint16_t hor_res = lv_display_get_physical_horizontal_resolution(disp);

    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2; x++) {
            /* LVGL packs 1bpp MSB first; the SSD1306 wants it mapped vertically. */
            bool pixel_on = px_map[(hor_res >> 3) * y + (x >> 3)] & (1 << (7 - x % 8));
            uint8_t *buf = oled_buffer + hor_res * (y >> 3) + x;
            if (pixel_on) {
                *buf &= ~(1 << (y % 8));
            } else {
                *buf |= (1 << (y % 8));
            }
        }
    }

    esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, oled_buffer);
}

static void lvgl_tick(void *arg)
{
    (void)arg;
    lv_tick_inc(LVGL_TICK_MS);
}

static void lvgl_task(void *arg)
{
    (void)arg;
    while (true) {
        ui_lock();
        uint32_t delay_ms = lv_timer_handler();
        ui_unlock();

        if (delay_ms < 5) {
            delay_ms = 5;
        } else if (delay_ms > 500) {
            delay_ms = 500;
        }
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

static lv_display_t *display_init(void)
{
    ESP_LOGI(TAG, "I2C bus SDA=%d SCL=%d", PIN_SDA, PIN_SCL);
    i2c_master_bus_handle_t bus = NULL;
    const i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_i2c_config_t io_cfg = {
        .dev_addr = LCD_I2C_ADDR,
        .scl_speed_hz = LCD_I2C_HZ,
        .control_phase_bytes = 1,               /* SSD1306 */
        .lcd_cmd_bits = LCD_CMD_BITS,
        .lcd_param_bits = LCD_PARAM_BITS,
        .dc_bit_offset = LCD_DC_BIT_OFFSET,     /* SSD1306 */
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(bus, &io_cfg, &io));

    esp_lcd_panel_ssd1306_config_t ssd1306_cfg = {
        .height = LCD_V_RES,
    };
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = -1,                   /* module has no reset pin */
        .bits_per_pixel = 1,
        .vendor_config = &ssd1306_cfg,
    };
    esp_lcd_panel_handle_t panel = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(io, &panel_cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

    lv_init();
    lv_display_t *disp = lv_display_create(LCD_H_RES, LCD_V_RES);
    lv_display_set_user_data(disp, panel);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_I1);

    size_t buf_sz = LCD_H_RES * LCD_V_RES / 8 + LVGL_PALETTE_SIZE;
    void *buf = heap_caps_calloc(1, buf_sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    assert(buf);
    lv_display_set_buffers(disp, buf, NULL, buf_sz, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(disp, flush_cb);

    const esp_lcd_panel_io_callbacks_t cbs = {
        .on_color_trans_done = on_color_trans_done,
    };
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io, &cbs, disp));

    const esp_timer_create_args_t tick_args = {
        .callback = lvgl_tick,
        .name = "lvgl_tick",
    };
    esp_timer_handle_t tick_timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer, LVGL_TICK_MS * 1000));

    BaseType_t created = xTaskCreate(lvgl_task, "lvgl", LVGL_TASK_STACK, NULL, LVGL_TASK_PRIO, NULL);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_FAIL);

    return disp;
}

/*
 * McLeod Pitch Method over a DC-free window. Returns f0 in Hz, or 0 if the
 * NSDF never gets clear enough. *clarity gets the best NSDF value (0..1).
 *
 * nsdf(t) = 2*sum(x[j]*x[j+t]) / sum(x[j]^2 + x[j+t]^2)
 * Numerator: esp-dsp dot product. Denominator: prefix sums, because
 * sum(x[j+t]^2, j < N-t) is sq[N-t] + (sq[N] - sq[t]).
 */
static float detect_pitch(const float *v, float *clarity)
{
    static float nsdf[LAG_MAX + 2];
    float best = 0.0f;

    for (int tau = LAG_MIN - 1; tau <= LAG_MAX + 1; tau++) {
        float ac = 0.0f;
        ESP_ERROR_CHECK(dsps_dotprod_f32(v, &v[tau], &ac, WINDOW - tau));
        float m = sq[WINDOW - tau] + (sq[WINDOW] - sq[tau]);
        nsdf[tau] = (m > 1e-6f) ? 2.0f * ac / m : 0.0f;
        if (nsdf[tau] > best) {
            best = nsdf[tau];
        }
    }
    *clarity = best;

    if (best < CLARITY_MIN) {
        return 0.0f;
    }

    /* First (shortest-lag) strong maximum: avoids reporting the octave below. */
    float thresh = MPM_K * best;
    for (int tau = LAG_MIN; tau <= LAG_MAX; tau++) {
        if (nsdf[tau] < thresh || nsdf[tau] <= nsdf[tau - 1] || nsdf[tau] < nsdf[tau + 1]) {
            continue;
        }
        float y0 = nsdf[tau - 1], y1 = nsdf[tau], y2 = nsdf[tau + 1];
        float den = y0 - 2.0f * y1 + y2;
        float d = 0.0f;
        if (fabsf(den) > 1e-6f) {
            d = 0.5f * (y0 - y2) / den;
            if (d > 0.5f) d = 0.5f;
            if (d < -0.5f) d = -0.5f;
        }
        return (float)ADC_SAMPLE_HZ / ((float)tau + d);
    }
    return 0.0f;
}

void app_main(void)
{
    ui_init(display_init());

    adc_continuous_handle_t adc = NULL;
    adc_continuous_handle_cfg_t hcfg = {
        .max_store_buf_size = 8192,     /* 205 ms of backlog */
        .conv_frame_size = FRAME_BYTES,
    };
    ESP_ERROR_CHECK(adc_continuous_new_handle(&hcfg, &adc));

    adc_digi_pattern_config_t pattern = {
        .atten = ADC_ATTEN_DB_12,
        .channel = MIC_ADC_CHANNEL,
        .unit = MIC_ADC_UNIT,
        .bit_width = SOC_ADC_DIGI_MAX_BITWIDTH,
    };
    adc_continuous_config_t cfg = {
        .pattern_num = 1,
        .adc_pattern = &pattern,
        .sample_freq_hz = ADC_SAMPLE_HZ,
        .conv_mode = ADC_CONV_SINGLE_UNIT_1,
    };
    ESP_ERROR_CHECK(adc_continuous_config(adc, &cfg));

    adc_cali_handle_t cali = NULL;
    adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = MIC_ADC_UNIT,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .default_vref = 1100,           /* only used if eFuse VRef is absent */
    };
    ESP_ERROR_CHECK(adc_cali_create_scheme_line_fitting(&cali_cfg, &cali));

    ESP_ERROR_CHECK(adc_continuous_start(adc));

    /* Normalised frequency (the generator takes fs = 1), unity depth. */
    ESP_ERROR_CHECK(dsps_biquad_gen_notch_f32(notch1_coef, (float)MAINS_HZ / ADC_SAMPLE_HZ, 0.0f, NOTCH_Q));
    ESP_ERROR_CHECK(dsps_biquad_gen_notch_f32(notch2_coef, 2.0f * (float)MAINS_HZ / ADC_SAMPLE_HZ, 0.0f, NOTCH_Q));

    ESP_LOGI(TAG, "GPIO34/ADC1_CH6, %d Hz, %d-sample window, notches %d+%d Hz",
             ADC_SAMPLE_HZ, WINDOW, MAINS_HZ, 2 * MAINS_HZ);

    static uint8_t frame[FRAME_BYTES] __attribute__((aligned(4)));
    static int16_t raw[WINDOW];
    static adc_continuous_data_t parsed[FRAME_BYTES / SOC_ADC_DIGI_RESULT_BYTES];

    for (;;) {
        int fill = 0;
        while (fill < WINDOW) {
            uint32_t n = 0;
            esp_err_t err = adc_continuous_read(adc, frame, FRAME_BYTES, &n, 1000);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "adc read: %s", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            uint32_t ns = 0;
            ESP_ERROR_CHECK(adc_continuous_parse_data(adc, frame, n, parsed, &ns));
            for (uint32_t i = 0; i < ns && fill < WINDOW; i++) {
                if (parsed[i].valid && parsed[i].channel == MIC_ADC_CHANNEL) {
                    raw[fill++] = (int16_t)parsed[i].raw_data;
                }
            }
        }

        for (int i = 0; i < WINDOW; i++) {
            x[i] = (float)raw[i];
        }
        ESP_ERROR_CHECK(dsps_biquad_f32(x, scratch, WINDOW, notch1_coef, notch1_w));
        ESP_ERROR_CHECK(dsps_biquad_f32(scratch, x, WINDOW, notch2_coef, notch2_w));

        float sum = 0.0f;
        for (int i = 0; i < WINDOW; i++) {
            sum += x[i];
        }
        float mean = sum / WINDOW;
        sq[0] = 0.0f;
        for (int i = 0; i < WINDOW; i++) {
            x[i] -= mean;
            sq[i + 1] = sq[i] + x[i] * x[i];
        }

        /* Level from eFuse calibration: slope of the raw->mV curve at the bias. */
        int rms_codes = (int)lroundf(sqrtf(sq[WINDOW] / WINDOW));
        int bias = (int)lroundf(mean);
        int dc_mv = 0, hi_mv = 0;
        int hi = (bias + rms_codes < 4095) ? bias + rms_codes : 4095;
        ESP_ERROR_CHECK(adc_cali_raw_to_voltage(cali, bias, &dc_mv));
        ESP_ERROR_CHECK(adc_cali_raw_to_voltage(cali, hi, &hi_mv));
        int rms_mv = hi_mv - dc_mv;

        if (rms_mv < RMS_MIN_MV) {
            ui_show_message("no signal");
            continue;
        }

        float clarity = 0.0f;
        float f = detect_pitch(x, &clarity);
        if (f < F_MIN * 0.5f) {
            ui_show_message("no pitch");
            continue;
        }

        float midi_f = 69.0f + 12.0f * log2f(f / 440.0f);
        int midi = (int)lroundf(midi_f);
        if (midi < 0 || midi > 127) {
            ui_show_message("no pitch");
            continue;
        }
        int cents = (int)lroundf((midi_f - (float)midi) * 100.0f);
        int hz10 = (int)lroundf(f * 10.0f);

        ui_show_pitch(NOTE_NAME[midi % 12], midi / 12 - 1, hz10, cents);
        ESP_LOGD(TAG, "%s%d  %d.%d Hz  %+d cents  rms=%d mV  dc=%d mV  clarity=%d%%",
                 NOTE_NAME[midi % 12], midi / 12 - 1, hz10 / 10, hz10 % 10, cents,
                 rms_mv, dc_mv, (int)(clarity * 100.0f));
    }
}
