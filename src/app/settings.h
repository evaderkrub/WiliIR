// src/app/settings.h – app-wide TX preferences: default carrier + repeat.
// Pure state + text round-trip (settings.c, host-testable); FatFs load/save
// under /appdata/wiliir (settings_store.c). TX duty is fixed at 33% by the ir_tx
// PIO program – deliberately not a setting (the .ir parser ignores
// duty_cycle: for the same reason).
#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H
#include <stdint.h>
#include <stdbool.h>

#define WILIIR_DATA_DIR     "0:/appdata/wiliir"
#define SETTINGS_PATH       WILIIR_DATA_DIR "/wiliir.cfg"
#define SETTINGS_REPEAT_MAX 5u

void     settings_init(void);                 // defaults: 38000 Hz, repeat 1
uint32_t settings_carrier_hz(void);
uint8_t  settings_repeat(void);
bool     settings_set_carrier(uint32_t hz);   // 36000/38000/40000/56000 only
bool     settings_set_repeat(uint8_t n);      // 1..SETTINGS_REPEAT_MAX

// Pure text form, one "key: value" per line.
uint32_t settings_format(char *buf, uint32_t max);  // bytes written, 0 = too small
bool     settings_parse_line(const char *line);     // applies valid keys only

// FatFs-backed (settings_store.c): false when unmounted or on IO error.
bool settings_load(void);
bool settings_save(void);
#endif
