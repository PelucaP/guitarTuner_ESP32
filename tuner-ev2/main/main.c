/*
 * Guitar Auto-Tuner — EV2 Integrated FreeRTOS Prototype (Grupo 6)
 *
 * Target:   ESP32-WROOM-32 (dual-core Xtensa LX6 @ 240 MHz)
 * Sensor:   MAX4466 -> GPIO34 (ADC1_CH6, 20 kHz DMA, 50/100 Hz notch, McLeod MPM)
 * Actuator: DRV8825 + NEMA-17 -> GPIO18 (STEP/RMT), GPIO19 (DIR), GPIO23 (nENBL)
 * UI:       SSD1306 128x64 OLED (I2C0 GPIO21/22, LVGL 9.2) + button (GPIO4)
 *
 * FreeRTOS SMP architecture:
 *   Core 1: audio_pitch_task (prio 5) -> q_pitch (mailbox, xQueueOverwrite)
 *   Core 0: motor_task       (prio 6) <- q_motor_cmd, sync via EventGroup
 *           tuner_fsm_task   (prio 5) <- q_pitch, q_input -> q_motor_cmd, OLED/UART
 *           lvgl_task        (prio 2) <- mutex-protected LVGL rendering
 */
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "button_gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "iot_button.h"

#include "board_pins.h"
#include "drv8825.h"
#include "pitch_detector.h"
#include "tuner_types.h"
#include "ui.h"

/* Button timing */
#define BUTTON_SHORT_MS         200
#define BUTTON_LONG_MS          1500

/* Closed-loop tuning & safety parameters */
#define DEADBAND_CENTS          3       /* Target accuracy: +/- 3 cents */
#define IN_TUNE_EXIT_CENTS      5       /* Hysteresis to avoid boundary chatter */
#define MAX_ERR_CENTS           200     /* > 2 semitones in MANUAL -> safety ERROR */
#define STABLE_FRAMES_REQ       3       /* Consecutive consistent frames before stepping */
#define STABILITY_TOL_CENTS     15      /* Max frame-to-frame delta for a stable reading */
#define MIN_BURST_STEPS         16      /* Minimum microstep burst at 1/16 */
#define MAX_BURST_STEPS         400     /* Maximum microsteps per burst (1/8 rev) */
#define MAX_TOTAL_STEPS         6400    /* Cumulative safety limit (2 full revs) */
#define SETTLE_MS               300     /* Mechanical settling wait after motor move */
#define MOTOR_TIMEOUT_MS        5000    /* Watchdog timeout for a single RMT move */

/* Stepper speed & ramp (1/16 microstep = 3200 steps/rev) */
#define MOTOR_SPEED_HZ          1200    /* 0.375 rev/s: smooth torque, no step loss */
#define MOTOR_ACCEL_STEPS       120

/* Task stacks, priorities, and core pinning */
#define AUDIO_TASK_STACK        (4 * 1024)
#define AUDIO_TASK_PRIO         5
#define AUDIO_TASK_CORE         1

#define MOTOR_TASK_STACK        (3 * 1024)
#define MOTOR_TASK_PRIO         6
#define MOTOR_TASK_CORE         0

#define FSM_TASK_STACK          (4 * 1024)
#define FSM_TASK_PRIO           5
#define FSM_TASK_CORE           0

static const char *TAG = "tuner";

/* Standard EADGBE guitar tuning (A4 = 440 Hz). */
static const guitar_string_t GUITAR_STRINGS[] = {
    {"E2",  82.41f,  1.0f},
    {"A2", 110.00f,  1.7f},
    {"D3", 146.83f,  2.9f},
    {"G3", 196.00f,  5.2f},
    {"B3", 246.94f,  8.3f},
    {"E4", 329.63f, 14.0f},
};
#define GUITAR_STRING_COUNT (sizeof(GUITAR_STRINGS) / sizeof(GUITAR_STRINGS[0]))

