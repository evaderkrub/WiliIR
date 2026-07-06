// src/ui/screen_learn.h — live capture: decode label, signal trace, replay.
#ifndef SCREEN_LEARN_H
#define SCREEN_LEARN_H
#include "ir_frame.h"
void screen_learn_create(void);
void screen_learn_poll(void);                     // trace blit + mount edges
void screen_learn_on_frame(const ir_frame_t *f);  // called from the main loop
#endif
