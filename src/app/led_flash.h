// src/app/led_flash.h — one-pixel WS2812 activity blip, polled (no IRQs).
#ifndef LED_FLASH_H
#define LED_FLASH_H
#include <stdint.h>
void led_flash_init(void);                        // claims pio1 SM0
void led_flash(uint8_t r, uint8_t g, uint8_t b);  // pixel 0 for ~80 ms
void led_flash_poll(void);                        // clears after the blip
#endif
