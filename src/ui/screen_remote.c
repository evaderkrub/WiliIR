// src/ui/screen_remote.c — universal remotes. A remote is a plain .ir file
// in 0:/remotes; entry order = grid order (left-to-right, top-to-bottom,
// 12 per page) — no layout sidecar. Play mode taps transmit; EDIT mode
// taps open rename/reassign/delete; ADD and REASSIGN park a target in
// app/assign and ride the DB browser's long-press.
#include "ui/screen_remote.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "ui/name_input.h"
#include "app/ir_sender.h"
#include "app/assign.h"
#include "app/led_flash.h"
#include "remote/remote_store.h"
#include "db/db_index.h"
#include "usb/usb_store.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define GRID_COLS 4
#define GRID_ROWS 3
#define GRID_PAGE (GRID_COLS * GRID_ROWS)

static bool     s_grid_mode;      // false = remote list, true = button grid
static bool     s_edit;
static uint32_t s_page;
static char     s_rpath[64];
static char     s_rname[REMOTE_NAME_MAX + 8];
static remote_list_t    s_remotes;
static db_buttons_t     s_btns;    // 2.1 KB
static ir_file_entry_t  s_entry;   // 2.3 KB send scratch
static bool     s_was_mounted;
static uint32_t s_sel;             // grid index for the edit-action modal
static lv_obj_t *s_action;

static void rebuild(void);

static void on_back(lv_event_t *e) {
    (void)e;
    if (s_grid_mode) {
        s_grid_mode = false;
        s_edit = false;
        s_page = 0;
        rebuild();
    } else {
        nav_request(SCREEN_HOME);
    }
}

/* ---- list view ---- */
static void on_open(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_remotes.count) return;
    strcpy(s_rname, s_remotes.names[i]);
    remote_store_path(s_rname, s_rpath, sizeof s_rpath);
    s_grid_mode = true;
    s_edit = false;
    s_page = 0;
    rebuild();
}

static void on_new_name(const char *name, void *user) {
    (void)user;
    if (!name) return;
    if (remote_store_create(name, s_rpath, sizeof s_rpath)) {
        snprintf(s_rname, sizeof s_rname, "%s.ir", name);
        s_grid_mode = true;
        s_edit = true;                 // a fresh remote is empty: start in edit
        s_page = 0;
        rebuild();
    } else {
        toast_show("Create failed");
    }
}

static void on_new(lv_event_t *e) {
    (void)e;
    name_input_open("New remote name", REMOTE_NAME_MAX, on_new_name, 0);
}

/* ---- grid view ---- */
static void send_button(uint32_t idx) {
    if (!db_button_load(s_rpath, idx, &s_entry)) {
        toast_show("Read failed");
        return;
    }
    bool ok = ir_sender_send(&s_entry);
    if (ok) led_flash(64, 0, 0);
    char msg[48];
    snprintf(msg, sizeof msg, "%s  %s", ok ? "Sent" : "Send failed", s_entry.name);
    toast_show(msg);
    DIAG("remote: send [%s] %s\n", s_entry.name, ok ? "ok" : "busy/fail");
}

static void on_rename_name(const char *name, void *user) {
    (void)user;
    if (!name) return;
    bool ok = remote_store_modify(s_rpath, REMOTE_OP_RENAME, s_sel, name, 0);
    toast_show(ok ? "Renamed" : "Rename failed");
    rebuild();
}

static void action_close(void) {
    if (s_action) { ui_modal_close(s_action); s_action = NULL; }
}

static void on_action(lv_event_t *e) {
    const char *act = lv_event_get_user_data(e);
    action_close();
    if (!strcmp(act, "rename")) {
        name_input_open("Button name", IR_FILE_MAX_NAME - 1, on_rename_name, 0);
    } else if (!strcmp(act, "delete")) {
        bool ok = remote_store_modify(s_rpath, REMOTE_OP_DELETE, s_sel, 0, 0);
        toast_show(ok ? "Deleted" : "Delete failed");
        rebuild();
    } else if (!strcmp(act, "reassign")) {
        assign_set(ASSIGN_REPLACE, s_rpath, s_sel);
        toast_show("Long-press a code in Browse DB");
        nav_request(SCREEN_BROWSER);
    }
    // "cancel": modal already closed, nothing else
}

static void action_open(void) {
    static const struct { const char *label; const char *act; } rows[] = {
        {"RENAME", "rename"},
        {"REASSIGN", "reassign"},
        {"DELETE", "delete"},
        {"CANCEL", "cancel"},
    };
    s_action = ui_modal_open(240, 240);
    for (uint32_t i = 0; i < 4; i++) {
        lv_obj_t *b = lv_button_create(s_action);
        ui_square(b);
        lv_obj_set_size(b, 180, 40);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, (int)i * 52);
        lv_obj_add_event_cb(b, on_action, LV_EVENT_CLICKED, (void *)rows[i].act);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, rows[i].label);
        lv_obj_center(l);
    }
}

