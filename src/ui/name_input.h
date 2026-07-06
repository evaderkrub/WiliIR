// src/ui/name_input.h — modal one-line text entry (textarea + lv_keyboard).
#ifndef NAME_INPUT_H
#define NAME_INPUT_H
#include <stdint.h>
typedef void (*name_input_cb)(const char *name, void *user); // NULL = cancelled
void name_input_open(const char *title, uint32_t max_len,
                     name_input_cb cb, void *user);
#endif
