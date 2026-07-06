// src/ui/ir_trace.c
#include "ir_trace.h"

static void hline(uint16_t *fb, uint32_t w, uint32_t y, uint32_t x0, uint32_t x1,
                  uint16_t c) {
    for (uint32_t x = x0; x < x1; x++) fb[y * w + x] = c;
}

static void vline(uint16_t *fb, uint32_t w, uint32_t x, uint32_t y0, uint32_t y1,
                  uint16_t c) {
    for (uint32_t y = y0; y <= y1; y++) fb[y * w + x] = c;
}

void ir_trace_render(const uint32_t *durs, uint32_t n,
                     uint16_t *fb, uint32_t w, uint32_t h,
                     uint16_t fg_be, uint16_t bg_be) {
    for (uint32_t i = 0; i < w * h; i++) fb[i] = bg_be;
    if (!w || h < 4) return;
    uint32_t y_hi = h / 4;             // mark rail (IR light on)
    uint32_t y_lo = (3 * h) / 4;       // space rail (idle)
    if (!n) { hline(fb, w, y_lo, 0, w, fg_be); return; }

    uint64_t total = 0;
    for (uint32_t i = 0; i < n; i++) total += durs[i];
    if (!total) total = 1;

    uint64_t cum = 0;
    uint32_t x = 0;
    for (uint32_t i = 0; i < n && x < w; i++) {
        cum += durs[i];
        uint32_t x1 = (uint32_t)((cum * w) / total);
        if (x1 <= x) x1 = x + 1;       // every segment stays visible
        if (x1 > w) x1 = w;
        hline(fb, w, (i & 1) ? y_lo : y_hi, x, x1, fg_be);
        if (i + 1 < n && x1 < w) vline(fb, w, x1, y_hi, y_lo, fg_be);
        x = x1;
    }
}
