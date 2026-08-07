// src/db/db_index.c
#include "db_index.h"
#include "ff.h"
#include "platform/psram.h"
#include "platform/psram_layout.h"
#include <string.h>

// Raw .ir "data:" lines routinely run to thousands of characters — one line
// buffer for the whole module (single-threaded main loop). Parked in PSRAM
// (PSRAM_DB_LINE_OFF), not SRAM.
#define DB_LINE_BUF_LEN 8192u
static char *const s_line = (char *)(WILIIR_PSRAM_WORK_BASE + PSRAM_DB_LINE_OFF);
static ir_file_entry_t s_scratch;

bool db_index_list(const char *path, db_listing_t *out) {
    out->count = 0;
    out->dropped = 0;
    DIR dir;
    FILINFO fi;
    if (f_opendir(&dir, path) != FR_OK) return false;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fattrib & (AM_HID | AM_SYS)) continue;
        bool is_dir = (fi.fattrib & AM_DIR) != 0;
        if (!is_dir && !db_name_is_ir(fi.fname)) continue;
        if (strlen(fi.fname) >= DB_NAME_MAX || out->count >= DB_MAX_ENTRIES) {
            out->dropped++;
            continue;
        }
        db_entry_t *e = &out->e[out->count++];
        strcpy(e->name, fi.fname);
        e->is_dir = is_dir;
    }
    f_closedir(&dir);
    db_listing_sort(out);
    return true;
}

// Run the parser over a file, invoking cb for every valid entry (in file
// order). cb returns false to stop early. Returns false only on open failure.
typedef bool (*entry_cb_t)(const ir_file_entry_t *e, uint32_t idx, void *ctx);

static bool parse_file(const char *path, entry_cb_t cb, void *ctx, uint32_t *skipped) {
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return false;
    ir_file_parser_t p;
    ir_file_parser_init(&p);
    uint32_t idx = 0;
    bool go = true;
    while (go && f_gets(s_line, DB_LINE_BUF_LEN, &f)) {
        // f_gets keeps the trailing \n; the parser trims \r and the \n is
        // stripped here so key matching sees clean lines.
        size_t n = strlen(s_line);
        if (n && s_line[n-1] == '\n') s_line[n-1] = 0;
        if (ir_file_parser_line(&p, s_line, &s_scratch))
            go = cb(&s_scratch, idx++, ctx);
    }
    if (go && ir_file_parser_finish(&p, &s_scratch))
        cb(&s_scratch, idx++, ctx);
    if (skipped) *skipped = p.skipped;
    f_close(&f);
    return true;
}

static bool collect_name(const ir_file_entry_t *e, uint32_t idx, void *ctx) {
    db_buttons_t *out = ctx;
    if (idx >= DB_MAX_BUTTONS) { out->dropped++; return true; }
    strcpy(out->names[idx], e->name);
    out->count = idx + 1;
    return true;
}

bool db_buttons_list(const char *path, db_buttons_t *out) {
    memset(out, 0, sizeof *out);
    return parse_file(path, collect_name, out, &out->skipped);
}

typedef struct { uint32_t want; ir_file_entry_t *dst; bool found; } load_ctx_t;

static bool pick_entry(const ir_file_entry_t *e, uint32_t idx, void *ctx) {
    load_ctx_t *lc = ctx;
    if (idx != lc->want) return true;
    *lc->dst = *e;
    lc->found = true;
    return false;                        // stop parsing
}

bool db_button_load(const char *path, uint32_t index, ir_file_entry_t *out) {
    load_ctx_t lc = { index, out, false };
    if (!parse_file(path, pick_entry, &lc, NULL)) return false;
    return lc.found;
}
