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

/* Safe to call from any task (button callbacks included). */
void ui_show(const char *note, int hz, bool auto_mode)
{
    ui_lock();
    lv_label_set_text_fmt(label, "%s\n%d Hz\n%s", note, hz, auto_mode ? "AUTO" : "MANUAL");
    ui_unlock();
}
