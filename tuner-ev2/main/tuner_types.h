/*
 * Shared data types, IPC message payloads, FSM states, and standard tuning table.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    float       hz;
    /* Nominal microsteps per cent at 1/16 microstepping (scaled for bench demo). */
    float       steps_per_cent;
} guitar_string_t;

/* Latest pitch measurement sent from Core 1 (audio_pitch_task) -> Core 0 (tuner_fsm_task). */
typedef struct {
    float   hz;
    float   clarity;
    int     rms_mv;
    int     dc_mv;
    bool    has_signal;
    bool    valid;
} pitch_sample_t;

/* Button events sent from iot_button callbacks -> tuner_fsm_task. */
typedef enum {
    INPUT_NEXT_STRING = 0,  /* Single click: cycle E2..E4 */
    INPUT_TOGGLE_MODE,      /* Long press: AUTO <-> MANUAL */
    INPUT_TOGGLE_ARM,       /* Double click: ARM <-> HOLD (or reset ERROR) */
} input_event_t;

/* Motor move command sent from tuner_fsm_task -> motor_task. */
typedef struct {
    int32_t steps;          /* Positive = CW (tighten), negative = CCW (loosen) */
} motor_cmd_t;

/* Tuner finite state machine states. */
typedef enum {
    TUNER_STATE_LISTEN = 0, /* Armed: acquiring pitch and evaluating error */
    TUNER_STATE_HOLD,       /* Disarmed: displays pitch/target without moving motor */
    TUNER_STATE_ACT,        /* Executing proportional stepper burst via RMT */
    TUNER_STATE_SETTLE,     /* Waiting for mechanical settling before next read */
    TUNER_STATE_IN_TUNE,    /* Within +/- deadband cents of target */
    TUNER_STATE_ERROR,      /* Safety interlock triggered; requires double-click reset */
} tuner_state_t;

/* EventGroup synchronization bits between motor_task, audio_pitch_task, and tuner_fsm_task. */
#define SYNC_MOTOR_MOVING_BIT   (1U << 0)
#define SYNC_MOTOR_DONE_BIT     (1U << 1)
