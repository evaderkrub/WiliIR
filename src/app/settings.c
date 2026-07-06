// src/app/settings.c – pure settings state + text round-trip (no FatFs here).
#include "app/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t s_carrier = 38000;
static uint8_t  s_repeat  = 1;

void     settings_init(void)       { s_carrier = 38000; s_repeat = 1; }
uint32_t settings_carrier_hz(void) { return s_carrier; }
uint8_t  settings_repeat(void)     { return s_repeat; }

bool settings_set_carrier(uint32_t hz) {
    if (hz != 36000 && hz != 38000 && hz != 40000 && hz != 56000) return false;
    s_carrier = hz;
    return true;
}

bool settings_set_repeat(uint8_t n) {
    if (n < 1 || n > SETTINGS_REPEAT_MAX) return false;
    s_repeat = n;
    return true;
}

uint32_t settings_format(char *buf, uint32_t max) {
    int n = snprintf(buf, max, "carrier: %lu\nrepeat: %u\n",
                     (unsigned long)s_carrier, (unsigned)s_repeat);
    return (n > 0 && (uint32_t)n < max) ? (uint32_t)n : 0;
}

bool settings_parse_line(const char *line) {
    if (!strncmp(line, "carrier:", 8))
        return settings_set_carrier((uint32_t)strtoul(line + 8, NULL, 10));
    if (!strncmp(line, "repeat:", 7))
        return settings_set_repeat((uint8_t)strtoul(line + 7, NULL, 10));
    return false;
}
