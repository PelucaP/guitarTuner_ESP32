#pragma once

#include <stdbool.h>

#include "lvgl.h"

/* LVGL is not thread-safe: every call made outside the LVGL task must hold this lock. */
void ui_lock(void);
void ui_unlock(void);

void ui_init(lv_display_t *disp);
void ui_show(const char *note, int hz, bool auto_mode);
