// src/ui/ui_common.c
#include "ui/ui_common.h"
#include "ui/nav.h"

void ui_square(lv_obj_t *obj) {
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_clip_corner(obj, false, 0);
}

static void on_home(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

void ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb) {
    if (back_cb) {
        lv_obj_t *back = lv_button_create(scr);
        ui_square(back);
        lv_obj_set_size(back, 70, 40);
        lv_obj_align(back, LV_ALIGN_TOP_LEFT, 4, 4);
        lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *bl = lv_label_create(back);
        lv_label_set_text(bl, "BACK");
        lv_obj_center(bl);
    }
    lv_obj_t *home = lv_button_create(scr);
    ui_square(home);
    lv_obj_set_size(home, 70, 40);
    lv_obj_align(home, LV_ALIGN_TOP_RIGHT, -4, 4);
    lv_obj_add_event_cb(home, on_home, LV_EVENT_CLICKED, NULL);
    lv_obj_t *hl = lv_label_create(home);
    lv_label_set_text(hl, "HOME");
    lv_obj_center(hl);

    lv_obj_t *t = lv_label_create(scr);
    lv_label_set_long_mode(t, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(t, 320);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);
    lv_label_set_text(t, title);
}

/* ---- toast ---- */
static lv_obj_t   *s_toast;
static lv_timer_t *s_toast_timer;

static void toast_deleted(lv_event_t *e) { (void)e; s_toast = NULL; }

static void toast_expire(lv_timer_t *tm) {
    (void)tm;
    s_toast_timer = NULL;      // repeat-count-1 timers self-delete after the cb
    if (s_toast) lv_obj_delete(s_toast);
}

void toast_show(const char *msg) {
    if (s_toast) lv_obj_delete(s_toast);
    if (s_toast_timer) { lv_timer_delete(s_toast_timer); s_toast_timer = NULL; }
    s_toast = lv_label_create(lv_layer_top());
    lv_obj_add_event_cb(s_toast, toast_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_black(), 0);
    lv_obj_set_style_text_color(s_toast, lv_color_white(), 0);
    lv_obj_set_style_pad_all(s_toast, 8, 0);
    lv_label_set_text(s_toast, msg);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -8);
    s_toast_timer = lv_timer_create(toast_expire, 1500, NULL);
    if (s_toast_timer) lv_timer_set_repeat_count(s_toast_timer, 1);
}

/* ---- modal ---- */
static uint32_t s_modal_count;

static void modal_deleted(lv_event_t *e) {
    (void)e;
    if (s_modal_count) s_modal_count--;
}

lv_obj_t *ui_modal_open(int32_t w, int32_t h) {
    lv_obj_t *back = lv_obj_create(lv_screen_active());
    ui_square(back);
    lv_obj_set_size(back, 480, 320);
    lv_obj_set_pos(back, 0, 0);
    lv_obj_set_style_border_width(back, 0, 0);
    lv_obj_set_style_bg_color(back, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_60, 0);
    lv_obj_remove_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(back, modal_deleted, LV_EVENT_DELETE, NULL);
    s_modal_count++;

    lv_obj_t *panel = lv_obj_create(back);
    ui_square(panel);
    lv_obj_set_size(panel, w, h);
    lv_obj_center(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    return panel;
}

void ui_modal_close(lv_obj_t *panel) { lv_obj_delete(lv_obj_get_parent(panel)); }
bool ui_modal_active(void)           { return s_modal_count > 0; }
