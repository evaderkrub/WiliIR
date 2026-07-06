// src/ui/screen_browser.c — thumb-drive .ir database browser.
// Directory mode lists folders + .ir files; button mode lists one file's
// entries. Tap = descend / transmit. BACK walks up (and finally home);
// unplugging the drive drops to an "Insert USB drive" banner.
#include "ui/screen_browser.h"
#include "ui/nav.h"
#include "db/db_index.h"
#include "db/ir_file_send.h"
#include "usb/usb_store.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define BROWSER_PATH_MAX 224
#define BROWSER_PAGE_ROWS 18u

static char s_path[BROWSER_PATH_MAX] = "0:/";
static char s_file[BROWSER_PATH_MAX + DB_NAME_MAX];
static bool s_buttons_mode;
static bool s_was_mounted;
static uint32_t s_page;
static db_listing_t s_list;       // ~13 KB static, single instance
static db_buttons_t s_btns;
static ir_file_entry_t s_entry;   // ~2.3 KB scratch for taps

static void rebuild(void);

static void on_home(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

// "0:/a/b" -> "0:/a"; stops at the "0:/" root.
static void path_up(char *path) {
    char *last = strrchr(path, '/');
    if (!last || last == path + 2) { path[3] = 0; return; }
    *last = 0;
}

static void on_back(lv_event_t *e) {
    (void)e;
    if (s_buttons_mode) s_buttons_mode = false;
    else if (strcmp(s_path, "0:/") != 0) path_up(s_path);
    else { nav_request(SCREEN_HOME); return; }
    s_page = 0;
    rebuild();
}

static void on_entry(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_list.count) return;
    const db_entry_t *en = &s_list.e[i];
    size_t len = strlen(s_path);
    bool slash = s_path[len - 1] == '/';
    if (en->is_dir) {
        if (len + !slash + strlen(en->name) + 1 > sizeof s_path) return;
        if (!slash) strcat(s_path, "/");
        strcat(s_path, en->name);
    } else {
        snprintf(s_file, sizeof s_file, "%s%s%s", s_path, slash ? "" : "/", en->name);
        s_buttons_mode = true;
    }
    s_page = 0;
    rebuild();
}

// Cycles the currently-shown page of rows; wraps back to page 0 past the
// last page. Row count comes from whichever listing is active.
static void on_more(lv_event_t *e) {
    (void)e;
    uint32_t count = s_buttons_mode ? s_btns.count : s_list.count;
    uint32_t pages = (count + BROWSER_PAGE_ROWS - 1) / BROWSER_PAGE_ROWS;
    if (pages == 0) pages = 1;
    s_page = (s_page + 1) % pages;
    rebuild();
}

static void on_button(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (!db_button_load(s_file, i, &s_entry)) {
        DIAG("browser: load entry %lu failed\n", (unsigned long)i);
        return;
    }
    bool ok = ir_file_entry_send(&s_entry);
    DIAG("browser: send [%s] %s\n", s_entry.name, ok ? "ok" : "busy/fail");
}

static void header(lv_obj_t *scr, const char *title) {
    lv_obj_t *back = lv_button_create(scr);
    lv_obj_set_size(back, 70, 40);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 4, 4);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, "BACK");
    lv_obj_center(bl);

    lv_obj_t *home = lv_button_create(scr);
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

static void rebuild(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    if (!usb_store_mounted()) {
        header(scr, "DB Browser");
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Insert USB drive");
        lv_obj_center(l);
        return;
    }
    lv_obj_t *list = lv_list_create(scr);
    // Rounded-corner child clipping forces LVGL to composite through an
    // intermediate draw layer (~11 KB per slice) the 32 KB pool can't spare.
    // Square corners render direct-to-buffer with zero extra memory.
    lv_obj_set_style_radius(list, 0, 0);
    lv_obj_set_style_clip_corner(list, false, 0);
    lv_obj_set_size(list, 470, 260);
    lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, -4);
    if (s_buttons_mode) {
        header(scr, s_file);
        if (!db_buttons_list(s_file, &s_btns)) {
            lv_list_add_text(list, "read error");
            return;
        }
        uint32_t count = s_btns.count;
        uint32_t pages = count ? (count + BROWSER_PAGE_ROWS - 1) / BROWSER_PAGE_ROWS : 1;
        if (s_page >= pages) s_page = 0;
        uint32_t start = s_page * BROWSER_PAGE_ROWS;
        uint32_t end = start + BROWSER_PAGE_ROWS;
        if (end > count) end = count;
        for (uint32_t i = start; i < end; i++) {
            lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_PLAY, s_btns.names[i]);
            lv_obj_add_event_cb(b, on_button, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
        if (count > BROWSER_PAGE_ROWS) {
            char buf[32];
            snprintf(buf, sizeof buf, "MORE  (page %lu/%lu)",
                (unsigned long)(s_page + 1), (unsigned long)pages);
            lv_obj_t *m = lv_list_add_button(list, LV_SYMBOL_RIGHT, buf);
            lv_obj_add_event_cb(m, on_more, LV_EVENT_CLICKED, NULL);
        }
        if (s_page + 1 == pages) {
            if (s_btns.skipped) lv_list_add_text(list, "(unsupported entries hidden)");
            if (s_btns.dropped) lv_list_add_text(list, "(list truncated)");
        }
    } else {
        header(scr, s_path);
        if (!db_index_list(s_path, &s_list)) {
            lv_list_add_text(list, "read error");
            return;
        }
        uint32_t count = s_list.count;
        uint32_t pages = count ? (count + BROWSER_PAGE_ROWS - 1) / BROWSER_PAGE_ROWS : 1;
        if (s_page >= pages) s_page = 0;
        uint32_t start = s_page * BROWSER_PAGE_ROWS;
        uint32_t end = start + BROWSER_PAGE_ROWS;
        if (end > count) end = count;
        for (uint32_t i = start; i < end; i++) {
            lv_obj_t *b = lv_list_add_button(list,
                s_list.e[i].is_dir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE,
                s_list.e[i].name);
            lv_obj_add_event_cb(b, on_entry, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
        if (count > BROWSER_PAGE_ROWS) {
            char buf[32];
            snprintf(buf, sizeof buf, "MORE  (page %lu/%lu)",
                (unsigned long)(s_page + 1), (unsigned long)pages);
            lv_obj_t *m = lv_list_add_button(list, LV_SYMBOL_RIGHT, buf);
            lv_obj_add_event_cb(m, on_more, LV_EVENT_CLICKED, NULL);
        }
        if (s_page + 1 == pages) {
            if (s_list.dropped) lv_list_add_text(list, "(listing truncated)");
        }
    }
}

void screen_browser_create(void) {
    s_was_mounted = usb_store_mounted();
    rebuild();
}

void screen_browser_poll(void) {
    bool m = usb_store_mounted();
    if (m == s_was_mounted) return;
    s_was_mounted = m;
    if (!m) {
        s_buttons_mode = false;
        s_page = 0;
        strcpy(s_path, "0:/");
    }
    rebuild();
}
