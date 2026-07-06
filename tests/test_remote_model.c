#include "test_util.h"
#include "remote_model.h"
#include <stdio.h>
#include <string.h>

// fgets-shaped reader over an in-memory string.
typedef struct { const char *p; } reader_t;
static char *r_gets(char *buf, int n, void *ctx) {
    reader_t *r = ctx;
    if (!*r->p) return 0;
    int i = 0;
    while (*r->p && i < n - 1) {
        buf[i++] = *r->p;
        if (*r->p++ == '\n') break;
    }
    buf[i] = 0;
    return buf;
}

typedef struct { char buf[16384]; uint32_t len; bool fail; } writer_t;
static bool w_puts(const char *s, void *ctx) {
    writer_t *w = ctx;
    if (w->fail) return false;
    uint32_t n = (uint32_t)strlen(s);
    if (w->len + n >= sizeof w->buf) return false;
    memcpy(w->buf + w->len, s, n + 1);
    w->len += n;
    return true;
}

// Re-parse the writer's output into entry names for assertions.
static uint32_t names_of(const char *text, char names[][IR_FILE_MAX_NAME],
                         uint32_t max) {
    static ir_file_parser_t p;
    static ir_file_entry_t e;
    ir_file_parser_init(&p);
    reader_t r = {text};
    static char line[8192];   // must fit a maximal ~5.7 KB raw data line
    uint32_t n = 0;
    while (r_gets(line, sizeof line, &r))
        if (ir_file_parser_line(&p, line, &e) && n < max) strcpy(names[n++], e.name);
    if (ir_file_parser_finish(&p, &e) && n < max) strcpy(names[n++], e.name);
    return n;
}

static const char SRC3[] =
    "Filetype: IR signals file\nVersion: 1\n"
    "#\nname: Power\ntype: parsed\nprotocol: NEC\n"
    "address: 04 00 00 00\ncommand: 08 00 00 00\n"
    "#\nname: Vol_up\ntype: parsed\nprotocol: NECext\n"
    "address: EA C7 00 00\ncommand: 0F F0 00 00\n"
    "#\nname: Mode\ntype: raw\nfrequency: 38000\nduty_cycle: 0.330000\n"
    "data: 500 500 500\n";

static writer_t w;

int main(void) {
    char names[8][IR_FILE_MAX_NAME];
    reader_t r;

    // DELETE the middle entry.
    memset(&w, 0, sizeof w);
    r.p = SRC3;
    int written = remote_rewrite(r_gets, &r, w_puts, &w,
                                 REMOTE_OP_DELETE, 1, 0, 0);
    ASSERT_TRUE(written == 2);
    ASSERT_TRUE(names_of(w.buf, names, 8) == 2);
    ASSERT_TRUE(!strcmp(names[0], "Power") && !strcmp(names[1], "Mode"));

    // RENAME entry 0; an over-length name truncates to IR_FILE_MAX_NAME-1.
    memset(&w, 0, sizeof w);
    r.p = SRC3;
    written = remote_rewrite(r_gets, &r, w_puts, &w, REMOTE_OP_RENAME, 0,
        "A_very_long_button_name_that_overflows_the_field", 0);
    ASSERT_TRUE(written == 3);
    ASSERT_TRUE(names_of(w.buf, names, 8) == 3);
    ASSERT_TRUE(strlen(names[0]) == IR_FILE_MAX_NAME - 1);
    ASSERT_TRUE(!strncmp(names[0], "A_very_long", 11));
    ASSERT_TRUE(!strcmp(names[1], "Vol_up"));

    // REPLACE entry 2's code; the slot keeps its existing label.
    static ir_file_entry_t repl;
    memset(&repl, 0, sizeof repl);
    strcpy(repl.name, "ignored");
    repl.msg = (ir_message_t){IR_PROTO_SAMSUNG32, 0x07, 0x02, false};
    memset(&w, 0, sizeof w);
    r.p = SRC3;
    written = remote_rewrite(r_gets, &r, w_puts, &w,
                             REMOTE_OP_REPLACE, 2, 0, &repl);
    ASSERT_TRUE(written == 3);
    ASSERT_TRUE(names_of(w.buf, names, 8) == 3);
    ASSERT_TRUE(!strcmp(names[2], "Mode"));            // label preserved
    ASSERT_TRUE(strstr(w.buf, "Samsung32") != 0);      // code replaced
    ASSERT_TRUE(strstr(w.buf, "frequency:") == 0);     // old raw body gone

    // Index past the end: the file round-trips unchanged.
    memset(&w, 0, sizeof w);
    r.p = SRC3;
    ASSERT_TRUE(remote_rewrite(r_gets, &r, w_puts, &w,
                               REMOTE_OP_DELETE, 9, 0, 0) == 3);

    // A write failure propagates as -1.
    memset(&w, 0, sizeof w);
    w.fail = true;
    r.p = SRC3;
    ASSERT_TRUE(remote_rewrite(r_gets, &r, w_puts, &w,
                               REMOTE_OP_DELETE, 0, 0, 0) == -1);

    // A maximal raw entry (512 timings, each a 10-digit uint32_t, plus a
    // 31-char name) round-trips through remote_rewrite without truncation.
    // This is the regression check for the 6144 B shared s_buf in
    // remote_model.c: the formatted entry is ~5.7 KB, and the "data:" line
    // alone is ~5.6 KB — both the read side (remote_rewrite's internal
    // buffer) and the write side (this test's writer_t / names_of re-parse)
    // must be able to carry a line that long.
    static ir_file_entry_t max_entry;
    memset(&max_entry, 0, sizeof max_entry);
    for (uint32_t i = 0; i < 31; i++) max_entry.name[i] = 'A' + (char)(i % 26);
    max_entry.name[31] = 0;
    max_entry.is_raw = true;
    max_entry.frequency = 38000;
    max_entry.timing_count = IR_MAX_TIMINGS;
    for (uint32_t i = 0; i < IR_MAX_TIMINGS; i++) max_entry.timings[i] = 1073741823u;

    static char max_header[64];
    static char max_entry_text[8192];
    uint32_t hlen = ir_file_format_header(max_header, sizeof max_header);
    uint32_t elen = ir_file_format_entry(&max_entry, max_entry_text, sizeof max_entry_text);
    ASSERT_TRUE(hlen > 0);
    ASSERT_TRUE(elen > 0);

    static char max_src[8192 + 64];
    memcpy(max_src, max_header, hlen);
    memcpy(max_src + hlen, max_entry_text, elen);
    max_src[hlen + elen] = 0;

    memset(&w, 0, sizeof w);
    r.p = max_src;
    written = remote_rewrite(r_gets, &r, w_puts, &w, REMOTE_OP_RENAME, 0,
                             "Renamed", 0);
    ASSERT_TRUE(written == 1);
    ASSERT_TRUE(names_of(w.buf, names, 8) == 1);
    ASSERT_TRUE(!strcmp(names[0], "Renamed"));

    TEST_RETURN();
}
