// src/remote/remote_model.c
#include "remote_model.h"
#include <string.h>

// A 512-timing raw data line is ~3.5 KB; our own writer's longest entry fits
// these with room to spare. Static (main stack is 2 KB), not reentrant.
static char s_line[8192];
static char s_fmt[8192];
static ir_file_parser_t s_parser;
static ir_file_entry_t  s_entry;
static ir_file_entry_t  s_repl;

static bool emit(const ir_file_entry_t *e, remote_puts_fn puts_fn, void *pctx) {
    uint32_t n = ir_file_format_entry(e, s_fmt, sizeof s_fmt);
    return n && puts_fn(s_fmt, pctx);
}

int remote_rewrite(remote_gets_fn gets_fn, void *gctx,
                   remote_puts_fn puts_fn, void *pctx,
                   remote_op_t op, uint32_t index, const char *newname,
                   const ir_file_entry_t *repl) {
    ir_file_parser_init(&s_parser);
    if (!ir_file_format_header(s_fmt, sizeof s_fmt) || !puts_fn(s_fmt, pctx))
        return -1;
    int written = 0;
    uint32_t idx = 0;
    bool more = true;
    while (more) {
        bool have;
        if (gets_fn(s_line, sizeof s_line, gctx)) {
            have = ir_file_parser_line(&s_parser, s_line, &s_entry);
        } else {
            have = ir_file_parser_finish(&s_parser, &s_entry);
            more = false;
        }
        if (!have) continue;
        const ir_file_entry_t *e = &s_entry;
        if (idx == index) {
            if (op == REMOTE_OP_DELETE) {
                e = 0;
            } else if (op == REMOTE_OP_RENAME) {
                strncpy(s_entry.name, newname, IR_FILE_MAX_NAME - 1);
                s_entry.name[IR_FILE_MAX_NAME - 1] = 0;
            } else {                       // REMOTE_OP_REPLACE
                s_repl = *repl;
                memcpy(s_repl.name, s_entry.name, IR_FILE_MAX_NAME);
                e = &s_repl;
            }
        }
        idx++;
        if (!e) continue;
        if (!emit(e, puts_fn, pctx)) return -1;
        written++;
    }
    return written;
}
