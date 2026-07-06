// src/app/ir_sender.c
#include "app/ir_sender.h"
#include "app/settings.h"
#include "ir_resolve.h"
#include "ir/ir_tx.h"
#include "pico/stdlib.h"

// ir_tx_busy() drops while the final word still plays (see ir_tx.h); wait a
// settle gap after it clears before arming the next repeat frame.
#define IR_SENDER_GAP_MS 40u

static uint32_t s_durs[IR_MAX_TIMINGS];
static uint32_t s_count, s_carrier;
static uint8_t  s_remaining;               // repeat frames still owed
static absolute_time_t s_next;

bool ir_sender_busy(void) { return s_remaining > 0 || ir_tx_busy(); }

bool ir_sender_send(const ir_file_entry_t *e) {
    if (ir_sender_busy()) return false;
    s_count = ir_resolve(e, settings_carrier_hz(), s_durs, IR_MAX_TIMINGS, &s_carrier);
    if (!s_count) return false;
    if (!ir_tx_send(s_durs, s_count, s_carrier)) { s_count = 0; return false; }
    s_remaining = (uint8_t)(settings_repeat() - 1);
    s_next = make_timeout_time_ms(IR_SENDER_GAP_MS);
    return true;
}

void ir_sender_poll(void) {
    if (!s_remaining) return;
    if (ir_tx_busy()) { s_next = make_timeout_time_ms(IR_SENDER_GAP_MS); return; }
    if (!time_reached(s_next)) return;
    if (ir_tx_send(s_durs, s_count, s_carrier)) s_remaining--;
}
