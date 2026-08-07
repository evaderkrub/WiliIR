// src/ui/screen_learn.c — Learn: live decode + logic trace + replay.
// The trace framebuffer lives in PSRAM (PSRAM_LEARN_TRACE_OFF, the first
// 128 KB of the map — the boot selftest scribbles the first 64 KB before
// the UI exists) and is blitted straight to the panel with st7796_blit_rect.
// See platform/psram_layout.h for the full PSRAM carve-out map. See the
// plan's "trace-blit strategy" note for why the DRAW_POST_END hook and the
// two poll guards exist.
#include "ui/screen_learn.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "ui/name_input.h"
#include "ui/remote_picker.h"
#include "remote/remote_store.h"
#include "ir_trace.h"
#include "ir/ir_decode.h"
#include "ir/ir_capture.h"
#include "app/ir_sender.h"
#include "app/led_flash.h"
#include "app/settings.h"
#include "usb/usb_store.h"
#include "ir_file_write.h"
#include "db/db_index.h"
#include "ff.h"
#include "display/st7796.h"
#include "platform/psram.h"
#include "platform/psram_layout.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define TRACE_X 10
#define TRACE_Y 116
#define TRACE_W 460
#define TRACE_H 80
// Wire-order (byte-swapped) RGB565: green 0x07E0 -> 0xE007 on the SPI bus.
#define TRACE_FG 0xE007u
#define TRACE_BG 0x0000u

static uint16_t *const s_fb = (uint16_t *)(WILIIR_PSRAM_WORK_BASE + PSRAM_LEARN_TRACE_OFF);   // TRACE_W*TRACE_H px

static ir_frame_t   s_frame;      // last capture (static: 2 KB)
static ir_message_t s_msgs[4];
static uint32_t     s_nmsgs;
static bool         s_have;       // something has been captured
static bool         s_dirty;      // s_fb needs a (re)blit
static bool         s_saw_mounted;

static lv_obj_t *s_lbl_main;
static lv_obj_t *s_lbl_info;
static lv_obj_t *s_btn_tx;
static lv_obj_t *s_btn_save;
static lv_obj_t *s_btn_assign;

