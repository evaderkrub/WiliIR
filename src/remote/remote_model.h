// src/remote/remote_model.h — stream-rewrite of a remote's .ir file (pure).
// The caller supplies line-in / string-out callbacks (f_gets/f_write shaped
// on firmware, in-memory strings in host tests); entries stream through one
// at a time, so RAM holds a single entry no matter how big the file is.
#ifndef REMOTE_MODEL_H
#define REMOTE_MODEL_H
#include "ir_file.h"

typedef enum { REMOTE_OP_DELETE, REMOTE_OP_RENAME, REMOTE_OP_REPLACE } remote_op_t;

typedef char *(*remote_gets_fn)(char *buf, int n, void *ctx);  // fgets shape
typedef bool  (*remote_puts_fn)(const char *s, void *ctx);     // false = IO error

// Copies the header + every valid entry from the reader to the writer,
// applying `op` at valid-entry index `index` (0-based — the same ordering
// db_buttons_list reports). RENAME uses newname (truncated to fit); REPLACE
// writes repl's code under the original entry's name (a reassigned button
// keeps its label). Unsupported/malformed source entries are dropped —
// remotes only ever contain what our writer produced. Returns the number of
// entries written, or -1 on a write error. Not reentrant (static buffers).
int remote_rewrite(remote_gets_fn gets_fn, void *gctx,
                   remote_puts_fn puts_fn, void *pctx,
                   remote_op_t op, uint32_t index, const char *newname,
                   const ir_file_entry_t *repl);
#endif