static void on_grid_btn(lv_event_t *e) {
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= s_btns.count) return;
    if (s_edit) {
        s_sel = idx;
        action_open();
    } else {
        send_button(idx);
    }
}

static void on_edit(lv_event_t *e) { (void)e; s_edit = !s_edit; rebuild(); }

static void on_add(lv_event_t *e) {
    (void)e;
    assign_set(ASSIGN_APPEND, s_rpath, 0);
    toast_show("Long-press a code in Browse DB");
    nav_request(SCREEN_BROWSER);
}

static void on_more(lv_event_t *e) {
    (void)e;
    uint32_t pages = s_btns.count ? (s_btns.count + GRID_PAGE - 1) / GRID_PAGE : 1;
    s_page = (s_page + 1) % pages;
    rebuild();
}

static void bar_button(lv_obj_t *scr, lv_align_t align, int x,
                       const char *txt, lv_event_cb_t cb) {
    lv_obj_t *b = lv_button_create(scr);
    ui_square(b);
    lv_obj_set_size(b, 148, 44);
    lv_obj_align(b, align, x, -6);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_center(l);
}

static void rebuild(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    s_action = NULL;
    if (!usb_store_mounted()) {
        ui_header(scr, "Remotes", on_back);
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Insert USB drive");
        lv_obj_center(l);
        return;
    }
    if (!s_grid_mode) {
        ui_header(scr, "Remotes", on_back);
        lv_obj_t *list = lv_list_create(scr);
        ui_square(list);
        lv_obj_set_size(list, 470, 260);
        lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, -4);
        if (!remote_store_list(&s_remotes)) s_remotes.count = 0;
        for (uint32_t i = 0; i < s_remotes.count; i++) {
            lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_FILE,
                                             s_remotes.names[i]);
            lv_obj_add_event_cb(b, on_open, LV_EVENT_CLICKED,
                                (void *)(uintptr_t)i);
        }
        lv_obj_t *n = lv_list_add_button(list, LV_SYMBOL_PLUS, "NEW REMOTE");
        lv_obj_add_event_cb(n, on_new, LV_EVENT_CLICKED, NULL);
        return;
    }
    ui_header(scr, s_rname, on_back);
    if (!db_buttons_list(s_rpath, &s_btns)) {
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Read error");
        lv_obj_center(l);
        return;
    }
    uint32_t pages = s_btns.count ? (s_btns.count + GRID_PAGE - 1) / GRID_PAGE : 1;
    if (s_page >= pages) s_page = 0;
    uint32_t start = s_page * GRID_PAGE;
    uint32_t end = start + GRID_PAGE;
    if (end > s_btns.count) end = s_btns.count;
    for (uint32_t i = start; i < end; i++) {
        uint32_t cell = i - start;
        lv_obj_t *b = lv_button_create(scr);
        ui_square(b);
        lv_obj_set_size(b, 112, 62);
        lv_obj_set_pos(b, 6 + (int)(cell % GRID_COLS) * 118,
                       50 + (int)(cell / GRID_COLS) * 70);
        lv_obj_add_event_cb(b, on_grid_btn, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        if (s_edit) {
            lv_obj_set_style_border_color(b,
                lv_palette_main(LV_PALETTE_ORANGE), 0);
            lv_obj_set_style_border_width(b, 2, 0);
        }
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_btns.names[i]);
        lv_obj_set_width(l, 104);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_center(l);
    }
    if (!s_btns.count) {
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, s_edit ? "Tap ADD, then long-press a code in Browse DB"
                                    : "Empty remote - tap EDIT, then ADD");
        lv_obj_align(l, LV_ALIGN_CENTER, 0, -20);
    }
    bar_button(scr, LV_ALIGN_BOTTOM_LEFT, 6, s_edit ? "DONE" : "EDIT", on_edit);
    if (s_edit) bar_button(scr, LV_ALIGN_BOTTOM_MID, 0, "ADD", on_add);
    if (pages > 1) {
        char buf[24];
        snprintf(buf, sizeof buf, "MORE %lu/%lu",
                 (unsigned long)(s_page + 1), (unsigned long)pages);
        bar_button(scr, LV_ALIGN_BOTTOM_RIGHT, -6, buf, on_more);
    }
}

void screen_remote_create(void) {
    s_was_mounted = usb_store_mounted();
    rebuild();      // returning from an assign round-trip lands back in the grid
}

void screen_remote_poll(void) {
    if (ui_modal_active()) return;   // never rebuild under a live modal
    bool m = usb_store_mounted();
    if (m == s_was_mounted) return;
    s_was_mounted = m;
    if (!m) {
        s_grid_mode = false;
        s_edit = false;
        s_page = 0;
    }
    rebuild();
}
