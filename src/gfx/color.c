#include "color.h"

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t rgb565_be(uint8_t r, uint8_t g, uint8_t b) {
    uint16_t v = rgb565(r, g, b);
    return (uint16_t)((v >> 8) | ((uint32_t)v << 8));
}
