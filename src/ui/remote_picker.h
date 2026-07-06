// src/ui/remote_picker.h — modal "assign to which remote?" chooser.
// Lists 0:/remotes plus a NEW REMOTE row (which chains into name_input).
#ifndef REMOTE_PICKER_H
#define REMOTE_PICKER_H
typedef void (*remote_picker_cb)(const char *path, void *user); // NULL = cancelled
void remote_picker_open(remote_picker_cb cb, void *user);
#endif