static void on_back(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

static void on_draw_done(lv_event_t *e) { (void)e; s_dirty = true; }

static void buttons_update(void) {
    if (!s_btn_tx) return;
    if (s_have) lv_obj_remove_state(s_btn_tx, LV_STATE_DISABLED);
    else        lv_obj_add_state(s_btn_tx, LV_STATE_DISABLED);
    if (!s_btn_save) return;
    if (s_have && usb_store_mounted()) lv_obj_remove_state(s_btn_save, LV_STATE_DISABLED);
    else                               lv_obj_add_state(s_btn_save, LV_STATE_DISABLED);
    if (!s_btn_assign) return;
    if (s_have && usb_store_mounted()) lv_obj_remove_state(s_btn_assign, LV_STATE_DISABLED);
    else                               lv_obj_add_state(s_btn_assign, LV_STATE_DISABLED);
}

static void labels_update(void) {
    char buf[96];
    if (!s_have) {
        lv_label_set_text(s_lbl_main, "Point a remote at the receiver");
        lv_label_set_text(s_lbl_info, "");
        return;
    }
    if (s_nmsgs) {
        int off = snprintf(buf, sizeof buf, "%s A:0x%lX C:0x%lX%s",
                           ir_protocol_name(s_msgs[0].protocol),
                           (unsigned long)s_msgs[0].address,
                           (unsigned long)s_msgs[0].command,
                           s_msgs[0].repeat ? " rpt" : "");
        if (s_nmsgs > 1 && off > 0 && (size_t)off < sizeof buf)
            snprintf(buf + off, sizeof buf - off, "  (+%lu more)",
                     (unsigned long)(s_nmsgs - 1));
        lv_label_set_text(s_lbl_main, buf);
    } else {
        lv_label_set_text(s_lbl_main, "RAW (no protocol match)");
    }
    uint64_t total = 0;
    for (uint32_t i = 0; i < s_frame.count; i++) total += s_frame.durs[i];
    snprintf(buf, sizeof buf, "%lu edges  |  %lu.%lu ms  |  ovr %lu%s",
             (unsigned long)s_frame.count,
             (unsigned long)(total / 1000),
             (unsigned long)((total % 1000) / 100),
             (unsigned long)ir_capture_overruns(),
             s_frame.overflow ? "  |  OVERFLOW" : "");
    lv_label_set_text(s_lbl_info, buf);
}

void screen_learn_on_frame(const ir_frame_t *f) {
    s_frame = *f;
    s_nmsgs = ir_decode_all(s_frame.durs, s_frame.count, s_msgs, 4);
    s_have = true;
    led_flash(0, 64, 0);
    labels_update();
    buttons_update();
    ir_trace_render(s_frame.durs, s_frame.count, s_fb, TRACE_W, TRACE_H,
                    TRACE_FG, TRACE_BG);
    s_dirty = true;
    // Raw dump: golden-fixture source for the host tests (Task 12) — copy
    // these lines from the RTT log into tests/test_ir_golden.c.
    DIAG("learn: raw n=%lu\n", (unsigned long)s_frame.count);
    for (uint32_t i = 0; i < s_frame.count; i += 8) {
        DIAG("learn:");
        for (uint32_t j = i; j < i + 8 && j < s_frame.count; j++)
            DIAG(" %lu,", (unsigned long)s_frame.durs[j]);
        DIAG("\n");
    }
}

static void on_tx(lv_event_t *e) {
    (void)e;
    if (!s_have) return;
    // Replay exactly what we heard (frequency 0 -> settings carrier). The
    // receiver hears our own LED, so the replay re-captures itself — a free
    // loopback check, same as the boot selftest.
    static ir_file_entry_t entry;              // 2.3 KB: keep off the stack
    memset(&entry, 0, sizeof entry);
    entry.is_raw = true;
    strcpy(entry.name, "replay");
    entry.timing_count = s_frame.count;
    memcpy(entry.timings, s_frame.durs, s_frame.count * sizeof entry.timings[0]);
    bool ok = ir_sender_send(&entry);
    if (ok) led_flash(64, 0, 0);
    toast_show(ok ? "Replaying" : "TX busy");
}

// Bottom action row: Task 5 places TX (center); Task 6 adds SAVE (left),
// Task 8 adds ASSIGN (right).
static lv_obj_t *action_button(lv_obj_t *scr, lv_align_t align,
                               const char *txt, lv_event_cb_t cb) {
    lv_obj_t *b = lv_button_create(scr);
    ui_square(b);
    lv_obj_set_size(b, 140, 50);
    lv_obj_align(b, align, 0, -10);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_center(l);
    return b;
}

/* ---- SAVE / entry building ---- */
#define LEARNED_PATH WILIIR_DATA_DIR "/learned.ir"

// Build the entry to persist. pick = the decode to save, NULL = RAW.
static void build_entry(const ir_message_t *pick, ir_file_entry_t *out) {
    static db_buttons_t btns;                 // 2.1 KB scratch, off-stack
    memset(out, 0, sizeof *out);
    uint32_t seq = db_buttons_list(LEARNED_PATH, &btns) ? btns.count + 1 : 1;
    snprintf(out->name, sizeof out->name, "Learn_%02lu", (unsigned long)seq);
    if (pick) {
        out->is_raw = false;
        out->msg = *pick;
    } else {
        out->is_raw = true;
        out->frequency = settings_carrier_hz();   // TSOP: carrier is assumed
        out->timing_count = s_frame.count;
        memcpy(out->timings, s_frame.durs,
               s_frame.count * sizeof out->timings[0]);
    }
}

// Generic "which interpretation?" step: exactly one strict decode goes
// straight through; several open the pick-one dialog (spec section 8, with
// RAW always offered); none means RAW. Task 8's ASSIGN reuses this.
static void (*s_pick_done)(const ir_message_t *pick);
static lv_obj_t *s_chooser;

static void chooser_close(void) {
    if (s_chooser) { ui_modal_close(s_chooser); s_chooser = NULL; }
}

static void on_choose(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    chooser_close();
    if (s_pick_done) s_pick_done(i < s_nmsgs ? &s_msgs[i] : NULL);
}

static void on_choose_cancel(lv_event_t *e) { (void)e; chooser_close(); }

static void chooser_open(void) {
    s_chooser = ui_modal_open(300, 300);
    lv_obj_t *lbl = lv_label_create(s_chooser);
    lv_label_set_text(lbl, "Save as:");
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 0);
    for (uint32_t i = 0; i <= s_nmsgs; i++) {          // +1 trailing RAW row
        lv_obj_t *b = lv_button_create(s_chooser);
        ui_square(b);
        lv_obj_set_size(b, 220, 34);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 26 + (int)i * 40);
        lv_obj_add_event_cb(b, on_choose, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, i < s_nmsgs
                                 ? ir_protocol_name(s_msgs[i].protocol)
                                 : "RAW");
        lv_obj_center(l);
    }
    lv_obj_t *c = lv_button_create(s_chooser);
    ui_square(c);
    lv_obj_set_size(c, 220, 34);
    lv_obj_align(c, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(c, on_choose_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(c);
    lv_label_set_text(cl, "Cancel");
    lv_obj_center(cl);
}

static void entry_pick(void (*done)(const ir_message_t *)) {
    s_pick_done = done;
    if (s_nmsgs > 1) chooser_open();
    else done(s_nmsgs ? &s_msgs[0] : NULL);
}

static void save_commit(const ir_message_t *pick) {
    static ir_file_entry_t entry;
    build_entry(pick, &entry);
    FRESULT fr = f_mkdir("0:/appdata");
    bool ok = fr == FR_OK || fr == FR_EXIST;
    if (ok) {
        fr = f_mkdir(WILIIR_DATA_DIR);
        ok = fr == FR_OK || fr == FR_EXIST;
    }
    if (ok) ok = ir_file_append(LEARNED_PATH, &entry);
    char msg[64];
    snprintf(msg, sizeof msg, "%s  %s", ok ? "Saved" : "Save failed", entry.name);
    toast_show(msg);
    DIAG("learn: save [%s] %s\n", entry.name, ok ? "ok" : "FAIL");
}

static void on_save(lv_event_t *e) {
    (void)e;
    if (!s_have || !usb_store_mounted()) return;
    entry_pick(save_commit);
}

/* ---- ASSIGN: pick interpretation -> name the button -> pick a remote ---- */
static ir_file_entry_t s_assign_entry;         // pending across the modals

static void assign_picker_done(const char *path, void *user) {
    (void)user;
    if (!path) return;
    bool ok = remote_store_append(path, &s_assign_entry);
    toast_show(ok ? "Assigned" : "Assign failed");
    DIAG("learn: assign [%s] -> %s %s\n", s_assign_entry.name, path,
         ok ? "ok" : "FAIL");
}

static void assign_name_done(const char *name, void *user) {
    (void)user;
    if (!name) return;
    strncpy(s_assign_entry.name, name, IR_FILE_MAX_NAME - 1);
    s_assign_entry.name[IR_FILE_MAX_NAME - 1] = 0;
    remote_picker_open(assign_picker_done, 0);
}

static void assign_commit(const ir_message_t *pick) {
    build_entry(pick, &s_assign_entry);
    name_input_open("Button name", IR_FILE_MAX_NAME - 1, assign_name_done, 0);
}

static void on_assign(lv_event_t *e) {
    (void)e;
    if (!s_have || !usb_store_mounted()) return;
    entry_pick(assign_commit);
}

void screen_learn_create(void) {
    lv_obj_t *scr = lv_screen_active();
    // The screen object persists across nav switches — never stack the hook.
    lv_obj_remove_event_cb(scr, on_draw_done);
    lv_obj_add_event_cb(scr, on_draw_done, LV_EVENT_DRAW_POST_END, NULL);

    ui_header(scr, "Learn", on_back);
    s_lbl_main = lv_label_create(scr);
    lv_obj_set_style_text_font(s_lbl_main, &lv_font_montserrat_20, 0);
    lv_obj_set_width(s_lbl_main, 460);
    lv_label_set_long_mode(s_lbl_main, LV_LABEL_LONG_DOT);
    lv_obj_align(s_lbl_main, LV_ALIGN_TOP_MID, 0, 56);
    s_lbl_info = lv_label_create(scr);
    lv_obj_align(s_lbl_info, LV_ALIGN_TOP_MID, 0, 88);
    s_btn_tx = action_button(scr, LV_ALIGN_BOTTOM_MID, "TX", on_tx);
    s_btn_save = action_button(scr, LV_ALIGN_BOTTOM_LEFT, "SAVE", on_save);
    lv_obj_align(s_btn_save, LV_ALIGN_BOTTOM_LEFT, 10, -10);
    s_btn_assign = action_button(scr, LV_ALIGN_BOTTOM_RIGHT, "ASSIGN", on_assign);
    lv_obj_align(s_btn_assign, LV_ALIGN_BOTTOM_RIGHT, -10, -10);
    s_chooser = NULL;

    s_saw_mounted = usb_store_mounted();
    labels_update();
    buttons_update();
    ir_trace_render(s_have ? s_frame.durs : 0, s_have ? s_frame.count : 0,
                    s_fb, TRACE_W, TRACE_H, TRACE_FG, TRACE_BG);
    s_dirty = true;
}

void screen_learn_poll(void) {
    bool m = usb_store_mounted();
    if (m != s_saw_mounted) { s_saw_mounted = m; buttons_update(); }
    if (s_dirty && !ui_modal_active() && !st7796_flush_busy()) {
        st7796_blit_rect(TRACE_X, TRACE_Y, TRACE_X + TRACE_W - 1,
                         TRACE_Y + TRACE_H - 1, s_fb);
        s_dirty = false;
    }
}
