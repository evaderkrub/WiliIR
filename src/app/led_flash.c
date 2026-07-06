// src/app/led_flash.c
#include "app/led_flash.h"
#include "leds/ws2812_driver.h"
#include "pico/stdlib.h"

// Board contract (CLAUDE.md / wilibsp): 16x WS2812 chain on pio1, GPIO21.
#define WS2812_GPIO 21u

static bool s_lit;
static absolute_time_t s_off_at;

void led_flash_init(void) {
    ws2812_init(pio1, 0, WS2812_GPIO);
    ws2812_set_brightness(32);
    ws2812_clear();
    ws2812_show();
}

void led_flash(uint8_t r, uint8_t g, uint8_t b) {
    ws2812_set_pixel(0, (rgb_t){r, g, b});
    ws2812_show();
    s_lit = true;
    s_off_at = make_timeout_time_ms(80);
}

void led_flash_poll(void) {
    if (!s_lit || !time_reached(s_off_at)) return;
    ws2812_clear();
    ws2812_show();
    s_lit = false;
}
