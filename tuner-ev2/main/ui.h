/*
 * SSD1306 128x64 OLED display over I2C + LVGL 9.2 (thread-safe wrapper).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "tuner_types.h"

/**
 * @brief Initialize I2C master bus, SSD1306 panel, LVGL display, tick timer, and lvgl_task (Core 0).
 */
esp_err_t ui_start(void);

/**
 * @brief Update the 3-line OLED status view. Safe to call from any FreeRTOS task.
 */
void ui_render(const char *target_name,
               bool auto_mode,
               tuner_state_t state,
               const pitch_sample_t *pitch,
               int cents,
               int32_t last_cmd_steps,
               const char *err_msg);
