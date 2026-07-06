// src/ui/name_input.c
#include "name_input.h"
#include "ui_common.h"
#include "lvgl.h"
#include <string.h>

static lv_obj_t     *s_panel;
static lv_obj_t     *s_ta;
static name_input_cb s_cb;
static void         *s_user;

static void finish(const char *name) {
    // Copy before closing: the textarea's text dies with the modal.
    char buf[64];
    if (name) {
        strncpy(buf, name, sizeof buf - 1);
        buf[sizeof buf - 1] = 0;
    }
    name_input_cb cb = s_cb;
    void *user = s_user;
    s_cb = 0;
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    if (cb) cb(name ? buf : 0, user);
}

static void on_kb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        const char *txt = lv_textarea_get_text(s_ta);
        if (txt && txt[0]) finish(txt);       // empty name: stay open
    } else if (code == LV_EVENT_CANCEL) {
        finish(0);
    }
}

void name_input_open(const char *title, uint32_t max_len,
                     name_input_cb cb, void *user) {
    s_cb = cb;
    s_user = user;
    s_panel = ui_modal_open(460, 300);
    lv_obj_t *lbl = lv_label_create(s_panel);
    lv_label_set_text(lbl, title);
    lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_ta = lv_textarea_create(s_panel);
    ui_square(s_ta);
    lv_textarea_set_one_line(s_ta, true);
    lv_textarea_set_max_length(s_ta, max_len);
    lv_textarea_set_accepted_chars(s_ta,
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_- ");
    lv_obj_set_width(s_ta, 420);
    lv_obj_align(s_ta, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *kb = lv_keyboard_create(s_panel);
    ui_square(kb);
    lv_obj_set_size(kb, 430, 170);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, s_ta);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_READY, NULL);   // checkmark
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_CANCEL, NULL);  // close key
}
