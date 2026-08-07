// src/db/ir_file_write.c
#include "ir_file_write.h"
#include "ff.h"
#include "platform/psram.h"
#include "platform/psram_layout.h"

// Big enough for a raw entry with 512 timings (~5.6 KB formatted). Not
// reentrant (single main loop, like db_index). Parked in PSRAM
// (PSRAM_IRW_BUF_OFF), not SRAM.
#define IRW_BUF_LEN 8192u
static char *const s_buf = (char *)(WILIIR_PSRAM_WORK_BASE + PSRAM_IRW_BUF_OFF);

bool ir_file_append(const char *path, const ir_file_entry_t *e) {
    FIL f;
    if (f_open(&f, path, FA_WRITE | FA_OPEN_APPEND) != FR_OK) return false;
    bool ok = true;
    UINT bw;
    if (f_size(&f) == 0) {
        uint32_t n = ir_file_format_header(s_buf, IRW_BUF_LEN);
        ok = n && f_write(&f, s_buf, n, &bw) == FR_OK && bw == n;
    }
    if (ok) {
        uint32_t n = ir_file_format_entry(e, s_buf, IRW_BUF_LEN);
        ok = n && f_write(&f, s_buf, n, &bw) == FR_OK && bw == n;
    }
    f_close(&f);
    return ok;
}
