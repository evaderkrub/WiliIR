// src/ui/ui_common.h – shared screen chrome for all WiliIR screens.
#ifndef UI_COMMON_H
#define UI_COMMON_H
#include "lvgl.h"
#include <stdbool.h>

// 32 KB LVGL pool rule: rounded-corner child clipping forces ~11 KB draw
// layers (hardware session, commit 9740c65). Call on every list/container/
// panel this app creates.
void ui_square(lv_obj_t *obj);

// Standard header row: BACK (back_cb) top-left, HOME top-right, scrolling
// title between them. back_cb may be NULL to omit the BACK button.
void ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb);

// Transient status line, bottom-center of the top layer, auto-hides after
// 1.5 s. Lives on lv_layer_top() so it survives screen rebuilds.
void toast_show(const char *msg);

// Full-screen input-blocking modal on the ACTIVE SCREEN (so lv_obj_clean on
// a nav switch tears it down too). Returns the centered w×h content panel;
// close with ui_modal_close(panel). Modals may nest (picker → keyboard).
lv_obj_t *ui_modal_open(int32_t w, int32_t h);
void ui_modal_close(lv_obj_t *panel);
bool ui_modal_active(void);   // Learn's trace blit pauses while one is up
#endif
