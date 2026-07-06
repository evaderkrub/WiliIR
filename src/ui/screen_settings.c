// src/ui/screen_settings.c — default TX carrier + repeat count. Values apply
// immediately (RAM) and persist to 0:/wiliir.cfg while a drive is mounted.
// TX duty is shown as fixed 33% — it's baked into the ir_tx PIO program
// (deliberate deviation from spec section 7; the .ir parser ignores
// duty_cycle: for the same reason).
#include "ui/screen_settings.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "app/settings.h"
#include "usb/usb_store.h"
#include "lvgl.h"

static void on_back(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

static void persist(void) {
    if (!usb_store_mounted()) {
        toast_show("Applied (RAM only - no drive)");
        return;
    }
    toast_show(settings_save() ? "Saved to 0:/wiliir.cfg" : "Save failed");
}

static void on_carrier(lv_event_t *e) {
    static const uint32_t hz[] = {36000, 38000, 40000, 56000};
    lv_obj_t *dd = lv_event_get_target(e);
    uint32_t i = lv_dropdown_get_selected(dd);
    if (i < 4 && settings_set_carrier(hz[i])) persist();
}

static void on_repeat(lv_event_t *e) {
    lv_obj_t *dd = lv_event_get_target(e);
    if (settings_set_repeat((uint8_t)(lv_dropdown_get_selected(dd) + 1)))
        persist();
}

static lv_obj_t *row(lv_obj_t *scr, int y, const char *txt) {
    lv_obj_t *l = lv_label_create(scr);
    lv_label_set_text(l, txt);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 20, y + 12);
    return l;
}

static lv_obj_t *dropdown(lv_obj_t *scr, int y, const char *opts,
                          uint32_t selected, lv_event_cb_t cb) {
    lv_obj_t *dd = lv_dropdown_create(scr);
    ui_square(dd);
    ui_square(lv_dropdown_get_list(dd));   // the open list is its own object
    lv_dropdown_set_options(dd, opts);
    lv_dropdown_set_selected(dd, selected);
    lv_obj_set_width(dd, 150);
    lv_obj_align(dd, LV_ALIGN_TOP_RIGHT, -20, y);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return dd;
}

void screen_settings_create(void) {
    lv_obj_t *scr = lv_screen_active();
    ui_header(scr, "Settings", on_back);

    row(scr, 60, "Default TX carrier");
    uint32_t sel;
    switch (settings_carrier_hz()) {
    case 36000: sel = 0; break;
    case 38000: sel = 1; break;
    case 40000: sel = 2; break;
    default:    sel = 3; break;
    }
    dropdown(scr, 60, "36 kHz\n38 kHz\n40 kHz\n56 kHz", sel, on_carrier);

    row(scr, 120, "Repeat count");
    dropdown(scr, 120, "1\n2\n3\n4\n5", settings_repeat() - 1u, on_repeat);

    row(scr, 180, "TX duty cycle");
    lv_obj_t *duty = lv_label_create(scr);
    lv_label_set_text(duty, "33% (fixed by the PIO carrier)");
    lv_obj_align(duty, LV_ALIGN_TOP_RIGHT, -20, 192);

    lv_obj_t *note = lv_label_create(scr);
    lv_label_set_text(note,
        "Persists to 0:/wiliir.cfg while a drive is mounted");
    lv_obj_align(note, LV_ALIGN_BOTTOM_MID, 0, -12);
}
