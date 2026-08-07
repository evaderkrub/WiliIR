// src/ui/remote_picker.h — modal "assign to which remote?" chooser.
// Lists /appdata/wiliir/remotes plus a NEW REMOTE row.
#ifndef REMOTE_PICKER_H
#define REMOTE_PICKER_H
typedef void (*remote_picker_cb)(const char *path, void *user); // NULL = cancelled
void remote_picker_open(remote_picker_cb cb, void *user);
#endif
