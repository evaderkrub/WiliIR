// src/main.c — WiliIR: boots board + LVGL, shows a hello label.
// Grows the live-decode loop (Task 7) and the loopback self-test (Task 9).
#include "platform/board.h"
#include "platform/diag.h"
#include "platform/psram.h"
#include "display/st7796.h"
#include "ui/lvgl_port.h"
#include "ir/ir_capture.h"
#include "ir/ir_decode.h"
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

    ir_capture_init();
    ir_capture_start();
    DIAG("wiliir: live IR decode running\n");

    ir_frame_t frame;
    ir_message_t all[4];
    while (true) {
        lvgl_port_run();
        if (ir_capture_poll(&frame)) {
            uint32_t k = ir_decode_all(frame.durs, frame.count, all, 4);
            DIAG("ir: frame %lu edges%s", (unsigned long)frame.count,
                 frame.overflow ? " (overflow)" : "");
            for (uint32_t i = 0; i < k; i++)
                DIAG(" | %s A:0x%lX C:0x%lX%s", ir_protocol_name(all[i].protocol),
                     (unsigned long)all[i].address, (unsigned long)all[i].command,
                     all[i].repeat ? " rpt" : "");
            if (!k) DIAG(" | RAW first=%lu,%lu,%lu",
                         (unsigned long)frame.durs[0], (unsigned long)frame.durs[1],
                         (unsigned long)frame.durs[2]);
            DIAG("\n");
        }
        sleep_ms(2);
    }
}
