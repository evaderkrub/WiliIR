// src/app/assign.h — pending assign-to-remote target. Set by the Remote
// screen's ADD/REASSIGN, consumed by the DB browser's long-press.
#ifndef APP_ASSIGN_H
#define APP_ASSIGN_H
#include "ir_file.h"

typedef enum { ASSIGN_NONE = 0, ASSIGN_APPEND, ASSIGN_REPLACE } assign_mode_t;

void assign_set(assign_mode_t mode, const char *remote_path, uint32_t index);
assign_mode_t assign_mode(void);
void assign_clear(void);
// Complete the pending assignment with e; clears the target on success.
bool assign_commit_entry(const ir_file_entry_t *e);
#endif
