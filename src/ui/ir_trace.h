// src/ui/ir_trace.h - logic-analyzer style rendering of an IR frame into an
// RGB565 framebuffer (pure logic, host-testable; no LVGL, no SDK).
#ifndef IR_TRACE_H
#define IR_TRACE_H
#include <stdint.h>

// Draws durs[] (mark-first, alternating) scaled to the full width w.
// Marks (IR light on) draw on the HIGH rail (y = h/4), spaces on the LOW
// rail (y = 3h/4), with a vertical connector at each transition; every
// segment gets >= 1 px. fb is w*h pixels, row-major. Colors pass through
// untouched - hand in wire-order (byte-swapped) RGB565 and the buffer feeds
// st7796_blit_rect directly.
void ir_trace_render(const uint32_t *durs, uint32_t n,
                     uint16_t *fb, uint32_t w, uint32_t h,
                     uint16_t fg_be, uint16_t bg_be);
#endif
