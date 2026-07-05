// src/ir/ir_encode.c — pure-logic protocol encoders (no Pico SDK).
#include "ir_encode.h"

// Bounds-checked append; *n set to UINT32_MAX poisons the frame on overflow.
static void emit(uint32_t *t, uint32_t *n, uint32_t max, uint32_t dur) {
    if (*n >= max) { *n = UINT32_MAX; return; }
    t[(*n)++] = dur;
}

static uint32_t enc_pd(uint32_t *t, uint32_t max, uint32_t hdr_mark, uint32_t hdr_space,
                       uint32_t mark, uint32_t space0, uint32_t space1,
                       uint64_t v, uint32_t n_bits, uint32_t stop_mark) {
    uint32_t n = 0;
    emit(t, &n, max, hdr_mark); emit(t, &n, max, hdr_space);
    for (uint32_t i = 0; i < n_bits && n != UINT32_MAX; i++) {
        emit(t, &n, max, mark);
        emit(t, &n, max, ((v >> i) & 1u) ? space1 : space0);
    }
    if (n != UINT32_MAX) emit(t, &n, max, stop_mark);
    return n == UINT32_MAX ? 0 : n;
}

static uint32_t enc_nec(const ir_message_t *m, uint32_t *t, uint32_t max) {
    if (m->repeat) {
        if (max < 3) return 0;
        t[0] = 9000; t[1] = 2250; t[2] = 560;
        return 3;
    }
    uint64_t v;
    if (m->protocol == IR_PROTO_NEC) {
        uint8_t a = (uint8_t)m->address, c = (uint8_t)m->command;
        v = a | ((uint64_t)(uint8_t)~a << 8) | ((uint64_t)c << 16) |
            ((uint64_t)(uint8_t)~c << 24);
    } else { // NECext
        v = (m->address & 0xFFFFu) | ((uint64_t)(m->command & 0xFFFFu) << 16);
    }
    return enc_pd(t, max, 9000, 4500, 560, 560, 1690, v, 32, 560);
}

uint32_t ir_encode(const ir_message_t *msg, uint32_t *t, uint32_t max) {
    switch (msg->protocol) {
    case IR_PROTO_NEC:
    case IR_PROTO_NECEXT:    return enc_nec(msg, t, max);
    default:                 return 0;   // remaining protocols land in Tasks 3-5
    }
}
