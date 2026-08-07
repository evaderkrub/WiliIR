// src/remote/remote_store.h — remotes under /appdata/wiliir (FatFs).
#ifndef REMOTE_STORE_H
#define REMOTE_STORE_H
#include "remote_model.h"

#define REMOTE_DIR      "0:/appdata/wiliir/remotes"
#define REMOTE_LIST_MAX 16u
#define REMOTE_NAME_MAX 24u   // user-typed remote name (filename stem)

typedef struct {
    char names[REMOTE_LIST_MAX][REMOTE_NAME_MAX + 8];  // stem + ".ir" + NUL
    uint32_t count;
} remote_list_t;

bool remote_store_list(remote_list_t *out);   // sorted case-insensitively;
                                              // true with count 0 = no dir yet
// "Living Room" -> creates /appdata/wiliir/remotes/Living Room.ir and puts
// the full path in path_out. False: already exists / bad name / IO error.
bool remote_store_create(const char *name, char *path_out, uint32_t path_max);
bool remote_store_append(const char *path, const ir_file_entry_t *e);
bool remote_store_modify(const char *path, remote_op_t op, uint32_t index,
                         const char *newname, const ir_file_entry_t *repl);
void remote_store_path(const char *file, char *out, uint32_t max);
#endif
