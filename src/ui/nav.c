// src/ui/nav.c
#include "ui/nav.h"
static app_screen_t s_cur = SCREEN_HOME;
static app_screen_t s_req;
static int s_have_req = 0;
void nav_request(app_screen_t s) { s_req = s; s_have_req = 1; }
int  nav_take_request(app_screen_t *out) {
    if (!s_have_req) return 0;
    s_have_req = 0; *out = s_req; return 1;
}
app_screen_t nav_current(void) { return s_cur; }
void nav_set_current(app_screen_t s) { s_cur = s; }
