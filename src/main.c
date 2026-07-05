// src/main.c — WiliIR: boots board + LVGL, shows a hello label.
// Grows the live-decode loop (Task 7) and the loopback self-test (Task 9).
#include "platform/board.h"
#include "platform/diag.h"
#include "platform/psram.h"
#include "display/st7796.h"
#include "ui/lvgl_port.h"
#include "lvgl.h"
#include "pico/stdlib.h"

int main(void) {
    board_init();
    size_t psram_bytes = psram_init();
    DIAG("psram: %u KiB, selftest %s\n", (unsigned)(psram_bytes / 1024u),
         (psram_bytes && psram_selftest(64u * 1024u)) ? "PASS" : "FAIL");
    st7796_init();
    lv_init();
    lvgl_port_init();
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text(label, "WiliIR - hello");
    lv_obj_center(label);
    board_backlight_set(1);
    DIAG("wiliir: hello up\n");
    while (true) {
        lvgl_port_run();
        sleep_ms(2);
    }
}
