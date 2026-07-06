// src/db/ir_file_send.c
#include "ir_file_send.h"
#include "ir/ir_encode.h"
#include "ir/ir_tx.h"

bool ir_file_entry_send(const ir_file_entry_t *e) {
    if (e->is_raw)
        return e->timing_count > 0 &&
               ir_tx_send(e->timings, e->timing_count,
                          e->frequency ? e->frequency : 38000u);
    static uint32_t durs[IR_MAX_TIMINGS];
    uint32_t n = ir_encode(&e->msg, durs, IR_MAX_TIMINGS);
    return n > 0 && ir_tx_send(durs, n, 38000u);
}
