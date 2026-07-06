// src/db/ir_file_send.h — transmit a .ir entry via the Plan 1 TX engine.
#ifndef IR_FILE_SEND_H
#define IR_FILE_SEND_H
#include "ir_file.h"
// Parsed entries: encode at 38 kHz. Raw entries: transmit their file-declared
// carrier (38 kHz when the file omitted it). False if TX is busy, the entry
// doesn't encode, or timings are empty.
bool ir_file_entry_send(const ir_file_entry_t *e);
#endif
