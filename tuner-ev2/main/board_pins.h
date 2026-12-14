/*
 * Single source of truth for GPIO assignments on ESP32-WROOM-32 (EV2).
 *
 * Avoids strapping pins (GPIO0, 2, 5, 12, 15) and resolves the GPIO18
 * collision between the earlier menu-test and nema-17 prototypes.
 */
#pragma once

#include "driver/gpio.h"
#include "esp_adc/adc_continuous.h"

/* Sensor: MAX4466 analog electret mic -> ADC1_CH6 (input-only, no Wi-Fi conflict) */
#define PIN_MIC_ADC_UNIT        ADC_UNIT_1
#define PIN_MIC_ADC_CHANNEL     ADC_CHANNEL_6   /* GPIO34 */

/* Display: SSD1306 128x64 OLED over I2C0 */
#define PIN_OLED_SDA            GPIO_NUM_21
#define PIN_OLED_SCL            GPIO_NUM_22
#define OLED_I2C_ADDR           0x3C
#define OLED_I2C_HZ             (400 * 1000)

/* Actuator: DRV8825 + NEMA-17 (1/16 microstepping via hardware jumpers) */
#define PIN_MOTOR_STEP          GPIO_NUM_18     /* Driven by RMT peripheral */
#define PIN_MOTOR_DIR           GPIO_NUM_19
#define PIN_MOTOR_EN            GPIO_NUM_23     /* nENBL (active LOW): disabled while listening */

/* User input: tactile push-button (3V3 -> button -> GPIO4, 10k pull-down to GND) */
#define PIN_BUTTON              GPIO_NUM_4
#define BUTTON_ACTIVE_LEVEL     1
