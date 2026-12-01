#pragma once

#include "lvgl.h"

/* LVGL is not thread-safe: every call made outside the LVGL task must hold this lock.
 * ui_show_* take it internally, so they are safe from any task. */
void ui_lock(void);
void ui_unlock(void);

void ui_init(lv_display_t *disp);

/* note = "E", octave = 2, hz10 = 824 (82.4 Hz), cents = -12 */
void ui_show_pitch(const char *note, int octave, int hz10, int cents);
void ui_show_message(const char *msg);
