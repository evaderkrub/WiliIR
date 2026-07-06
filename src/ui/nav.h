// src/ui/nav.h — one-slot screen-switch request queue (subghz pattern).
#ifndef NAV_H
#define NAV_H
typedef enum {
    SCREEN_HOME = 0,
    SCREEN_BROWSER,
    SCREEN_LEARN,
    SCREEN_REMOTE,     // Task 9
    SCREEN_SETTINGS,   // Task 10
} app_screen_t;
void         nav_request(app_screen_t s);          // a screen button calls this
int          nav_take_request(app_screen_t *out);  // 1 + writes *out if pending
app_screen_t nav_current(void);
void         nav_set_current(app_screen_t s);
#endif
