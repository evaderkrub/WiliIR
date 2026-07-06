// src/ui/remote_picker.c
#include "remote_picker.h"
#include "ui_common.h"
#include "name_input.h"
#include "remote/remote_store.h"
#include "lvgl.h"

static lv_obj_t        *s_panel;
static remote_picker_cb s_cb;
static void            *s_user;
static remote_list_t    s_remotes;
static char             s_path[64];

static void finish(const char *path) {
    remote_picker_cb cb = s_cb;
    void *user = s_user;
    s_cb = 0;
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    if (cb) cb(path, user);
}

static void on_cancel(lv_event_t *e) { (void)e; finish(0); }

static void on_pick(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_remotes.count) return;
    remote_store_path(s_remotes.names[i], s_path, sizeof s_path);
    finish(s_path);
}

static void on_new_name(const char *name, void *user) {
    (void)user;
    if (!name) { finish(0); return; }
    if (remote_store_create(name, s_path, sizeof s_path)) {
        finish(s_path);
    } else {
        toast_show("Create failed");
        finish(0);
    }
}

static void on_new(lv_event_t *e) {
    (void)e;
    // Swap modals: close the picker, let name_input finish the job.
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    name_input_open("New remote name", REMOTE_NAME_MAX, on_new_name, 0);
}

void remote_picker_open(remote_picker_cb cb, void *user) {
    s_cb = cb;
    s_user = user;
    if (!remote_store_list(&s_remotes)) s_remotes.count = 0;
    s_panel = ui_modal_open(320, 300);
    lv_obj_t *lbl = lv_label_create(s_panel);
    lv_label_set_text(lbl, "Assign to remote:");
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *list = lv_list_create(s_panel);
    ui_square(list);
    lv_obj_set_size(list, 290, 240);
    lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, 0);
    for (uint32_t i = 0; i < s_remotes.count; i++) {
        lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_FILE, s_remotes.names[i]);
        lv_obj_add_event_cb(b, on_pick, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }
    lv_obj_t *n = lv_list_add_button(list, LV_SYMBOL_PLUS, "NEW REMOTE");
    lv_obj_add_event_cb(n, on_new, LV_EVENT_CLICKED, NULL);
    lv_obj_t *c = lv_list_add_button(list, LV_SYMBOL_CLOSE, "Cancel");
    lv_obj_add_event_cb(c, on_cancel, LV_EVENT_CLICKED, NULL);
}
