/*
 * SSD1306 128x64 OLED over I2C0 + LVGL 9.2 with mutex protection.
 */
#include "ui.h"

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <sys/lock.h>

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "board_pins.h"

#define LCD_H_RES           128
#define LCD_V_RES           64
#define LCD_CMD_BITS        8
#define LCD_PARAM_BITS      8
#define LCD_DC_BIT_OFFSET   6

#define LVGL_TICK_MS        5
#define LVGL_PALETTE_SIZE   8
#define LVGL_TASK_STACK     (4 * 1024)
#define LVGL_TASK_PRIO      2
#define LVGL_TASK_CORE      0

static const char *TAG = "ui";

static _lock_t s_api_lock;
static lv_obj_t *s_label;
static uint8_t s_oled_buffer[LCD_H_RES * LCD_V_RES / 8];

static void ui_lock(void)
{
    _lock_acquire(&s_api_lock);
}

static void ui_unlock(void)
{
    _lock_release(&s_api_lock);
}

static bool on_color_trans_done(esp_lcd_panel_io_handle_t io,
                                esp_lcd_panel_io_event_data_t *edata,
                                void *ctx)
{
    (void)io;
    (void)edata;
    lv_display_flush_ready((lv_display_t *)ctx);
    return false;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    esp_lcd_panel_handle_t panel = lv_display_get_user_data(disp);
    px_map += LVGL_PALETTE_SIZE;

    uint16_t hor_res = lv_display_get_physical_horizontal_resolution(disp);

    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2; x++) {
            bool pixel_on = px_map[(hor_res >> 3) * y + (x >> 3)] & (1 << (7 - (x % 8)));
            uint8_t *buf = s_oled_buffer + hor_res * (y >> 3) + x;
            if (pixel_on) {
                *buf &= ~(1 << (y % 8));
            } else {
                *buf |= (1 << (y % 8));
            }
        }
    }

    esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, s_oled_buffer);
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
        } else if (delay_ms > 200) {
            delay_ms = 200;
        }
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

static const char *state_short_str(tuner_state_t state, int32_t last_cmd_steps)
{
    switch (state) {
    case TUNER_STATE_LISTEN:  return "LIST";
    case TUNER_STATE_HOLD:    return "HOLD";
    case TUNER_STATE_ACT:     return (last_cmd_steps >= 0) ? "CW>>" : "<<CCW";
    case TUNER_STATE_SETTLE:  return "WAIT";
    case TUNER_STATE_IN_TUNE: return "OK!";
    case TUNER_STATE_ERROR:   return "ERR!";
    default:                  return "?";
    }
}

esp_err_t ui_start(void)
{
    ESP_LOGI(TAG, "I2C0 SDA=%d SCL=%d @ %d Hz", (int)PIN_OLED_SDA, (int)PIN_OLED_SCL, OLED_I2C_HZ);

    i2c_master_bus_handle_t bus = NULL;
    const i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_OLED_SDA,
        .scl_io_num = PIN_OLED_SCL,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &bus), TAG, "i2c bus init failed");

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_i2c_config_t io_cfg = {
        .dev_addr = OLED_I2C_ADDR,
        .scl_speed_hz = OLED_I2C_HZ,
        .control_phase_bytes = 1,
        .lcd_cmd_bits = LCD_CMD_BITS,
        .lcd_param_bits = LCD_PARAM_BITS,
        .dc_bit_offset = LCD_DC_BIT_OFFSET,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_cfg, &io), TAG, "lcd io init failed");

    esp_lcd_panel_ssd1306_config_t ssd1306_cfg = {
        .height = LCD_V_RES,
    };
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = -1,
        .bits_per_pixel = 1,
        .vendor_config = &ssd1306_cfg,
    };
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ssd1306(io, &panel_cfg, &panel), TAG, "ssd1306 init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "panel reset failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "panel init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "panel on failed");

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
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_register_event_callbacks(io, &cbs, disp), TAG, "lcd cb failed");

    ui_lock();
    s_label = lv_label_create(lv_display_get_screen_active(disp));
    lv_obj_set_style_text_align(s_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_label);
    lv_label_set_text(s_label, "TUNER EV2\nIniciando...");
    ui_unlock();

    const esp_timer_create_args_t tick_args = {
        .callback = lvgl_tick,
        .name = "lvgl_tick",
    };
    esp_timer_handle_t tick_timer = NULL;
    ESP_RETURN_ON_ERROR(esp_timer_create(&tick_args, &tick_timer), TAG, "lvgl timer create failed");
    ESP_RETURN_ON_ERROR(esp_timer_start_periodic(tick_timer, LVGL_TICK_MS * 1000), TAG, "lvgl timer start failed");

    BaseType_t ok = xTaskCreatePinnedToCore(
        lvgl_task, "lvgl", LVGL_TASK_STACK, NULL, LVGL_TASK_PRIO, NULL, LVGL_TASK_CORE);
    return (ok == pdPASS) ? ESP_OK : ESP_FAIL;
}

void ui_render(const char *target_name,
               bool auto_mode,
               tuner_state_t state,
               const pitch_sample_t *pitch,
               int cents,
               int32_t last_cmd_steps,
               const char *err_msg)
{
    char line1[24];
    char line2[24];
    char line3[24];

    snprintf(line1, sizeof(line1), "%s %s [%s]",
             target_name, auto_mode ? "AUT" : "MAN", state_short_str(state, last_cmd_steps));

    if (state == TUNER_STATE_ERROR) {
        snprintf(line2, sizeof(line2), "%s", err_msg ? err_msg : "SAFETY STOP");
        snprintf(line3, sizeof(line3), "2xCLK: RESET");
    } else if (pitch && pitch->valid) {
        int hz10 = (int)lroundf(pitch->hz * 10.0f);
        snprintf(line2, sizeof(line2), "%d.%d Hz %+dc", hz10 / 10, hz10 % 10, cents);

        if (state == TUNER_STATE_ACT) {
            snprintf(line3, sizeof(line3), "STEP %+" PRId32, last_cmd_steps);
        } else if (state == TUNER_STATE_HOLD) {
            snprintf(line3, sizeof(line3), "2xCLK: ARM");
        } else if (state == TUNER_STATE_IN_TUNE) {
            snprintf(line3, sizeof(line3), "AFINADA!");
        } else {
            snprintf(line3, sizeof(line3), "CLR %d%% %dmV",
                     (int)(pitch->clarity * 100.0f), pitch->rms_mv);
        }
    } else if (pitch && pitch->has_signal) {
        snprintf(line2, sizeof(line2), "no pitch");
        snprintf(line3, sizeof(line3), (state == TUNER_STATE_HOLD) ? "2xCLK: ARM" : "rms %d mV",
                 pitch->rms_mv);
    } else {
        snprintf(line2, sizeof(line2), "no signal");
        snprintf(line3, sizeof(line3), (state == TUNER_STATE_HOLD) ? "2xCLK: ARM" : "Toque cuerda");
    }

    ui_lock();
    if (s_label) {
        lv_label_set_text_fmt(s_label, "%s\n%s\n%s", line1, line2, line3);
    }
    ui_unlock();
}
