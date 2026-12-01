#include <assert.h>
#include <stdbool.h>
#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "button_gpio.h"
#include "iot_button.h"
#include "lvgl.h"

#include "ui.h"

static const char *TAG = "menu-test";

#define PIN_SDA             21
#define PIN_SCL             22
#define PIN_BUTTON          18
/* Wiring: 3V3 -> button -> GPIO4, 10k from GPIO4 -> GND (idle LOW, press HIGH). */
#define BUTTON_ACTIVE_LEVEL 1
#define BUTTON_SHORT_MS     200
#define BUTTON_LONG_MS      1500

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

/* Standard tuning, low frequency to high. */
typedef struct {
    const char *note;
    int hz;
} target_note_t;

static const target_note_t TUNING[] = {
    {"E2", 82}, {"A2", 110}, {"D3", 147},
    {"G3", 196}, {"B3", 247}, {"E4", 330},
};
#define TUNING_COUNT (sizeof(TUNING) / sizeof(TUNING[0]))

/* One buffer for the whole frame: LVGL is set to full-refresh mode. */
static uint8_t oled_buffer[LCD_H_RES * LCD_V_RES / 8];

static size_t selected;
static bool auto_mode = true;

static void show_selection(void)
{
    ui_show(TUNING[selected].note, TUNING[selected].hz, auto_mode);
    ESP_LOGI(TAG, "%s %d Hz [%s]", TUNING[selected].note, TUNING[selected].hz,
             auto_mode ? "auto" : "manual");
}

static void on_single_click(void *handle, void *usr_data)
{
    (void)handle;
    (void)usr_data;
    selected = (selected + 1) % TUNING_COUNT;   /* 6 -> 0 wraps the menu */
    show_selection();
}

static void on_long_press(void *handle, void *usr_data)
{
    (void)handle;
    (void)usr_data;
    /* Cosmetic only for now: no behavior behind the mode. */
    auto_mode = !auto_mode;
    show_selection();
}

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

static void button_init(void)
{
    const button_config_t btn_cfg = {
        .long_press_time = BUTTON_LONG_MS,
        .short_press_time = BUTTON_SHORT_MS,
    };
    const button_gpio_config_t gpio_cfg = {
        .gpio_num = PIN_BUTTON,
        .active_level = BUTTON_ACTIVE_LEVEL,
        .enable_power_save = true,
    };

    button_handle_t btn = NULL;
    ESP_ERROR_CHECK(iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &btn));
    ESP_ERROR_CHECK(iot_button_register_cb(btn, BUTTON_SINGLE_CLICK, NULL, on_single_click, NULL));
    ESP_ERROR_CHECK(iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, NULL, on_long_press, NULL));

    ESP_LOGI(TAG, "button on GPIO%d: short=%dms long=%dms",
             PIN_BUTTON, BUTTON_SHORT_MS, BUTTON_LONG_MS);
}

void app_main(void)
{
    lv_display_t *disp = display_init();
    ui_init(disp);
    button_init();
    show_selection();
}