static QueueHandle_t s_q_pitch;
static QueueHandle_t s_q_input;
static QueueHandle_t s_q_motor_cmd;
static EventGroupHandle_t s_eg_sync;
static drv8825_t s_motor;

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static const char *state_name(tuner_state_t s)
{
    switch (s) {
    case TUNER_STATE_LISTEN:  return "LISTEN";
    case TUNER_STATE_HOLD:    return "HOLD";
    case TUNER_STATE_ACT:     return "ACT";
    case TUNER_STATE_SETTLE:  return "SETTLE";
    case TUNER_STATE_IN_TUNE: return "IN_TUNE";
    case TUNER_STATE_ERROR:   return "ERROR";
    default:                  return "UNKNOWN";
    }
}

static size_t find_nearest_string(float hz)
{
    size_t best_idx = 0;
    float best_abs = 1e9f;
    for (size_t i = 0; i < GUITAR_STRING_COUNT; i++) {
        float c = fabsf(1200.0f * log2f(hz / GUITAR_STRINGS[i].hz));
        if (c < best_abs) {
            best_abs = c;
            best_idx = i;
        }
    }
    return best_idx;
}

static int32_t compute_burst_steps(int err_cents, const guitar_string_t *str)
{
    /* Negative cents (flat) -> positive steps (CW tighten).
     * Positive cents (sharp) -> negative steps (CCW loosen). */
    int32_t mag = (int32_t)lroundf((float)abs(err_cents) * str->steps_per_cent);
    if (mag < MIN_BURST_STEPS) {
        mag = MIN_BURST_STEPS;
    } else if (mag > MAX_BURST_STEPS) {
        mag = MAX_BURST_STEPS;
    }
    return (err_cents < 0) ? mag : -mag;
}

/* ------------------------------------------------------------------------- */
/* Button callbacks (decoupled via q_input)                                  */
/* ------------------------------------------------------------------------- */

static void on_single_click(void *handle, void *usr_data)
{
    (void)handle;
    (void)usr_data;
    input_event_t ev = INPUT_NEXT_STRING;
    (void)xQueueSend(s_q_input, &ev, 0);
}

static void on_long_press(void *handle, void *usr_data)
{
    (void)handle;
    (void)usr_data;
    input_event_t ev = INPUT_TOGGLE_MODE;
    (void)xQueueSend(s_q_input, &ev, 0);
}

static void on_double_click(void *handle, void *usr_data)
{
    (void)handle;
    (void)usr_data;
    input_event_t ev = INPUT_TOGGLE_ARM;
    (void)xQueueSend(s_q_input, &ev, 0);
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
    ESP_ERROR_CHECK(iot_button_register_cb(btn, BUTTON_DOUBLE_CLICK, NULL, on_double_click, NULL));

    ESP_LOGI(TAG, "button on GPIO%d (active %s): 1x=string, long=mode, 2x=ARM/HOLD",
             (int)PIN_BUTTON, BUTTON_ACTIVE_LEVEL ? "HIGH" : "LOW");
}

/* ------------------------------------------------------------------------- */
/* Core 1 Task: continuous ADC DMA + MPM pitch estimation                    */
/* ------------------------------------------------------------------------- */

