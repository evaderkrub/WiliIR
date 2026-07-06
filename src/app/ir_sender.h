// src/app/ir_sender.h – polled TX front-end: sends a .ir entry at the
// settings carrier and repeats it settings_repeat() times without blocking
// the main loop (the capture ring must keep draining during long sends).
#ifndef IR_SENDER_H
#define IR_SENDER_H
#include "ir_file.h"

bool ir_sender_send(const ir_file_entry_t *e); // false: busy/unresolvable/TX reject
void ir_sender_poll(void);                     // call once per main-loop pass
bool ir_sender_busy(void);                     // frame in flight or repeats pending
#endif
