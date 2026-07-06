// src/app/assign.c
#include "app/assign.h"
#include "remote/remote_store.h"
#include <string.h>

static assign_mode_t s_mode;
static char          s_path[64];
static uint32_t      s_index;

void assign_set(assign_mode_t mode, const char *remote_path, uint32_t index) {
    s_mode = mode;
    s_index = index;
    strncpy(s_path, remote_path, sizeof s_path - 1);
    s_path[sizeof s_path - 1] = 0;
}

assign_mode_t assign_mode(void) { return s_mode; }
void assign_clear(void)         { s_mode = ASSIGN_NONE; }

bool assign_commit_entry(const ir_file_entry_t *e) {
    bool ok = false;
    if (s_mode == ASSIGN_APPEND)
        ok = remote_store_append(s_path, e);
    else if (s_mode == ASSIGN_REPLACE)
        ok = remote_store_modify(s_path, REMOTE_OP_REPLACE, s_index, 0, e);
    if (ok) s_mode = ASSIGN_NONE;
    return ok;
}
