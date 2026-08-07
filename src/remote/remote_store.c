// src/remote/remote_store.c
#include "remote_store.h"
#include "ir_file_write.h"
#include "db_sort.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>

#define REMOTE_TMP REMOTE_DIR "/~tmp.ir"

void remote_store_path(const char *file, char *out, uint32_t max) {
    snprintf(out, max, REMOTE_DIR "/%s", file);
}

bool remote_store_list(remote_list_t *out) {
    out->count = 0;
    DIR dir;
    FILINFO fi;
    FRESULT fr = f_opendir(&dir, REMOTE_DIR);
    if (fr == FR_NO_PATH) return true;            // no remotes created yet
    if (fr != FR_OK) return false;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fattrib & AM_DIR) continue;
        if (!db_name_is_ir(fi.fname)) continue;
        if (fi.fname[0] == '~') continue;         // leftover rewrite temp
        if (strlen(fi.fname) >= sizeof out->names[0]) continue;
        if (out->count >= REMOTE_LIST_MAX) break;
        strcpy(out->names[out->count++], fi.fname);
    }
    f_closedir(&dir);
    for (uint32_t i = 1; i < out->count; i++)     // insertion sort, tiny N
        for (uint32_t j = i;
             j && db_ci_cmp(out->names[j - 1], out->names[j]) > 0; j--) {
            char tmp[sizeof out->names[0]];
            strcpy(tmp, out->names[j - 1]);
            strcpy(out->names[j - 1], out->names[j]);
            strcpy(out->names[j], tmp);
        }
    return true;
}

static bool name_ok(const char *name) {
    size_t n = strlen(name);
    if (!n || n > REMOTE_NAME_MAX) return false;
    for (; *name; name++) {
        char c = *name;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ';
        if (!ok) return false;
    }
    return true;
}

bool remote_store_create(const char *name, char *path_out, uint32_t path_max) {
    if (!name_ok(name)) return false;
    FRESULT fr = f_mkdir("0:/appdata");
    if (fr != FR_OK && fr != FR_EXIST) return false;
    fr = f_mkdir("0:/appdata/wiliir");
    if (fr != FR_OK && fr != FR_EXIST) return false;
    fr = f_mkdir(REMOTE_DIR);
    if (fr != FR_OK && fr != FR_EXIST) return false;
    snprintf(path_out, path_max, REMOTE_DIR "/%s.ir", name);
    FIL f;
    if (f_open(&f, path_out, FA_WRITE | FA_CREATE_NEW) != FR_OK) return false;
    static char buf[64];
    uint32_t n = ir_file_format_header(buf, sizeof buf);
    UINT bw;
    bool ok = n && f_write(&f, buf, n, &bw) == FR_OK && bw == n;
    f_close(&f);
    return ok;
}

bool remote_store_append(const char *path, const ir_file_entry_t *e) {
    return ir_file_append(path, e);
}

/* ---- modify: stream-rewrite through a temp file, then swap ---- */
static char *store_gets(char *buf, int n, void *ctx) {
    return f_gets(buf, n, (FIL *)ctx);
}

static bool store_puts(const char *s, void *ctx) {
    UINT bw, n = (UINT)strlen(s);
    return f_write((FIL *)ctx, s, n, &bw) == FR_OK && bw == n;
}

bool remote_store_modify(const char *path, remote_op_t op, uint32_t index,
                         const char *newname, const ir_file_entry_t *repl) {
    static FIL src, dst;                          // FIL is ~600 B each
    if (f_open(&src, path, FA_READ) != FR_OK) return false;
    if (f_open(&dst, REMOTE_TMP, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        f_close(&src);
        return false;
    }
    int written = remote_rewrite(store_gets, &src, store_puts, &dst,
                                 op, index, newname, repl);
    f_close(&src);
    bool ok = (f_close(&dst) == FR_OK) && written >= 0;
    if (!ok) { f_unlink(REMOTE_TMP); return false; }
    // If the rename below fails the original is gone but REMOTE_TMP still
    // holds every entry — recoverable by hand, never silent data loss.
    if (f_unlink(path) != FR_OK) { f_unlink(REMOTE_TMP); return false; }
    // FatFs f_rename: the new name must not repeat the drive prefix.
    return f_rename(REMOTE_TMP, path + 2) == FR_OK;
}
