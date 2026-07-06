// src/remote/remote_model.c
#include "remote_model.h"
#include <string.h>

// Sized for the true worst case, not a realistic one: the parser accepts any
// strtoul value for a raw timing (uint32_t; ir_frame only bounds the frame-
// opening mark) and IR_MAX_TIMINGS is 512, so a legal entry can format up to
// entry header (~94 B: "#\nname: "+31-char name+"\ntype: raw\nfrequency: "+
// up to 6 digits, frequency is parser-clamped to IR_FILE_FREQ_MIN..MAX+
// "\nduty_cycle: 0.330000\ndata:") + 512 x " NNNNNNNNNN" (10-digit uint32_t,
// 11 B each) + trailing "\n" + NUL ~= 94 + 5632 + 2 = 5728 B. 6144 rounds
// that up with headroom. ir_file_format_entry bounds-checks with snprintf
// and returns 0 rather than overflowing even if this were somehow exceeded,
// so the failure mode would be a graceful "Rename/Reassign failed" toast,
// never a crash (matches ir_file.h's "community DB content must not crash
// us" contract). Static (main stack is 2 KB), not reentrant. s_buf serves
// both the incoming line and the outgoing formatted entry: by the time a
// line is parsed into s_entry, its raw text is no longer needed, so the
// read and format phases never need to be live at once — one buffer
// instead of two (Task 9 wiring RENAME/DELETE/REASSIGN first pulls this
// translation unit's statics into a real firmware build; trimming this
// buffer keeps it inside the RP2350 SRAM budget).
static char s_buf[6144];
static ir_file_parser_t s_parser;
static ir_file_entry_t  s_entry;

static bool emit(const ir_file_entry_t *e, remote_puts_fn puts_fn, void *pctx) {
    uint32_t n = ir_file_format_entry(e, s_buf, sizeof s_buf);
    return n && puts_fn(s_buf, pctx);
}

int remote_rewrite(remote_gets_fn gets_fn, void *gctx,
                   remote_puts_fn puts_fn, void *pctx,
                   remote_op_t op, uint32_t index, const char *newname,
                   const ir_file_entry_t *repl) {
    ir_file_parser_init(&s_parser);
    if (!ir_file_format_header(s_buf, sizeof s_buf) || !puts_fn(s_buf, pctx))
        return -1;
    int written = 0;
    uint32_t idx = 0;
    bool more = true;
    while (more) {
        bool have;
        if (gets_fn(s_buf, sizeof s_buf, gctx)) {
            have = ir_file_parser_line(&s_parser, s_buf, &s_entry);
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
            } else {                       // REMOTE_OP_REPLACE: repl's code
                                            // under the original entry's name
                char savedname[IR_FILE_MAX_NAME];
                memcpy(savedname, s_entry.name, IR_FILE_MAX_NAME);
                s_entry = *repl;
                memcpy(s_entry.name, savedname, IR_FILE_MAX_NAME);
            }
        }
        idx++;
        if (!e) continue;
        if (!emit(e, puts_fn, pctx)) return -1;
        written++;
    }
    return written;
}
