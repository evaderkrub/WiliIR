// src/main.c — WiliIR: boots board + LVGL, runs the nav shell (home/browser).
// Live-decode loop + loopback self-test double as the DB browser's own
// end-to-end verifier (Task 7).
#include "fw2.h"
#include "platform/diag.h"
#include "platform/psram_layout.h"
#include "ui/lvgl_port.h"
#include "ir/ir_capture.h"
#include "ir/ir_decode.h"
#include "ir/ir_tx.h"
#include "ir/ir_encode.h"
#include "usb/usb_store.h"
#include "app/settings.h"
#include "app/ir_sender.h"
#include "ui/nav.h"
#include "ui/screen_home.h"
#include "ui/screen_browser.h"
#include "ui/screen_learn.h"
#include "ui/screen_remote.h"
#include "ui/screen_settings.h"
#include "app/led_flash.h"
#include "lvgl.h"
#include "pico/stdlib.h"

// One encode -> TX -> capture -> decode round-trip per protocol, at boot.
// The on-board TSOP sees the on-board TX LED; a saturating receiver this
// close may stretch marks — decoder tolerance (30%+60us) absorbs it.
/* The transmitter/capture round-trip is a bench diagnostic, not application
 * startup.  A failed protocol transfer can block before the UI loop ever
 * services touch or AgentIO. */
#define IR_SELFTEST 0
#if IR_SELFTEST
static void ir_selftest(void) {
    static const ir_message_t cases[] = {
        {IR_PROTO_NEC,       0x04,   0x08,  false},
        {IR_PROTO_NECEXT,    0xBEEF, 0x1234, false},
        {IR_PROTO_SAMSUNG32, 0x07,   0x02,  false},
        {IR_PROTO_SIRC,      0x01,   0x15,  false},
        {IR_PROTO_SIRC15,    0x97,   0x15,  false},
        {IR_PROTO_SIRC20,    0x1A37, 0x15,  false},
        {IR_PROTO_RCA,       0x0A,   0x55,  false},
        {IR_PROTO_RC5,       0x05,   0x35,  false},
        {IR_PROTO_RC6,       0x07,   0x0D,  false},
        {IR_PROTO_KASEIKYO,  0x2002, 0x30D, false},
    };
    uint32_t durs[IR_MAX_TIMINGS];
    ir_frame_t frame;
    ir_message_t got;
    unsigned pass = 0, total = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        total++;
        uint32_t n = ir_encode(&cases[i], durs, IR_MAX_TIMINGS);
        if (!n) { DIAG("selftest %s: ENCODE FAIL\n", ir_protocol_name(cases[i].protocol)); continue; }
        ir_capture_start();                       // fresh builder per case
        sleep_ms(5);
        ir_tx_send(durs, n, 38000);
        // Wait for the captured frame (frame gap fires ~IR_GAP_US after TX ends).
        bool got_frame = false;
        absolute_time_t deadline = make_timeout_time_ms(500);
        while (!time_reached(deadline)) {
            fw2_app_recovery_task();
            if (ir_capture_poll(&frame)) { got_frame = true; break; }
            sleep_ms(1);
        }
        ir_capture_stop();
        if (!got_frame) { DIAG("selftest %s: NO FRAME\n", ir_protocol_name(cases[i].protocol)); continue; }
        if (!ir_decode(frame.durs, frame.count, &got)) {
            DIAG("selftest %s: NO DECODE (%lu edges, first %lu,%lu,%lu)\n",
                 ir_protocol_name(cases[i].protocol), (unsigned long)frame.count,
                 (unsigned long)frame.durs[0], (unsigned long)frame.durs[1],
                 (unsigned long)frame.durs[2]);
            continue;
        }
        bool ok = got.protocol == cases[i].protocol &&
                  got.address == cases[i].address &&
                  got.command == cases[i].command;
        DIAG("selftest %s: %s (got %s A:0x%lX C:0x%lX)\n",
             ir_protocol_name(cases[i].protocol), ok ? "PASS" : "FAIL",
             ir_protocol_name(got.protocol),
             (unsigned long)got.address, (unsigned long)got.command);
        if (ok) pass++;
    }
    DIAG("selftest: %u/%u protocols round-tripped\n", pass, total);
}
#endif

int main(void) {
    board_init();
    fw2_app_recovery_init();
    size_t psram_bytes = psram_init();
    if (!psram_layout_available()) {
        DIAG("psram: image overlaps fixed work region\n");
        while (true) {
            fw2_app_recovery_task();
            sleep_ms(10);
        }
    }
    DIAG("psram: %u KiB, selftest %s\n", (unsigned)(psram_bytes / 1024u),
         (psram_bytes && psram_selftest(64u * 1024u)) ? "PASS" : "FAIL");
    st7796_init();
    agentio_init();
    // WiliIR is a retained LVGL UI.  On PAGE release it must repaint its
    // object tree, not restore the BSP's raw LCD snapshot.
    fw2_app_about_use_lcd_restore(lvgl_port_redraw);
    st7796_fill_screen(0x0000);
    lv_init();
    lvgl_port_init();
    screen_home_create();
    nav_set_current(SCREEN_HOME);
    board_backlight_set(1);
    DIAG("wiliir: hello up\n");

    settings_init();
    ir_capture_init();
    ir_tx_init(38000);
    usb_store_init();
    led_flash_init();
#if IR_SELFTEST
    ir_selftest();
#endif
    ir_capture_start();
    DIAG("wiliir: live IR decode running\n");

    ir_frame_t frame;
    ir_message_t all[4];
    bool cfg_tried = false;
    while (true) {
        fw2_app_recovery_task();
        agentio_task();
        lvgl_port_run();
        usb_store_task();
        ir_sender_poll();
        led_flash_poll();
        if (usb_store_mounted()) {
            if (!cfg_tried) { cfg_tried = true; settings_load(); }
        } else {
            cfg_tried = false;   // re-load (or fall back to RAM state) on remount
        }
        app_screen_t want;
        if (nav_take_request(&want) && want != nav_current()) {
            lv_obj_clean(lv_screen_active());
            switch (want) {
            case SCREEN_BROWSER: screen_browser_create(); break;
            case SCREEN_LEARN:   screen_learn_create();   break;
            case SCREEN_REMOTE:  screen_remote_create();  break;
            case SCREEN_SETTINGS: screen_settings_create(); break;
            default:             screen_home_create();    want = SCREEN_HOME; break;
            }
            nav_set_current(want);
        }
        if (nav_current() == SCREEN_BROWSER) screen_browser_poll();
        if (nav_current() == SCREEN_LEARN)   screen_learn_poll();
        if (nav_current() == SCREEN_REMOTE)  screen_remote_poll();
        if (ir_capture_poll(&frame)) {
            if (nav_current() == SCREEN_LEARN) screen_learn_on_frame(&frame);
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
