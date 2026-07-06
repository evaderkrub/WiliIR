// src/db/db_index.h — thumb-drive .ir database access (FatFs-backed).
// Listing is on-demand per directory; button access re-parses the file
// (files are small; no cache, no allocation).
#ifndef DB_INDEX_H
#define DB_INDEX_H
#include "db_sort.h"
#include "ir_file.h"

#define DB_MAX_BUTTONS 64u

typedef struct {
    char names[DB_MAX_BUTTONS][IR_FILE_MAX_NAME];
    uint32_t count;
    uint32_t skipped;    // malformed/unsupported entries in the file
    uint32_t dropped;    // valid entries beyond DB_MAX_BUTTONS
} db_buttons_t;

// List directories + *.ir files at path (e.g. "0:/"), sorted dirs-first.
// False if the directory can't be opened (unmounted, bad path).
bool db_index_list(const char *path, db_listing_t *out);

// Names of all valid entries in one .ir file.
bool db_buttons_list(const char *path, db_buttons_t *out);

// Load the index'th valid entry (same ordering as db_buttons_list).
bool db_button_load(const char *path, uint32_t index, ir_file_entry_t *out);
#endif
