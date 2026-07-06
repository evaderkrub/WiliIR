// src/db/ir_file_write.h — append entries to a .ir file (FatFs-backed).
#ifndef IR_FILE_WRITE_H
#define IR_FILE_WRITE_H
#include "ir_file.h"
// Append one entry, creating the file (with the Flipper header) when absent
// or empty. False on IO error or an unrepresentable entry. The formatter
// emits a "#" separator line before each entry (parser treats it as a
// comment), so appended files stay Flipper-round-trippable.
bool ir_file_append(const char *path, const ir_file_entry_t *e);
#endif
