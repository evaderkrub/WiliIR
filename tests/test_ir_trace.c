#include "test_util.h"
#include "ir_trace.h"

#define W 100u
#define H 8u
static uint16_t fb[W * H];

static uint32_t count_px(uint16_t c) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < W * H; i++)
        if (fb[i] == c) n++;
    return n;
}

int main(void) {
    // Empty frame: one flat idle line on the space rail (y = 3*H/4 = 6).
    ir_trace_render(0, 0, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(count_px(0xFFFF) == W);
    ASSERT_TRUE(fb[6 * W + 0] == 0xFFFF && fb[6 * W + W - 1] == 0xFFFF);

    // 50/50 mark+space: first half on the mark rail (y = H/4 = 2), second
    // half on the space rail, one vertical connector at the midpoint.
    uint32_t d2[2] = {500, 500};
    ir_trace_render(d2, 2, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(fb[2 * W + 10] == 0xFFFF);   // mark rail lit, first half
    ASSERT_TRUE(fb[6 * W + 10] == 0x0000);
    ASSERT_TRUE(fb[6 * W + 80] == 0xFFFF);   // space rail lit, second half
    ASSERT_TRUE(fb[2 * W + 80] == 0x0000);
    ASSERT_TRUE(fb[4 * W + 50] == 0xFFFF);   // connector column between rails

    // A vanishingly short middle segment still gets >= 1 px.
    uint32_t d3[3] = {10000, 1, 10000};
    ir_trace_render(d3, 3, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(count_px(0xFFFF) >= W);      // both rails + connectors drawn

    TEST_RETURN();
}
