#include "ui.h"

#include <sys/lock.h>

#include "lvgl.h"

static _lock_t api_lock;
static lv_obj_t *label;

void ui_lock(void)
{
    _lock_acquire(&api_lock);
}

void ui_unlock(void)
{
    _lock_release(&api_lock);
}

void ui_init(lv_display_t *disp)
{
    ui_lock();
    label = lv_label_create(lv_display_get_screen_active(disp));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
    ui_unlock();
}

void ui_show_pitch(const char *note, int octave, int hz10, int cents)
{
    ui_lock();
    lv_label_set_text_fmt(label, "%s%d\n%d.%d Hz\n%+d cents",
                          note, octave, hz10 / 10, hz10 % 10, cents);
    ui_unlock();
}

void ui_show_message(const char *msg)
{
    ui_lock();
    lv_label_set_text(label, msg);
    ui_unlock();
}