static void audio_pitch_task(void *arg)
{
    (void)arg;
    pitch_sample_t sample;

    while (true) {
        if (xEventGroupGetBits(s_eg_sync) & SYNC_MOTOR_MOVING_BIT) {
            pitch_detector_discard_frame();
            continue;
        }

        if (pitch_detector_read(&sample, s_eg_sync)) {
            (void)xQueueOverwrite(s_q_pitch, &sample);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Core 0 Task: deterministic RMT stepper control                            */
/* ------------------------------------------------------------------------- */

static void motor_task(void *arg)
{
    (void)arg;
    motor_cmd_t cmd;

    while (true) {
        if (xQueueReceive(s_q_motor_cmd, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        xEventGroupClearBits(s_eg_sync, SYNC_MOTOR_DONE_BIT);
        xEventGroupSetBits(s_eg_sync, SYNC_MOTOR_MOVING_BIT);

        esp_err_t err = drv8825_move(&s_motor, cmd.steps);
        /* De-energize coils right after stepping to eliminate chopping noise & heat. */
        (void)drv8825_enable(&s_motor, false);

        xEventGroupClearBits(s_eg_sync, SYNC_MOTOR_MOVING_BIT);
        xEventGroupSetBits(s_eg_sync, SYNC_MOTOR_DONE_BIT);

        if (err != ESP_OK) {
            ESP_LOGW(TAG, "motor move %" PRId32 " failed: %s", cmd.steps, esp_err_to_name(err));
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Core 0 Task: Finite State Machine & telemetry                             */
/* ------------------------------------------------------------------------- */

static void tuner_fsm_task(void *arg)
{
    (void)arg;

    tuner_state_t state = TUNER_STATE_LISTEN;
    size_t selected = 0;            /* Default: E2 */
    bool auto_mode = true;
    int32_t accum_steps = 0;
    int32_t last_cmd_steps = 0;
    int stable_count = 0;
    int overrange_count = 0;
    int last_cents = 0;
    const char *err_msg = NULL;
    pitch_sample_t latest_pitch = {0};

    ui_render(GUITAR_STRINGS[selected].name, auto_mode, state, &latest_pitch, 0, 0, NULL);

    while (true) {
        bool need_ui_refresh = false;

        /* 1. Handle user input events (blocking up to 30 ms for responsive UI). */
        input_event_t ev;
        if (xQueueReceive(s_q_input, &ev, pdMS_TO_TICKS(30)) == pdTRUE) {
            do {
                if (ev == INPUT_NEXT_STRING) {
                    selected = (selected + 1) % GUITAR_STRING_COUNT;
                    stable_count = 0;
                    overrange_count = 0;
                    accum_steps = 0;
                    if (state == TUNER_STATE_IN_TUNE) {
                        state = TUNER_STATE_LISTEN;
                    }
                    ESP_LOGI(TAG, "UI: target -> %s (%.2f Hz)",
                             GUITAR_STRINGS[selected].name, GUITAR_STRINGS[selected].hz);
                } else if (ev == INPUT_TOGGLE_MODE) {
                    auto_mode = !auto_mode;
                    stable_count = 0;
                    overrange_count = 0;
                    ESP_LOGI(TAG, "UI: mode -> %s", auto_mode ? "AUTO" : "MANUAL");
                } else if (ev == INPUT_TOGGLE_ARM) {
                    stable_count = 0;
                    overrange_count = 0;
                    if (state == TUNER_STATE_ERROR) {
                        err_msg = NULL;
                        accum_steps = 0;
                        state = TUNER_STATE_LISTEN;
                        ESP_LOGI(TAG, "FSM: ERROR cleared -> LISTEN");
                    } else if (state == TUNER_STATE_HOLD) {
                        state = TUNER_STATE_LISTEN;
                        ESP_LOGI(TAG, "FSM: motor ARMED -> LISTEN");
                    } else {
                        state = TUNER_STATE_HOLD;
                        ESP_LOGI(TAG, "FSM: motor DISARMED -> HOLD");
                    }
                }
                need_ui_refresh = true;
            } while (xQueueReceive(s_q_input, &ev, 0) == pdTRUE);
        }

        /* 2. Consume latest pitch estimate from Core 1. */
        bool got_pitch = (xQueueReceive(s_q_pitch, &latest_pitch, 0) == pdTRUE);
        if (got_pitch) {
            need_ui_refresh = true;
        }

        if (auto_mode && latest_pitch.valid) {
            selected = find_nearest_string(latest_pitch.hz);
        }
        const guitar_string_t *target = &GUITAR_STRINGS[selected];
        int cents = latest_pitch.valid
                        ? (int)lroundf(1200.0f * log2f(latest_pitch.hz / target->hz))
                        : 0;

        /* 3. Execute FSM logic. */
        switch (state) {
        case TUNER_STATE_HOLD:
            if (got_pitch && latest_pitch.valid) {
                ESP_LOGI(TAG, "[HOLD] tgt=%s(%.1fHz) meas=%.1fHz err=%+dc clr=%d%% rms=%dmV",
                         target->name, target->hz, latest_pitch.hz, cents,
                         (int)(latest_pitch.clarity * 100.0f), latest_pitch.rms_mv);
            }
            break;

        case TUNER_STATE_ERROR:
            /* Wait for explicit INPUT_TOGGLE_ARM (double-click) reset. */
            break;

        case TUNER_STATE_IN_TUNE:
            if (got_pitch && (!latest_pitch.valid || abs(cents) > IN_TUNE_EXIT_CENTS)) {
                state = TUNER_STATE_LISTEN;
                stable_count = 0;
                need_ui_refresh = true;
                ESP_LOGI(TAG, "FSM: IN_TUNE -> LISTEN");
            }
            break;

        case TUNER_STATE_LISTEN:
            if (!got_pitch) {
                break;
            }
            if (!latest_pitch.valid) {
                stable_count = 0;
                overrange_count = 0;
                break;
            }

            if (abs(cents) <= DEADBAND_CENTS) {
                stable_count = 0;
                overrange_count = 0;
                state = TUNER_STATE_IN_TUNE;
                ESP_LOGI(TAG, "[IN_TUNE] tgt=%s(%.1fHz) meas=%.1fHz err=%+dc clr=%d%%",
                         target->name, target->hz, latest_pitch.hz, cents,
                         (int)(latest_pitch.clarity * 100.0f));
                break;
            }

            if (abs(cents) > MAX_ERR_CENTS) {
                stable_count = 0;
                if (!auto_mode) {
                    overrange_count++;
                    if (overrange_count >= STABLE_FRAMES_REQ) {
                        state = TUNER_STATE_ERROR;
                        err_msg = "ERR >200c";
                        ESP_LOGE(TAG, "[ERROR] |cents|=%d > %d in MANUAL (%s, meas=%.1fHz)",
                                 abs(cents), MAX_ERR_CENTS, target->name, latest_pitch.hz);
                    }
                }
                break;
            }

            overrange_count = 0;
            if (stable_count == 0 || abs(cents - last_cents) <= STABILITY_TOL_CENTS) {
                stable_count++;
            } else {
                stable_count = 1;
            }
            last_cents = cents;

            ESP_LOGI(TAG, "[LISTEN] tgt=%s(%.1fHz) meas=%.1fHz err=%+dc clr=%d%% rms=%dmV stb=%d/%d",
                     target->name, target->hz, latest_pitch.hz, cents,
                     (int)(latest_pitch.clarity * 100.0f), latest_pitch.rms_mv,
                     stable_count, STABLE_FRAMES_REQ);

            if (stable_count >= STABLE_FRAMES_REQ) {
                stable_count = 0;
                int32_t steps = compute_burst_steps(cents, target);
                if (labs((long)(accum_steps + steps)) > MAX_TOTAL_STEPS) {
                    state = TUNER_STATE_ERROR;
                    err_msg = "MAX STEPS";
                    ESP_LOGE(TAG, "[ERROR] cumulative step limit exceeded (%" PRId32 ")", accum_steps + steps);
                    break;
                }

                last_cmd_steps = steps;
                xEventGroupClearBits(s_eg_sync, SYNC_MOTOR_DONE_BIT);
                motor_cmd_t cmd = {.steps = steps};
                if (xQueueSend(s_q_motor_cmd, &cmd, 0) == pdTRUE) {
                    state = TUNER_STATE_ACT;
                    ESP_LOGI(TAG, "[ACT] tgt=%s err=%+dc -> cmd=%+" PRId32 " steps (acc=%" PRId32 ")",
                             target->name, cents, steps, accum_steps);
                    ui_render(target->name, auto_mode, state, &latest_pitch, cents, last_cmd_steps, NULL);

                    EventBits_t bits = xEventGroupWaitBits(
                        s_eg_sync, SYNC_MOTOR_DONE_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(MOTOR_TIMEOUT_MS));
                    if (!(bits & SYNC_MOTOR_DONE_BIT)) {
                        state = TUNER_STATE_ERROR;
                        err_msg = "MTR TMOUT";
                        ESP_LOGE(TAG, "[ERROR] motor move timeout");
                    } else {
                        accum_steps += last_cmd_steps;
                        state = TUNER_STATE_SETTLE;
                        ui_render(target->name, auto_mode, state, &latest_pitch, cents, last_cmd_steps, NULL);
                        vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));

                        /* Discard any stale sample captured right before or during settling. */
                        pitch_sample_t stale;
                        (void)xQueueReceive(s_q_pitch, &stale, 0);
                        state = TUNER_STATE_LISTEN;
                        ESP_LOGI(TAG, "[SETTLE] done (%d ms) -> LISTEN (acc=%" PRId32 ")",
                                 SETTLE_MS, accum_steps);
                    }
                    need_ui_refresh = true;
                }
            }
            break;

        default:
            state = TUNER_STATE_LISTEN;
            break;
        }

        if (need_ui_refresh) {
            ui_render(target->name, auto_mode, state, &latest_pitch, cents, last_cmd_steps, err_msg);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Entry point                                                               */
/* ------------------------------------------------------------------------- */

void app_main(void)
{
    ESP_LOGI(TAG, "=== Guitar Auto-Tuner EV2 (Grupo 6) ===");

    /* 1. IPC primitives */
    s_q_pitch = xQueueCreate(1, sizeof(pitch_sample_t));
    s_q_input = xQueueCreate(8, sizeof(input_event_t));
    s_q_motor_cmd = xQueueCreate(2, sizeof(motor_cmd_t));
    s_eg_sync = xEventGroupCreate();
    configASSERT(s_q_pitch && s_q_input && s_q_motor_cmd && s_eg_sync);

    /* 2. Peripherals & HAL drivers */
    ESP_ERROR_CHECK(ui_start());
    ESP_ERROR_CHECK(pitch_detector_init());

    const drv8825_config_t motor_cfg = {
        .step_gpio = PIN_MOTOR_STEP,
        .dir_gpio = PIN_MOTOR_DIR,
        .en_gpio = PIN_MOTOR_EN,
        .m0_gpio = GPIO_NUM_NC,
        .m1_gpio = GPIO_NUM_NC,
        .m2_gpio = GPIO_NUM_NC,
        .microstep = DRV8825_MICROSTEP_1_16,
        .dir_cw_level = 0,
        .speed_hz = MOTOR_SPEED_HZ,
        .accel_steps = MOTOR_ACCEL_STEPS,
    };
    ESP_ERROR_CHECK(drv8825_init(&s_motor, &motor_cfg));
    button_init();

    /* 3. FreeRTOS SMP tasks */
    BaseType_t ok;
    ok = xTaskCreatePinnedToCore(
        audio_pitch_task, "audio_pitch", AUDIO_TASK_STACK, NULL, AUDIO_TASK_PRIO, NULL, AUDIO_TASK_CORE);
    configASSERT(ok == pdPASS);

    ok = xTaskCreatePinnedToCore(
        motor_task, "motor_ctrl", MOTOR_TASK_STACK, NULL, MOTOR_TASK_PRIO, NULL, MOTOR_TASK_CORE);
    configASSERT(ok == pdPASS);

    ok = xTaskCreatePinnedToCore(
        tuner_fsm_task, "tuner_fsm", FSM_TASK_STACK, NULL, FSM_TASK_PRIO, NULL, FSM_TASK_CORE);
    configASSERT(ok == pdPASS);

    ESP_LOGI(TAG, "RTOS ready: audio(Core %d), motor/fsm/lvgl(Core %d) — state=%s",
             AUDIO_TASK_CORE, FSM_TASK_CORE, state_name(TUNER_STATE_LISTEN));
}
