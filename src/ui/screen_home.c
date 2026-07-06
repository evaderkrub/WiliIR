// src/ui/screen_home.c — landing screen. LEARN and REMOTES ship in Plan 3;
// their tiles exist but are disabled so the layout doesn't shift later.
#include "ui/screen_home.h"
#include "ui/nav.h"
#include "lvgl.h"

static void go_browser(lv_event_t *e) { (void)e; nav_request(SCREEN_BROWSER); }

static lv_obj_t *tile(lv_obj_t *scr, int y, const char *txt,
                      lv_event_cb_t cb, bool enabled) {
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_size(b, 300, 70);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    if (!enabled) lv_obj_add_state(b, LV_STATE_DISABLED);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_center(l);
    return b;
}

void screen_home_create(void) {
    lv_obj_t *scr = lv_screen_active();
    tile(scr, 30,  "LEARN  (Plan 3)",   NULL,       false);
    tile(scr, 120, "BROWSE DB",         go_browser, true);
    tile(scr, 210, "REMOTES  (Plan 3)", NULL,       false);
}
