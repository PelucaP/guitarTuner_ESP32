/*
 * Pitch detector front-end: MAX4466 -> ADC1 continuous DMA (20 kHz) ->
 * eFuse calibration -> 50 Hz + 100 Hz mains notch (Chile) -> McLeod MPM (NSDF).
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "tuner_types.h"

/**
 * @brief Configure ADC1 continuous DMA, line-fitting calibration, and notch filters.
 */
esp_err_t pitch_detector_init(void);

/**
 * @brief Drain one DMA chunk and clear filter state while the motor is running.
 */
void pitch_detector_discard_frame(void);

/**
 * @brief Acquire one 2048-sample window (~102 ms) and run MPM pitch estimation.
 *
 * Aborts immediately and returns false if SYNC_MOTOR_MOVING_BIT is raised in
 * sync_eg during capture, preventing motor chopping noise from entering DSP.
 */
bool pitch_detector_read(pitch_sample_t *out, EventGroupHandle_t sync_eg);
