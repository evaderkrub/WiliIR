# WiliIR Plan 3 â€” Learn Screen, Universal Remotes, Settings

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Complete the WiliIR UI: a Learn screen (live capture, decode, signal trace, replay, save), user-built universal remotes stored as `.ir` files on the thumb drive, a Settings screen (TX carrier, repeat count), plus the Plan 2 ride-along fixes (mount-retry, FatFs date, tap feedback) and the golden-fixture host tests.

**Architecture:** Everything builds on the verified Plan 1/2 engines â€” no new hardware drivers. New pure-logic modules (settings text form, entryâ†’timings resolver, trace renderer, remote-file stream-rewriter) are host-tested; thin FatFs/LVGL layers sit on top. The Learn screen's signal trace renders into a PSRAM framebuffer and blits straight to the panel with `st7796_blit_rect`, bypassing LVGL (subghz pattern). Remotes are plain Flipper-compatible `.ir` files under `0:/remotes/` â€” entry order IS the grid order (4Ã—3 per page); no layout sidecar (resolves spec Â§11's open question).

**Tech Stack:** Pico SDK 2.2.0 (RP2350B), LVGL v9.3, FatFs R0.15b, existing `src/ir` + `src/usb` drivers, host CTest via MinGW GCC.

## Global Constraints

Copied from the spec, CLAUDE.md, and the Plan 1/2 ledgers â€” every task's requirements implicitly include these:

- **pio2 = IR only** (capture SM0, TX SM1). pio0 = audio, pio1 = WS2812. Never repurpose pio2.
- **Polled, no IRQs** for IR, USB, and the WS2812 blip. Everything is drained/fed from the main loop.
- **RTT-only diagnostics** â€” all logging via `DIAG(...)`, read with `tools/rtt.ps1`. No UART/USB stdio.
- **32 KB LVGL pool rules** (hardware-session lessons, commits 727d913/9740c65): never create an unbounded widget count (paginate: 18 list rows, 12 grid cells); call `ui_square()` (radius 0 + `clip_corner` false) on every list/container/panel â€” rounded-corner clipping forces ~11 KB draw layers the pool can't hold.
- **Fonts:** only `lv_font_montserrat_14` (default) and `lv_font_montserrat_20` are compiled in.
- **Small stacks:** the main stack is the SDK default (2 KB). No locals bigger than ~256 B â€” `ir_file_entry_t` (~2.3 KB), `db_buttons_t` (~2.1 KB), `db_listing_t` (~13 KB) must be `static`.
- **Carrier set:** settings accept exactly 36000/38000/40000/56000 Hz. `.ir` raw frequencies stay clamped to `IR_FILE_FREQ_MIN..MAX` (10â€“150 kHz) by the Plan 2 parser.
- **TX duty is fixed at 33%** by the ir_tx PIO program. Deliberate deviation from spec Â§7's "duty cycle" setting: the Settings screen shows it as a fixed informational value (the Plan 2 parser already ignores `duty_cycle:` for the same reason).
- **PSRAM map:** the Learn trace framebuffer owns `PSRAM_BASE + 0 .. +128 KB`. The boot `psram_selftest(64*1024)` scribbles the first 64 KB before the UI exists â€” that's fine. Nothing else uses PSRAM yet.
- **`-Os` stays global**; SRAM headroom was ~51 KB after Plan 2. Task 11 re-measures and records the new figure.
- **Include style:** quoted includes of same-directory headers are bare (`"ir_file.h"`); cross-directory includes are rooted (`"app/settings.h"`, `"ui/ui_common.h"`) â€” matches the existing tree.
- **Commits:** frequent, one per green test cycle, conventional prefixes (`feat:`, `fix:`, `test:`, `docs:`).
- **Host tests:** `powershell -File tools/test.ps1` must stay green after every task (MinGW GCC + Ninja + CTest). Firmware must build with `powershell -File tools/build.ps1` after every task that touches firmware code.

## File map (what this plan creates/modifies)

```
src/app/                    NEW â€” app glue (not harvested; depends on ir+db+usb+settings)
  settings.{c,h}            pure prefs state + text round-trip
  settings_store.c          0:/wiliir.cfg load/save (FatFs)
  ir_sender.{c,h}           polled settings-aware TX with repeats
  led_flash.{c,h}           WS2812 pixel-0 activity blip (pio1)
  assign.{c,h}              pending assign-to-remote target (Task 9)
src/db/
  ir_resolve.{c,h}          NEW pure entryâ†’timings resolver (replaces ir_file_send)
  ir_file_send.{c,h}        DELETED (hardcoded 38 kHz; superseded)
  ir_file_write.{c,h}       NEW append-entry writer (FatFs)
  db_sort.{c,h}             + db_ci_cmp() export
src/remote/                 NEW
  remote_model.{c,h}        pure stream-rewrite (delete/rename/replace)
  remote_store.{c,h}        0:/remotes/*.ir list/create/append/modify (FatFs)
src/ui/
  ui_common.{c,h}           NEW shared header/square/toast/modal helpers
  ir_trace.{c,h}            NEW pure trace renderer
  name_input.{c,h}          NEW modal keyboard text entry
  remote_picker.{c,h}       NEW modal "assign to which remote?" chooser
  screen_learn.{c,h}        NEW
  screen_remote.{c,h}       NEW
  screen_settings.{c,h}     NEW
  screen_home.c             4 tiles, all enabled by plan end
  screen_browser.c          ui_common adoption, toasts, long-press assign
  nav.h                     + SCREEN_LEARN/REMOTE/SETTINGS
src/main.c                  nav cases, frame routing, pollers, settings load
src/usb/usb_store.c         mount-retry fix (Task 11)
src/usb/msc_disk.c          get_fattime/NORTC cleanup (Task 11)
third_party/fatfs/ffconf.h  NORTC date bump (Task 11)
tests/                      + test_settings, test_ir_resolve, test_ir_trace,
                            test_remote_model, test_ir_golden (Task 12)
```

---

### Task 1: Settings core (carrier + repeat, cfg persistence)

**Files:**
- Create: `src/app/settings.h`, `src/app/settings.c`, `src/app/settings_store.c`
- Create: `tests/test_settings.c`
- Modify: `tests/CMakeLists.txt`, `CMakeLists.txt`, `src/main.c`

**Interfaces:**
- Consumes: `usb_store_mounted()` (`src/usb/usb_store.h`), FatFs `f_open/f_gets/f_write`.
- Produces: `settings_init(void)`, `uint32_t settings_carrier_hz(void)`, `uint8_t settings_repeat(void)`, `bool settings_set_carrier(uint32_t hz)`, `bool settings_set_repeat(uint8_t n)`, `uint32_t settings_format(char*, uint32_t)`, `bool settings_parse_line(const char*)`, `bool settings_load(void)`, `bool settings_save(void)` â€” used by Tasks 2, 5, 6, 10.

- [ ] **Step 1: Write the failing test**

Create `tests/test_settings.c`:

```c
#include "test_util.h"
#include "app/settings.h"
#include <string.h>

int main(void) {
    settings_init();
    ASSERT_TRUE(settings_carrier_hz() == 38000);
    ASSERT_TRUE(settings_repeat() == 1);

    ASSERT_TRUE(settings_set_carrier(56000));
    ASSERT_TRUE(!settings_set_carrier(455000));   // outside the allowed set
    ASSERT_TRUE(settings_carrier_hz() == 56000);
    ASSERT_TRUE(settings_set_repeat(5));
    ASSERT_TRUE(!settings_set_repeat(0));
    ASSERT_TRUE(!settings_set_repeat(6));
    ASSERT_TRUE(settings_repeat() == 5);

    char buf[64];
    uint32_t n = settings_format(buf, sizeof buf);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(strcmp(buf, "carrier: 56000\nrepeat: 5\n") == 0);

    settings_init();                              // back to defaults, then re-parse
    ASSERT_TRUE(settings_parse_line("carrier: 56000\n"));
    ASSERT_TRUE(settings_parse_line("repeat: 5\n"));
    ASSERT_TRUE(settings_carrier_hz() == 56000 && settings_repeat() == 5);
    ASSERT_TRUE(!settings_parse_line("carrier: 12\n"));   // invalid value: state kept
    ASSERT_TRUE(settings_carrier_hz() == 56000);
    ASSERT_TRUE(!settings_parse_line("bogus: 1\n"));      // unknown key: ignored
    ASSERT_TRUE(settings_format(buf, 8) == 0);            // buffer too small

    TEST_RETURN();
}
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(test_settings test_settings.c ${SRC}/app/settings.c)
target_include_directories(test_settings PRIVATE ${SRC} ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME settings COMMAND test_settings)
```

- [ ] **Step 2: Run to verify it fails**

Run: `powershell -File tools/test.ps1`
Expected: configure/compile FAILURE â€” `app/settings.h: No such file or directory`.

- [ ] **Step 3: Write the pure module**

Create `src/app/settings.h`:

```c
// src/app/settings.h â€” app-wide TX preferences: default carrier + repeat.
// Pure state + text round-trip (settings.c, host-testable); FatFs load/save
// of 0:/wiliir.cfg (settings_store.c). TX duty is fixed at 33% by the ir_tx
// PIO program â€” deliberately not a setting (the .ir parser ignores
// duty_cycle: for the same reason).
#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H
#include <stdint.h>
#include <stdbool.h>

#define SETTINGS_PATH       "0:/wiliir.cfg"
#define SETTINGS_REPEAT_MAX 5u

void     settings_init(void);                 // defaults: 38000 Hz, repeat 1
uint32_t settings_carrier_hz(void);
uint8_t  settings_repeat(void);
bool     settings_set_carrier(uint32_t hz);   // 36000/38000/40000/56000 only
bool     settings_set_repeat(uint8_t n);      // 1..SETTINGS_REPEAT_MAX

// Pure text form, one "key: value" per line.
uint32_t settings_format(char *buf, uint32_t max);  // bytes written, 0 = too small
bool     settings_parse_line(const char *line);     // applies valid keys only

// FatFs-backed (settings_store.c): false when unmounted or on IO error.
bool settings_load(void);
bool settings_save(void);
#endif
```

Create `src/app/settings.c`:

```c
// src/app/settings.c â€” pure settings state + text round-trip (no FatFs here).
#include "app/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t s_carrier = 38000;
static uint8_t  s_repeat  = 1;

void     settings_init(void)       { s_carrier = 38000; s_repeat = 1; }
uint32_t settings_carrier_hz(void) { return s_carrier; }
uint8_t  settings_repeat(void)     { return s_repeat; }

bool settings_set_carrier(uint32_t hz) {
    if (hz != 36000 && hz != 38000 && hz != 40000 && hz != 56000) return false;
    s_carrier = hz;
    return true;
}

bool settings_set_repeat(uint8_t n) {
    if (n < 1 || n > SETTINGS_REPEAT_MAX) return false;
    s_repeat = n;
    return true;
}

uint32_t settings_format(char *buf, uint32_t max) {
    int n = snprintf(buf, max, "carrier: %lu\nrepeat: %u\n",
                     (unsigned long)s_carrier, (unsigned)s_repeat);
    return (n > 0 && (uint32_t)n < max) ? (uint32_t)n : 0;
}

bool settings_parse_line(const char *line) {
    if (!strncmp(line, "carrier:", 8))
        return settings_set_carrier((uint32_t)strtoul(line + 8, NULL, 10));
    if (!strncmp(line, "repeat:", 7))
        return settings_set_repeat((uint8_t)strtoul(line + 7, NULL, 10));
    return false;
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `powershell -File tools/test.ps1`
Expected: all tests PASS including `settings` (now 10 binaries).

- [ ] **Step 5: Write the FatFs store + firmware wiring**

Create `src/app/settings_store.c`:

```c
// src/app/settings_store.c â€” 0:/wiliir.cfg persistence over FatFs.
#include "app/settings.h"
#include "usb/usb_store.h"
#include "ff.h"

bool settings_load(void) {
    if (!usb_store_mounted()) return false;
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_READ) != FR_OK) return false;
    char line[48];
    while (f_gets(line, sizeof line, &f))
        settings_parse_line(line);        // unknown/invalid lines are ignored
    f_close(&f);
    return true;
}

bool settings_save(void) {
    if (!usb_store_mounted()) return false;
    char buf[48];
    uint32_t n = settings_format(buf, sizeof buf);
    if (!n) return false;
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    UINT bw = 0;
    FRESULT fr = f_write(&f, buf, n, &bw);
    f_close(&f);
    return fr == FR_OK && bw == n;
}
```

In the top-level `CMakeLists.txt`, add to the `add_executable(wiliir ...)` source list (after `src/db/ir_file_send.c`):

```cmake
    src/app/settings.c
    src/app/settings_store.c
```

In `src/main.c`:
1. Add `#include "app/settings.h"` with the other app includes.
2. In `main()`, call `settings_init();` immediately before `ir_capture_init();`.
3. Add a mount-edge config load. Above the `while (true)` loop add `bool cfg_tried = false;` and inside the loop, right after `usb_store_task();`:

```c
        if (usb_store_mounted()) {
            if (!cfg_tried) { cfg_tried = true; settings_load(); }
        } else {
            cfg_tried = false;   // re-load (or fall back to RAM state) on remount
        }
```

- [ ] **Step 6: Build firmware + run tests**

Run: `powershell -File tools/build.ps1` â€” expected: `wiliir.uf2` builds clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 7: Commit**

```bash
git add src/app tests/test_settings.c tests/CMakeLists.txt CMakeLists.txt src/main.c
git commit -m "feat: settings core - TX carrier + repeat with 0:/wiliir.cfg persistence"
```

---

### Task 2: ir_resolve + ir_sender (settings-aware polled TX, replaces ir_file_send)

**Files:**
- Create: `src/db/ir_resolve.h`, `src/db/ir_resolve.c`, `src/app/ir_sender.h`, `src/app/ir_sender.c`
- Create: `tests/test_ir_resolve.c`
- Delete: `src/db/ir_file_send.h`, `src/db/ir_file_send.c`
- Modify: `src/ui/screen_browser.c`, `src/main.c`, `CMakeLists.txt`, `tests/CMakeLists.txt`

**Interfaces:**
- Consumes: `ir_encode()` (`src/ir/ir_encode.h`), `ir_tx_send/ir_tx_busy` (`src/ir/ir_tx.h`), `settings_carrier_hz()/settings_repeat()` (Task 1).
- Produces: `uint32_t ir_resolve(const ir_file_entry_t *e, uint32_t default_carrier, uint32_t *t, uint32_t max, uint32_t *carrier_out)`; `bool ir_sender_send(const ir_file_entry_t *e)`, `void ir_sender_poll(void)`, `bool ir_sender_busy(void)` â€” every screen that transmits (Tasks 3, 5, 9) calls `ir_sender_send`.

- [ ] **Step 1: Write the failing test**

Create `tests/test_ir_resolve.c`:

```c
#include "test_util.h"
#include "ir_resolve.h"
#include "ir_decode.h"
#include <string.h>

static ir_file_entry_t e;   // ~2.3 KB â€” keep off the stack even on host

int main(void) {
    uint32_t t[IR_MAX_TIMINGS], carrier = 0;

    // Parsed entry encodes at the caller's default carrier.
    memset(&e, 0, sizeof e);
    strcpy(e.name, "Power");
    e.msg = (ir_message_t){IR_PROTO_NEC, 0x04, 0x08, false};
    uint32_t n = ir_resolve(&e, 40000, t, IR_MAX_TIMINGS, &carrier);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(carrier == 40000);
    ir_message_t got;
    ASSERT_TRUE(ir_decode(t, n, &got));
    ASSERT_TRUE(got.protocol == IR_PROTO_NEC);
    ASSERT_TRUE(got.address == 0x04 && got.command == 0x08);

    // Raw entry keeps its own file frequency...
    memset(&e, 0, sizeof e);
    e.is_raw = true;
    e.frequency = 56000;
    e.timing_count = 3;
    e.timings[0] = 500; e.timings[1] = 500; e.timings[2] = 500;
    n = ir_resolve(&e, 38000, t, IR_MAX_TIMINGS, &carrier);
    ASSERT_TRUE(n == 3 && carrier == 56000 && t[2] == 500);

    // ...and falls back to the default when the file omitted it (0).
    e.frequency = 0;
    n = ir_resolve(&e, 38000, t, IR_MAX_TIMINGS, &carrier);
    ASSERT_TRUE(n == 3 && carrier == 38000);

    // Failure paths: empty raw, raw bigger than the output, unknown protocol.
    e.timing_count = 0;
    ASSERT_TRUE(ir_resolve(&e, 38000, t, IR_MAX_TIMINGS, &carrier) == 0);
    e.timing_count = 3;
    ASSERT_TRUE(ir_resolve(&e, 38000, t, 2, &carrier) == 0);
    memset(&e, 0, sizeof e);
    e.msg.protocol = IR_PROTO_UNKNOWN;
    ASSERT_TRUE(ir_resolve(&e, 38000, t, IR_MAX_TIMINGS, &carrier) == 0);

    TEST_RETURN();
}
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(test_ir_resolve test_ir_resolve.c ${SRC}/db/ir_resolve.c
    ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_resolve PRIVATE ${SRC}/ir ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_resolve COMMAND test_ir_resolve)
```

- [ ] **Step 2: Run to verify it fails**

Run: `powershell -File tools/test.ps1`
Expected: FAIL â€” `ir_resolve.h: No such file or directory`.

- [ ] **Step 3: Write ir_resolve (pure)**

Create `src/db/ir_resolve.h`:

```c
// src/db/ir_resolve.h â€” resolve a .ir entry into timings + carrier (pure).
// Replaces Plan 2's ir_file_send: the caller supplies the default carrier
// (from settings) instead of a hardcoded 38 kHz.
#ifndef IR_RESOLVE_H
#define IR_RESOLVE_H
#include "ir_file.h"

// Fills t[] and *carrier_out. Parsed entries encode at default_carrier; raw
// entries use their file frequency, or default_carrier when absent (0).
// Returns the timing count; 0 when the entry doesn't encode, is empty, or
// exceeds max.
uint32_t ir_resolve(const ir_file_entry_t *e, uint32_t default_carrier,
                    uint32_t *t, uint32_t max, uint32_t *carrier_out);
#endif
```

Create `src/db/ir_resolve.c`:

```c
// src/db/ir_resolve.c
#include "ir_resolve.h"
#include "ir_encode.h"
#include <string.h>

uint32_t ir_resolve(const ir_file_entry_t *e, uint32_t default_carrier,
                    uint32_t *t, uint32_t max, uint32_t *carrier_out) {
    if (!e) return 0;
    if (e->is_raw) {
        if (!e->timing_count || e->timing_count > max) return 0;
        memcpy(t, e->timings, e->timing_count * sizeof t[0]);
        *carrier_out = e->frequency ? e->frequency : default_carrier;
        return e->timing_count;
    }
    *carrier_out = default_carrier;
    return ir_encode(&e->msg, t, max);
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `powershell -File tools/test.ps1`
Expected: all green including `ir_resolve`.

- [ ] **Step 5: Write ir_sender (firmware) and retire ir_file_send**

Create `src/app/ir_sender.h`:

```c
// src/app/ir_sender.h â€” polled TX front-end: sends a .ir entry at the
// settings carrier and repeats it settings_repeat() times without blocking
// the main loop (the capture ring must keep draining during long sends).
#ifndef IR_SENDER_H
#define IR_SENDER_H
#include "ir_file.h"

bool ir_sender_send(const ir_file_entry_t *e); // false: busy/unresolvable/TX reject
void ir_sender_poll(void);                     // call once per main-loop pass
bool ir_sender_busy(void);                     // frame in flight or repeats pending
#endif
```

Create `src/app/ir_sender.c`:

```c
// src/app/ir_sender.c
#include "app/ir_sender.h"
#include "app/settings.h"
#include "ir_resolve.h"
#include "ir/ir_tx.h"
#include "pico/stdlib.h"

// ir_tx_busy() drops while the final word still plays (see ir_tx.h); wait a
// settle gap after it clears before arming the next repeat frame.
#define IR_SENDER_GAP_MS 40u

static uint32_t s_durs[IR_MAX_TIMINGS];
static uint32_t s_count, s_carrier;
static uint8_t  s_remaining;               // repeat frames still owed
static absolute_time_t s_next;

bool ir_sender_busy(void) { return s_remaining > 0 || ir_tx_busy(); }

bool ir_sender_send(const ir_file_entry_t *e) {
    if (ir_sender_busy()) return false;
    s_count = ir_resolve(e, settings_carrier_hz(), s_durs, IR_MAX_TIMINGS, &s_carrier);
    if (!s_count) return false;
    if (!ir_tx_send(s_durs, s_count, s_carrier)) { s_count = 0; return false; }
    s_remaining = (uint8_t)(settings_repeat() - 1);
    s_next = make_timeout_time_ms(IR_SENDER_GAP_MS);
    return true;
}

void ir_sender_poll(void) {
    if (!s_remaining) return;
    if (ir_tx_busy()) { s_next = make_timeout_time_ms(IR_SENDER_GAP_MS); return; }
    if (!time_reached(s_next)) return;
    if (ir_tx_send(s_durs, s_count, s_carrier)) s_remaining--;
}
```

Then:
1. Delete `src/db/ir_file_send.c` and `src/db/ir_file_send.h`.
2. In `CMakeLists.txt`, replace the `src/db/ir_file_send.c` line with:

```cmake
    src/db/ir_resolve.c
    src/app/ir_sender.c
```

3. In `src/ui/screen_browser.c`: replace `#include "db/ir_file_send.h"` with `#include "app/ir_sender.h"`, and in `on_button()` replace `ir_file_entry_send(&s_entry)` with `ir_sender_send(&s_entry)`.
4. In `src/main.c`: add `#include "app/ir_sender.h"`, and inside the main loop add `ir_sender_poll();` immediately after `usb_store_task();`.

- [ ] **Step 6: Build + test + grep for stragglers**

Run: `powershell -File tools/build.ps1` â€” expected: clean build.
Run: `powershell -File tools/test.ps1` â€” expected: all green.
Verify no references remain: search the repo for `ir_file_send` / `ir_file_entry_send` â€” expected: no hits outside docs.

- [ ] **Step 7: Commit**

```bash
git add -A src/db src/app src/ui/screen_browser.c src/main.c CMakeLists.txt tests
git commit -m "feat: ir_sender - settings-aware polled TX with repeats; retire ir_file_send"
```

---

### Task 3: ui_common â€” shared header, square-corner guard, toast, modal

**Files:**
- Create: `src/ui/ui_common.h`, `src/ui/ui_common.c`
- Modify: `src/ui/screen_browser.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `nav_request()` (`src/ui/nav.h`), LVGL v9.
- Produces: `void ui_square(lv_obj_t*)`, `void ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb)`, `void toast_show(const char *msg)`, `lv_obj_t *ui_modal_open(int32_t w, int32_t h)`, `void ui_modal_close(lv_obj_t *panel)`, `bool ui_modal_active(void)` â€” used by every later UI task.

No host test (LVGL widget code); the test cycle is a clean firmware build plus the existing suite staying green, and Task 12 exercises it on hardware.

- [ ] **Step 1: Write the module**

Create `src/ui/ui_common.h`:

```c
// src/ui/ui_common.h â€” shared screen chrome for all WiliIR screens.
#ifndef UI_COMMON_H
#define UI_COMMON_H
#include "lvgl.h"
#include <stdbool.h>

// 32 KB LVGL pool rule: rounded-corner child clipping forces ~11 KB draw
// layers (hardware session, commit 9740c65). Call on every list/container/
// panel this app creates.
void ui_square(lv_obj_t *obj);

// Standard header row: BACK (back_cb) top-left, HOME top-right, scrolling
// title between them. back_cb may be NULL to omit the BACK button.
void ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb);

// Transient status line, bottom-center of the top layer, auto-hides after
// 1.5 s. Lives on lv_layer_top() so it survives screen rebuilds.
void toast_show(const char *msg);

// Full-screen input-blocking modal on the ACTIVE SCREEN (so lv_obj_clean on
// a nav switch tears it down too). Returns the centered wÃ—h content panel;
// close with ui_modal_close(panel). Modals may nest (picker â†’ keyboard).
lv_obj_t *ui_modal_open(int32_t w, int32_t h);
void ui_modal_close(lv_obj_t *panel);
bool ui_modal_active(void);   // Learn's trace blit pauses while one is up
#endif
```

Create `src/ui/ui_common.c`:

```c
// src/ui/ui_common.c
#include "ui/ui_common.h"
#include "ui/nav.h"

void ui_square(lv_obj_t *obj) {
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_clip_corner(obj, false, 0);
}

static void on_home(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

void ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb) {
    if (back_cb) {
        lv_obj_t *back = lv_button_create(scr);
        ui_square(back);
        lv_obj_set_size(back, 70, 40);
        lv_obj_align(back, LV_ALIGN_TOP_LEFT, 4, 4);
        lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *bl = lv_label_create(back);
        lv_label_set_text(bl, "BACK");
        lv_obj_center(bl);
    }
    lv_obj_t *home = lv_button_create(scr);
    ui_square(home);
    lv_obj_set_size(home, 70, 40);
    lv_obj_align(home, LV_ALIGN_TOP_RIGHT, -4, 4);
    lv_obj_add_event_cb(home, on_home, LV_EVENT_CLICKED, NULL);
    lv_obj_t *hl = lv_label_create(home);
    lv_label_set_text(hl, "HOME");
    lv_obj_center(hl);

    lv_obj_t *t = lv_label_create(scr);
    lv_label_set_long_mode(t, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(t, 320);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);
    lv_label_set_text(t, title);
}

/* ---- toast ---- */
static lv_obj_t   *s_toast;
static lv_timer_t *s_toast_timer;

static void toast_deleted(lv_event_t *e) { (void)e; s_toast = NULL; }

static void toast_expire(lv_timer_t *tm) {
    (void)tm;
    s_toast_timer = NULL;      // repeat-count-1 timers self-delete after the cb
    if (s_toast) lv_obj_delete(s_toast);
}

void toast_show(const char *msg) {
    if (s_toast) lv_obj_delete(s_toast);
    if (s_toast_timer) { lv_timer_delete(s_toast_timer); s_toast_timer = NULL; }
    s_toast = lv_label_create(lv_layer_top());
    lv_obj_add_event_cb(s_toast, toast_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_black(), 0);
    lv_obj_set_style_text_color(s_toast, lv_color_white(), 0);
    lv_obj_set_style_pad_all(s_toast, 8, 0);
    lv_label_set_text(s_toast, msg);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -8);
    s_toast_timer = lv_timer_create(toast_expire, 1500, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

/* ---- modal ---- */
static uint32_t s_modal_count;

static void modal_deleted(lv_event_t *e) {
    (void)e;
    if (s_modal_count) s_modal_count--;
}

lv_obj_t *ui_modal_open(int32_t w, int32_t h) {
    lv_obj_t *back = lv_obj_create(lv_screen_active());
    ui_square(back);
    lv_obj_set_size(back, 480, 320);
    lv_obj_set_pos(back, 0, 0);
    lv_obj_set_style_border_width(back, 0, 0);
    lv_obj_set_style_bg_color(back, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_60, 0);
    lv_obj_remove_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(back, modal_deleted, LV_EVENT_DELETE, NULL);
    s_modal_count++;

    lv_obj_t *panel = lv_obj_create(back);
    ui_square(panel);
    lv_obj_set_size(panel, w, h);
    lv_obj_center(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    return panel;
}

void ui_modal_close(lv_obj_t *panel) { lv_obj_delete(lv_obj_get_parent(panel)); }
bool ui_modal_active(void)           { return s_modal_count > 0; }
```

Add `src/ui/ui_common.c` to the `add_executable(wiliir ...)` list in `CMakeLists.txt` (next to the other `src/ui/*.c` lines).

- [ ] **Step 2: Adopt it in the browser + add send feedback**

In `src/ui/screen_browser.c`:
1. Add `#include "ui/ui_common.h"` and `#include <stdio.h>` (already present).
2. Delete the whole static `header()` function and the `on_home` callback; replace every `header(scr, X)` call with `ui_header(scr, X, on_back)`.
3. In `rebuild()`, replace the two style lines after `lv_list_create` (`lv_obj_set_style_radius` / `lv_obj_set_style_clip_corner`) with `ui_square(list);` â€” keep the explanatory comment above them.
4. Give taps on-screen feedback (Plan 2 ride-along: failures were DIAG-only). Replace `on_button()` with:

```c
static void on_button(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (!db_button_load(s_file, i, &s_entry)) {
        toast_show("Read failed");
        DIAG("browser: load entry %lu failed\n", (unsigned long)i);
        return;
    }
    bool ok = ir_sender_send(&s_entry);
    char msg[48];
    snprintf(msg, sizeof msg, "%s  %s", ok ? "Sent" : "Send failed", s_entry.name);
    toast_show(msg);
    DIAG("browser: send [%s] %s\n", s_entry.name, ok ? "ok" : "busy/fail");
}
```

- [ ] **Step 3: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 4: Commit**

```bash
git add src/ui/ui_common.h src/ui/ui_common.c src/ui/screen_browser.c CMakeLists.txt
git commit -m "feat: ui_common (header/square/toast/modal) + browser send feedback"
```

---

### Task 4: ir_trace â€” pure logic-analyzer waveform renderer

**Files:**
- Create: `src/ui/ir_trace.h`, `src/ui/ir_trace.c`
- Create: `tests/test_ir_trace.c`
- Modify: `tests/CMakeLists.txt`, `CMakeLists.txt`

**Interfaces:**
- Consumes: nothing (stdint only â€” no LVGL, no SDK).
- Produces: `void ir_trace_render(const uint32_t *durs, uint32_t n, uint16_t *fb, uint32_t w, uint32_t h, uint16_t fg_be, uint16_t bg_be)` â€” Task 5 renders into the PSRAM framebuffer with it.

- [ ] **Step 1: Write the failing test**

Create `tests/test_ir_trace.c`:

```c
#include "test_util.h"
#include "ir_trace.h"

#define W 100u
#define H 8u
static uint16_t fb[W * H];

static uint32_t count_px(uint16_t c) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < W * H; i++)
        if (fb[i] == c) n++;
    return n;
}

int main(void) {
    // Empty frame: one flat idle line on the space rail (y = 3*H/4 = 6).
    ir_trace_render(0, 0, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(count_px(0xFFFF) == W);
    ASSERT_TRUE(fb[6 * W + 0] == 0xFFFF && fb[6 * W + W - 1] == 0xFFFF);

    // 50/50 mark+space: first half on the mark rail (y = H/4 = 2), second
    // half on the space rail, one vertical connector at the midpoint.
    uint32_t d2[2] = {500, 500};
    ir_trace_render(d2, 2, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(fb[2 * W + 10] == 0xFFFF);   // mark rail lit, first half
    ASSERT_TRUE(fb[6 * W + 10] == 0x0000);
    ASSERT_TRUE(fb[6 * W + 80] == 0xFFFF);   // space rail lit, second half
    ASSERT_TRUE(fb[2 * W + 80] == 0x0000);
    ASSERT_TRUE(fb[4 * W + 50] == 0xFFFF);   // connector column between rails

    // A vanishingly short middle segment still gets >= 1 px.
    uint32_t d3[3] = {10000, 1, 10000};
    ir_trace_render(d3, 3, fb, W, H, 0xFFFF, 0x0000);
    ASSERT_TRUE(count_px(0xFFFF) >= W);      // both rails + connectors drawn

    TEST_RETURN();
}
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(test_ir_trace test_ir_trace.c ${SRC}/ui/ir_trace.c)
target_include_directories(test_ir_trace PRIVATE ${SRC}/ui ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_trace COMMAND test_ir_trace)
```

- [ ] **Step 2: Run to verify it fails**

Run: `powershell -File tools/test.ps1`
Expected: FAIL â€” `ir_trace.h: No such file or directory`.

- [ ] **Step 3: Write the renderer**

Create `src/ui/ir_trace.h`:

```c
// src/ui/ir_trace.h â€” logic-analyzer style rendering of an IR frame into an
// RGB565 framebuffer (pure logic, host-testable; no LVGL, no SDK).
#ifndef IR_TRACE_H
#define IR_TRACE_H
#include <stdint.h>

// Draws durs[] (mark-first, alternating) scaled to the full width w.
// Marks (IR light on) draw on the HIGH rail (y = h/4), spaces on the LOW
// rail (y = 3h/4), with a vertical connector at each transition; every
// segment gets >= 1 px. fb is w*h pixels, row-major. Colors pass through
// untouched â€” hand in wire-order (byte-swapped) RGB565 and the buffer feeds
// st7796_blit_rect directly.
void ir_trace_render(const uint32_t *durs, uint32_t n,
                     uint16_t *fb, uint32_t w, uint32_t h,
                     uint16_t fg_be, uint16_t bg_be);
#endif
```

Create `src/ui/ir_trace.c`:

```c
// src/ui/ir_trace.c
#include "ir_trace.h"

static void hline(uint16_t *fb, uint32_t w, uint32_t y, uint32_t x0, uint32_t x1,
                  uint16_t c) {
    for (uint32_t x = x0; x < x1; x++) fb[y * w + x] = c;
}

static void vline(uint16_t *fb, uint32_t w, uint32_t x, uint32_t y0, uint32_t y1,
                  uint16_t c) {
    for (uint32_t y = y0; y <= y1; y++) fb[y * w + x] = c;
}

void ir_trace_render(const uint32_t *durs, uint32_t n,
                     uint16_t *fb, uint32_t w, uint32_t h,
                     uint16_t fg_be, uint16_t bg_be) {
    for (uint32_t i = 0; i < w * h; i++) fb[i] = bg_be;
    if (!w || h < 4) return;
    uint32_t y_hi = h / 4;             // mark rail (IR light on)
    uint32_t y_lo = (3 * h) / 4;       // space rail (idle)
    if (!n) { hline(fb, w, y_lo, 0, w, fg_be); return; }

    uint64_t total = 0;
    for (uint32_t i = 0; i < n; i++) total += durs[i];
    if (!total) total = 1;

    uint64_t cum = 0;
    uint32_t x = 0;
    for (uint32_t i = 0; i < n && x < w; i++) {
        cum += durs[i];
        uint32_t x1 = (uint32_t)((cum * w) / total);
        if (x1 <= x) x1 = x + 1;       // every segment stays visible
        if (x1 > w) x1 = w;
        hline(fb, w, (i & 1) ? y_lo : y_hi, x, x1, fg_be);
        if (i + 1 < n && x1 < w) vline(fb, w, x1, y_hi, y_lo, fg_be);
        x = x1;
    }
}
```

Add `src/ui/ir_trace.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 4: Run to verify it passes**

Run: `powershell -File tools/test.ps1` â€” expected: all green including `ir_trace`.
Run: `powershell -File tools/build.ps1` â€” expected: clean.

- [ ] **Step 5: Commit**

```bash
git add src/ui/ir_trace.h src/ui/ir_trace.c tests/test_ir_trace.c tests/CMakeLists.txt CMakeLists.txt
git commit -m "feat: ir_trace - pure logic-trace renderer with host tests"
```

---

### Task 5: Learn screen â€” live decode, PSRAM trace blit, replay, LED blip

**Files:**
- Create: `src/ui/screen_learn.h`, `src/ui/screen_learn.c`, `src/app/led_flash.h`, `src/app/led_flash.c`
- Modify: `src/ui/nav.h`, `src/ui/screen_home.c`, `src/main.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ir_decode_all`, `ir_capture_overruns`, `ir_trace_render` (Task 4), `ir_sender_send` (Task 2), `settings_carrier_hz` (Task 1), `ui_header/ui_square/toast_show/ui_modal_active` (Task 3), `st7796_blit_rect/st7796_flush_busy`, `PSRAM_BASE`, `ws2812_*`.
- Produces: `void screen_learn_create(void)`, `void screen_learn_poll(void)`, `void screen_learn_on_frame(const ir_frame_t *f)`; `void led_flash_init(void)`, `void led_flash(uint8_t r, uint8_t g, uint8_t b)`, `void led_flash_poll(void)`. Tasks 6 and 8 extend this same screen with SAVE and ASSIGN.

No host test (LVGL + hardware blit); test cycle = clean build + suite green; Task 12 verifies on the bench.

**Trace-blit strategy (read before coding):** LVGL renders through 10-line partial buffers and knows nothing about the trace rectangle. Any LVGL redraw of that area (screen creation, theme bg behind an invalidated label) erases the trace. So: (1) no LVGL widget overlaps the trace rect; (2) an `LV_EVENT_DRAW_POST_END` callback on the screen object marks the trace dirty whenever LVGL drew anything; (3) `screen_learn_poll()` re-blits when dirty, but only when no async flush is running (`st7796_flush_busy()` â€” the blit and LVGL share SPI1, single-owner invariant) and no modal is open (`ui_modal_active()` â€” a modal covers the trace rect, blitting over it would punch a hole in it). The screen object persists across nav switches, so the event callback is removed and re-added on every `screen_learn_create()`.

- [ ] **Step 1: Extend nav + home**

`src/ui/nav.h` â€” replace the enum line with:

```c
typedef enum {
    SCREEN_HOME = 0,
    SCREEN_BROWSER,
    SCREEN_LEARN,
    SCREEN_REMOTE,     // Task 9
    SCREEN_SETTINGS,   // Task 10
} app_screen_t;
```

Replace `src/ui/screen_home.c` with the 4-tile layout (REMOTES/SETTINGS stay disabled until Tasks 9/10):

```c
// src/ui/screen_home.c â€” landing screen: LEARN / BROWSE DB / REMOTES /
// SETTINGS. REMOTES and SETTINGS tiles enable in their own Plan 3 tasks.
#include "ui/screen_home.h"
#include "ui/nav.h"
#include "lvgl.h"

static void go_browser(lv_event_t *e) { (void)e; nav_request(SCREEN_BROWSER); }
static void go_learn(lv_event_t *e)   { (void)e; nav_request(SCREEN_LEARN); }

static lv_obj_t *tile(lv_obj_t *scr, int y, const char *txt,
                      lv_event_cb_t cb, bool enabled) {
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_size(b, 300, 60);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    if (!enabled) lv_obj_add_state(b, LV_STATE_DISABLED);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_center(l);
    return b;
}

void screen_home_create(void) {
    lv_obj_t *scr = lv_screen_active();
    tile(scr, 15,  "LEARN",     go_learn,   true);
    tile(scr, 90,  "BROWSE DB", go_browser, true);
    tile(scr, 165, "REMOTES",   NULL,       false);
    tile(scr, 240, "SETTINGS",  NULL,       false);
}
```

- [ ] **Step 2: Write led_flash**

Create `src/app/led_flash.h`:

```c
// src/app/led_flash.h â€” one-pixel WS2812 activity blip, polled (no IRQs).
#ifndef LED_FLASH_H
#define LED_FLASH_H
#include <stdint.h>
void led_flash_init(void);                        // claims pio1 SM0
void led_flash(uint8_t r, uint8_t g, uint8_t b);  // pixel 0 for ~80 ms
void led_flash_poll(void);                        // clears after the blip
#endif
```

Create `src/app/led_flash.c`:

```c
// src/app/led_flash.c
#include "app/led_flash.h"
#include "leds/ws2812_driver.h"
#include "pico/stdlib.h"

// Board contract (CLAUDE.md / wilibsp): 16x WS2812 chain on pio1, GPIO21.
#define WS2812_GPIO 21u

static bool s_lit;
static absolute_time_t s_off_at;

void led_flash_init(void) {
    ws2812_init(pio1, 0, WS2812_GPIO);
    ws2812_set_brightness(32);
    ws2812_clear();
    ws2812_show();
}

void led_flash(uint8_t r, uint8_t g, uint8_t b) {
    ws2812_set_pixel(0, (rgb_t){r, g, b});
    ws2812_show();
    s_lit = true;
    s_off_at = make_timeout_time_ms(80);
}

void led_flash_poll(void) {
    if (!s_lit || !time_reached(s_off_at)) return;
    ws2812_clear();
    ws2812_show();
    s_lit = false;
}
```

- [ ] **Step 3: Write the Learn screen**

Create `src/ui/screen_learn.h`:

```c
// src/ui/screen_learn.h â€” live capture: decode label, signal trace, replay.
#ifndef SCREEN_LEARN_H
#define SCREEN_LEARN_H
#include "ir_frame.h"
void screen_learn_create(void);
void screen_learn_poll(void);                     // trace blit + mount edges
void screen_learn_on_frame(const ir_frame_t *f);  // called from the main loop
#endif
```

Create `src/ui/screen_learn.c`:

```c
// src/ui/screen_learn.c â€” Learn: live decode + logic trace + replay.
// The trace framebuffer lives in PSRAM (first 128 KB of the map â€” nothing
// else uses PSRAM yet; the boot selftest scribbles the first 64 KB before
// the UI exists) and is blitted straight to the panel with st7796_blit_rect.
// See the plan's "trace-blit strategy" note for why the DRAW_POST_END hook
// and the two poll guards exist.
#include "ui/screen_learn.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "ir_trace.h"
#include "ir/ir_decode.h"
#include "ir/ir_capture.h"
#include "app/ir_sender.h"
#include "app/led_flash.h"
#include "app/settings.h"
#include "usb/usb_store.h"
#include "display/st7796.h"
#include "platform/psram.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define TRACE_X 10
#define TRACE_Y 116
#define TRACE_W 460
#define TRACE_H 80
// Wire-order (byte-swapped) RGB565: green 0x07E0 -> 0xE007 on the SPI bus.
#define TRACE_FG 0xE007u
#define TRACE_BG 0x0000u

static uint16_t *const s_fb = (uint16_t *)PSRAM_BASE;   // TRACE_W*TRACE_H px

static ir_frame_t   s_frame;      // last capture (static: 2 KB)
static ir_message_t s_msgs[4];
static uint32_t     s_nmsgs;
static bool         s_have;       // something has been captured
static bool         s_dirty;      // s_fb needs a (re)blit
static bool         s_saw_mounted;

static lv_obj_t *s_lbl_main;
static lv_obj_t *s_lbl_info;
static lv_obj_t *s_btn_tx;

static void on_back(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

static void on_draw_done(lv_event_t *e) { (void)e; s_dirty = true; }

static void buttons_update(void) {
    if (!s_btn_tx) return;
    if (s_have) lv_obj_remove_state(s_btn_tx, LV_STATE_DISABLED);
    else        lv_obj_add_state(s_btn_tx, LV_STATE_DISABLED);
}

static void labels_update(void) {
    char buf[96];
    if (!s_have) {
        lv_label_set_text(s_lbl_main, "Point a remote at the receiver");
        lv_label_set_text(s_lbl_info, "");
        return;
    }
    if (s_nmsgs) {
        int off = snprintf(buf, sizeof buf, "%s A:0x%lX C:0x%lX%s",
                           ir_protocol_name(s_msgs[0].protocol),
                           (unsigned long)s_msgs[0].address,
                           (unsigned long)s_msgs[0].command,
                           s_msgs[0].repeat ? " rpt" : "");
        if (s_nmsgs > 1 && off > 0 && (size_t)off < sizeof buf)
            snprintf(buf + off, sizeof buf - off, "  (+%lu more)",
                     (unsigned long)(s_nmsgs - 1));
        lv_label_set_text(s_lbl_main, buf);
    } else {
        lv_label_set_text(s_lbl_main, "RAW (no protocol match)");
    }
    uint64_t total = 0;
    for (uint32_t i = 0; i < s_frame.count; i++) total += s_frame.durs[i];
    snprintf(buf, sizeof buf, "%lu edges  |  %lu.%lu ms  |  ovr %lu%s",
             (unsigned long)s_frame.count,
             (unsigned long)(total / 1000),
             (unsigned long)((total % 1000) / 100),
             (unsigned long)ir_capture_overruns(),
             s_frame.overflow ? "  |  OVERFLOW" : "");
    lv_label_set_text(s_lbl_info, buf);
}

void screen_learn_on_frame(const ir_frame_t *f) {
    s_frame = *f;
    s_nmsgs = ir_decode_all(s_frame.durs, s_frame.count, s_msgs, 4);
    s_have = true;
    led_flash(0, 64, 0);
    labels_update();
    buttons_update();
    ir_trace_render(s_frame.durs, s_frame.count, s_fb, TRACE_W, TRACE_H,
                    TRACE_FG, TRACE_BG);
    s_dirty = true;
    // Raw dump: golden-fixture source for the host tests (Task 12) â€” copy
    // these lines from the RTT log into tests/test_ir_golden.c.
    DIAG("learn: raw n=%lu\n", (unsigned long)s_frame.count);
    for (uint32_t i = 0; i < s_frame.count; i += 8) {
        DIAG("learn:");
        for (uint32_t j = i; j < i + 8 && j < s_frame.count; j++)
            DIAG(" %lu,", (unsigned long)s_frame.durs[j]);
        DIAG("\n");
    }
}

static void on_tx(lv_event_t *e) {
    (void)e;
    if (!s_have) return;
    // Replay exactly what we heard (frequency 0 -> settings carrier). The
    // receiver hears our own LED, so the replay re-captures itself â€” a free
    // loopback check, same as the boot selftest.
    static ir_file_entry_t entry;              // 2.3 KB: keep off the stack
    memset(&entry, 0, sizeof entry);
    entry.is_raw = true;
    strcpy(entry.name, "replay");
    entry.timing_count = s_frame.count;
    memcpy(entry.timings, s_frame.durs, s_frame.count * sizeof entry.timings[0]);
    bool ok = ir_sender_send(&entry);
    if (ok) led_flash(64, 0, 0);
    toast_show(ok ? "Replaying" : "TX busy");
}

// Bottom action row: Task 5 places TX (center); Task 6 adds SAVE (left),
// Task 8 adds ASSIGN (right).
static lv_obj_t *action_button(lv_obj_t *scr, lv_align_t align,
                               const char *txt, lv_event_cb_t cb) {
    lv_obj_t *b = lv_button_create(scr);
    ui_square(b);
    lv_obj_set_size(b, 140, 50);
    lv_obj_align(b, align, 0, -10);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_center(l);
    return b;
}

void screen_learn_create(void) {
    lv_obj_t *scr = lv_screen_active();
    // The screen object persists across nav switches â€” never stack the hook.
    lv_obj_remove_event_cb(scr, on_draw_done);
    lv_obj_add_event_cb(scr, on_draw_done, LV_EVENT_DRAW_POST_END, NULL);

    ui_header(scr, "Learn", on_back);
    s_lbl_main = lv_label_create(scr);
    lv_obj_set_style_text_font(s_lbl_main, &lv_font_montserrat_20, 0);
    lv_obj_set_width(s_lbl_main, 460);
    lv_label_set_long_mode(s_lbl_main, LV_LABEL_LONG_DOT);
    lv_obj_align(s_lbl_main, LV_ALIGN_TOP_MID, 0, 56);
    s_lbl_info = lv_label_create(scr);
    lv_obj_align(s_lbl_info, LV_ALIGN_TOP_MID, 0, 88);
    s_btn_tx = action_button(scr, LV_ALIGN_BOTTOM_MID, "TX", on_tx);

    s_saw_mounted = usb_store_mounted();
    labels_update();
    buttons_update();
    ir_trace_render(s_have ? s_frame.durs : 0, s_have ? s_frame.count : 0,
                    s_fb, TRACE_W, TRACE_H, TRACE_FG, TRACE_BG);
    s_dirty = true;
}

void screen_learn_poll(void) {
    bool m = usb_store_mounted();
    if (m != s_saw_mounted) { s_saw_mounted = m; buttons_update(); }
    if (s_dirty && !ui_modal_active() && !st7796_flush_busy()) {
        st7796_blit_rect(TRACE_X, TRACE_Y, TRACE_X + TRACE_W - 1,
                         TRACE_Y + TRACE_H - 1, s_fb);
        s_dirty = false;
    }
}
```

- [ ] **Step 4: Wire main.c**

In `src/main.c`:
1. Add includes: `#include "ui/screen_learn.h"`, `#include "app/led_flash.h"`.
2. After `usb_store_init();` add `led_flash_init();`.
3. Replace the nav-switch block with:

```c
        app_screen_t want;
        if (nav_take_request(&want) && want != nav_current()) {
            lv_obj_clean(lv_screen_active());
            switch (want) {
            case SCREEN_BROWSER: screen_browser_create(); break;
            case SCREEN_LEARN:   screen_learn_create();   break;
            default:             screen_home_create();    want = SCREEN_HOME; break;
            }
            nav_set_current(want);
        }
        if (nav_current() == SCREEN_BROWSER) screen_browser_poll();
        if (nav_current() == SCREEN_LEARN)   screen_learn_poll();
```

4. In the capture block, route frames to the Learn screen before the DIAG (keep the DIAG â€” it's the live RTT decode log):

```c
        if (ir_capture_poll(&frame)) {
            if (nav_current() == SCREEN_LEARN) screen_learn_on_frame(&frame);
            ...existing DIAG block unchanged...
        }
```

5. Add `led_flash_poll();` next to `ir_sender_poll();` in the loop.

Add `src/ui/screen_learn.c` and `src/app/led_flash.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 5: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean, note the reported RAM usage.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 6: Commit**

```bash
git add src/ui src/app src/main.c CMakeLists.txt
git commit -m "feat: Learn screen - live decode, PSRAM trace blit, replay, LED blip"
```

---

### Task 6: SAVE to 0:/learned.ir with the ambiguity pick-one dialog

**Files:**
- Create: `src/db/ir_file_write.h`, `src/db/ir_file_write.c`
- Modify: `src/ui/screen_learn.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ir_file_format_header/ir_file_format_entry` (Plan 2 writer â€” already host-tested), `db_buttons_list` (auto-numbering), `ui_modal_open/close` (Task 3).
- Produces: `bool ir_file_append(const char *path, const ir_file_entry_t *e)` â€” Task 7's `remote_store_append` reuses it. Inside screen_learn: `entry_pick(done)` + `build_entry(pick, out)` â€” Task 8's ASSIGN flow reuses both.

The pure formatting layer was fully host-tested in Plan 2 (`test_ir_file`); this task adds only FatFs glue + UI, so the test cycle is build + suite green + Task 12 bench verification.

- [ ] **Step 1: Write ir_file_append**

Create `src/db/ir_file_write.h`:

```c
// src/db/ir_file_write.h â€” append entries to a .ir file (FatFs-backed).
#ifndef IR_FILE_WRITE_H
#define IR_FILE_WRITE_H
#include "ir_file.h"
// Append one entry, creating the file (with the Flipper header) when absent
// or empty. False on IO error or an unrepresentable entry. The formatter
// emits a "#" separator line before each entry (parser treats it as a
// comment), so appended files stay Flipper-round-trippable.
bool ir_file_append(const char *path, const ir_file_entry_t *e);
#endif
```

Create `src/db/ir_file_write.c`:

```c
// src/db/ir_file_write.c
#include "ir_file_write.h"
#include "ff.h"

// Big enough for a raw entry with 512 timings (~5.6 KB formatted). Static:
// the main stack is 2 KB. Not reentrant (single main loop, like db_index).
static char s_buf[8192];

bool ir_file_append(const char *path, const ir_file_entry_t *e) {
    FIL f;
    if (f_open(&f, path, FA_WRITE | FA_OPEN_APPEND) != FR_OK) return false;
    bool ok = true;
    UINT bw;
    if (f_size(&f) == 0) {
        uint32_t n = ir_file_format_header(s_buf, sizeof s_buf);
        ok = n && f_write(&f, s_buf, n, &bw) == FR_OK && bw == n;
    }
    if (ok) {
        uint32_t n = ir_file_format_entry(e, s_buf, sizeof s_buf);
        ok = n && f_write(&f, s_buf, n, &bw) == FR_OK && bw == n;
    }
    f_close(&f);
    return ok;
}
```

Add `src/db/ir_file_write.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 2: Add SAVE to the Learn screen**

In `src/ui/screen_learn.c`, add includes `#include "ir_file_write.h"` and `#include "db/db_index.h"`, a `static lv_obj_t *s_btn_save;` next to `s_btn_tx`, and this block (above `screen_learn_create`):

```c
/* ---- SAVE / entry building ---- */
#define LEARNED_PATH "0:/learned.ir"

// Build the entry to persist. pick = the decode to save, NULL = RAW.
static void build_entry(const ir_message_t *pick, ir_file_entry_t *out) {
    static db_buttons_t btns;                 // 2.1 KB scratch, off-stack
    memset(out, 0, sizeof *out);
    uint32_t seq = db_buttons_list(LEARNED_PATH, &btns) ? btns.count + 1 : 1;
    snprintf(out->name, sizeof out->name, "Learn_%02lu", (unsigned long)seq);
    if (pick) {
        out->is_raw = false;
        out->msg = *pick;
    } else {
        out->is_raw = true;
        out->frequency = settings_carrier_hz();   // TSOP: carrier is assumed
        out->timing_count = s_frame.count;
        memcpy(out->timings, s_frame.durs,
               s_frame.count * sizeof out->timings[0]);
    }
}

// Generic "which interpretation?" step: exactly one strict decode goes
// straight through; several open the pick-one dialog (spec section 8, with
// RAW always offered); none means RAW. Task 8's ASSIGN reuses this.
static void (*s_pick_done)(const ir_message_t *pick);
static lv_obj_t *s_chooser;

static void chooser_close(void) {
    if (s_chooser) { ui_modal_close(s_chooser); s_chooser = NULL; }
}

static void on_choose(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    chooser_close();
    if (s_pick_done) s_pick_done(i < s_nmsgs ? &s_msgs[i] : NULL);
}

static void on_choose_cancel(lv_event_t *e) { (void)e; chooser_close(); }

static void chooser_open(void) {
    s_chooser = ui_modal_open(300, 300);
    lv_obj_t *lbl = lv_label_create(s_chooser);
    lv_label_set_text(lbl, "Save as:");
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 0);
    for (uint32_t i = 0; i <= s_nmsgs; i++) {          // +1 trailing RAW row
        lv_obj_t *b = lv_button_create(s_chooser);
        ui_square(b);
        lv_obj_set_size(b, 220, 34);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 26 + (int)i * 40);
        lv_obj_add_event_cb(b, on_choose, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, i < s_nmsgs
                                 ? ir_protocol_name(s_msgs[i].protocol)
                                 : "RAW");
        lv_obj_center(l);
    }
    lv_obj_t *c = lv_button_create(s_chooser);
    ui_square(c);
    lv_obj_set_size(c, 220, 34);
    lv_obj_align(c, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(c, on_choose_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(c);
    lv_label_set_text(cl, "Cancel");
    lv_obj_center(cl);
}

static void entry_pick(void (*done)(const ir_message_t *)) {
    s_pick_done = done;
    if (s_nmsgs > 1) chooser_open();
    else done(s_nmsgs ? &s_msgs[0] : NULL);
}

static void save_commit(const ir_message_t *pick) {
    static ir_file_entry_t entry;
    build_entry(pick, &entry);
    bool ok = ir_file_append(LEARNED_PATH, &entry);
    char msg[64];
    snprintf(msg, sizeof msg, "%s  %s", ok ? "Saved" : "Save failed", entry.name);
    toast_show(msg);
    DIAG("learn: save [%s] %s\n", entry.name, ok ? "ok" : "FAIL");
}

static void on_save(lv_event_t *e) {
    (void)e;
    if (!s_have || !usb_store_mounted()) return;
    entry_pick(save_commit);
}
```

Then wire it in:
1. In `screen_learn_create()`, after the TX button: `s_btn_save = action_button(scr, LV_ALIGN_BOTTOM_LEFT, "SAVE", on_save);` then adjust its x inset with `lv_obj_align(s_btn_save, LV_ALIGN_BOTTOM_LEFT, 10, -10);`.
2. In `buttons_update()`, add: SAVE is enabled only when `s_have && usb_store_mounted()` (same add/remove `LV_STATE_DISABLED` pattern as TX).
3. In `screen_learn_create()`, reset `s_chooser = NULL;` (the previous screen instance's modal died with the screen clean).

- [ ] **Step 3: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 4: Commit**

```bash
git add src/db/ir_file_write.h src/db/ir_file_write.c src/ui/screen_learn.c CMakeLists.txt
git commit -m "feat: Learn SAVE - append to 0:/learned.ir with ambiguity pick-one dialog"
```

---

### Task 7: remote_model (pure stream-rewrite) + remote_store (FatFs)

**Files:**
- Create: `src/remote/remote_model.h`, `src/remote/remote_model.c`, `src/remote/remote_store.h`, `src/remote/remote_store.c`
- Create: `tests/test_remote_model.c`
- Modify: `src/db/db_sort.h`, `src/db/db_sort.c` (export `db_ci_cmp`), `tests/test_db_sort.c`, `tests/CMakeLists.txt`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ir_file_parser_*`, `ir_file_format_*` (Plan 2), `ir_file_append` (Task 6), FatFs.
- Produces: `remote_op_t {REMOTE_OP_DELETE, REMOTE_OP_RENAME, REMOTE_OP_REPLACE}`; `int remote_rewrite(remote_gets_fn, void*, remote_puts_fn, void*, remote_op_t, uint32_t index, const char *newname, const ir_file_entry_t *repl)`; `bool remote_store_list(remote_list_t*)`, `bool remote_store_create(const char *name, char *path_out, uint32_t path_max)`, `bool remote_store_append(const char*, const ir_file_entry_t*)`, `bool remote_store_modify(const char*, remote_op_t, uint32_t, const char*, const ir_file_entry_t*)`, `void remote_store_path(const char *file, char *out, uint32_t max)`, `remote_list_t` (â‰¤16 names), `REMOTE_DIR`/`REMOTE_NAME_MAX`; `int db_ci_cmp(const char*, const char*)` â€” Tasks 8/9 build every remote UI flow on these.

Design note (locks in spec Â§11's open question): a remote IS a `.ir` file â€” nothing else. Entry order = button order = grid order. Rename/delete/reassign are a streamed readâ†’rewrite through a temp file (`0:/remotes/~tmp.ir` swap), holding exactly one entry in RAM at a time, because a whole remote (up to 64 entries Ã— 2.3 KB) can't live in SRAM. Unsupported/malformed entries are dropped during a rewrite â€” acceptable because rewrites only touch files under `0:/remotes/`, which only our own writer produces.

- [ ] **Step 1: Export db_ci_cmp**

In `src/db/db_sort.h`, add above `db_entry_cmp`:

```c
int  db_ci_cmp(const char *a, const char *b);     // case-insensitive strcmp
```

In `src/db/db_sort.c`, extract the existing case-insensitive comparison loop from `db_entry_cmp` into a public `db_ci_cmp(const char *a, const char *b)` and make `db_entry_cmp` call it (behavior identical: dirs first, then `db_ci_cmp` on names).

Append to `tests/test_db_sort.c` before `TEST_RETURN()`:

```c
    ASSERT_TRUE(db_ci_cmp("alpha", "ALPHA") == 0);
    ASSERT_TRUE(db_ci_cmp("alpha", "beta") < 0);
    ASSERT_TRUE(db_ci_cmp("Gamma", "beta") > 0);
```

Run: `powershell -File tools/test.ps1` â€” expected: all green (pure refactor).

- [ ] **Step 2: Write the failing remote_model test**

Create `tests/test_remote_model.c`:

```c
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
    char line[512];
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

    TEST_RETURN();
}
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(test_remote_model test_remote_model.c ${SRC}/remote/remote_model.c
    ${SRC}/db/ir_file.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_remote_model PRIVATE ${SRC}/remote ${SRC}/db ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME remote_model COMMAND test_remote_model)
```

- [ ] **Step 3: Run to verify it fails**

Run: `powershell -File tools/test.ps1`
Expected: FAIL â€” `remote_model.h: No such file or directory`.

- [ ] **Step 4: Write remote_model**

Create `src/remote/remote_model.h`:

```c
// src/remote/remote_model.h â€” stream-rewrite of a remote's .ir file (pure).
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
// applying `op` at valid-entry index `index` (0-based â€” the same ordering
// db_buttons_list reports). RENAME uses newname (truncated to fit); REPLACE
// writes repl's code under the original entry's name (a reassigned button
// keeps its label). Unsupported/malformed source entries are dropped â€”
// remotes only ever contain what our writer produced. Returns the number of
// entries written, or -1 on a write error. Not reentrant (static buffers).
int remote_rewrite(remote_gets_fn gets_fn, void *gctx,
                   remote_puts_fn puts_fn, void *pctx,
                   remote_op_t op, uint32_t index, const char *newname,
                   const ir_file_entry_t *repl);
#endif
```

Create `src/remote/remote_model.c`:

```c
// src/remote/remote_model.c
#include "remote_model.h"
#include <string.h>

// A 512-timing raw data line is ~3.5 KB; our own writer's longest entry fits
// these with room to spare. Static (main stack is 2 KB), not reentrant.
static char s_line[8192];
static char s_fmt[8192];
static ir_file_parser_t s_parser;
static ir_file_entry_t  s_entry;
static ir_file_entry_t  s_repl;

static bool emit(const ir_file_entry_t *e, remote_puts_fn puts_fn, void *pctx) {
    uint32_t n = ir_file_format_entry(e, s_fmt, sizeof s_fmt);
    return n && puts_fn(s_fmt, pctx);
}

int remote_rewrite(remote_gets_fn gets_fn, void *gctx,
                   remote_puts_fn puts_fn, void *pctx,
                   remote_op_t op, uint32_t index, const char *newname,
                   const ir_file_entry_t *repl) {
    ir_file_parser_init(&s_parser);
    if (!ir_file_format_header(s_fmt, sizeof s_fmt) || !puts_fn(s_fmt, pctx))
        return -1;
    int written = 0;
    uint32_t idx = 0;
    bool more = true;
    while (more) {
        bool have;
        if (gets_fn(s_line, sizeof s_line, gctx)) {
            have = ir_file_parser_line(&s_parser, s_line, &s_entry);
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
            } else {                       // REMOTE_OP_REPLACE
                s_repl = *repl;
                memcpy(s_repl.name, s_entry.name, IR_FILE_MAX_NAME);
                e = &s_repl;
            }
        }
        idx++;
        if (!e) continue;
        if (!emit(e, puts_fn, pctx)) return -1;
        written++;
    }
    return written;
}
```

- [ ] **Step 5: Run to verify it passes**

Run: `powershell -File tools/test.ps1` â€” expected: all green including `remote_model`.

- [ ] **Step 6: Write remote_store (FatFs)**

Create `src/remote/remote_store.h`:

```c
// src/remote/remote_store.h â€” remotes as .ir files under 0:/remotes (FatFs).
#ifndef REMOTE_STORE_H
#define REMOTE_STORE_H
#include "remote_model.h"

#define REMOTE_DIR      "0:/remotes"
#define REMOTE_LIST_MAX 16u
#define REMOTE_NAME_MAX 24u   // user-typed remote name (filename stem)

typedef struct {
    char names[REMOTE_LIST_MAX][REMOTE_NAME_MAX + 8];  // stem + ".ir" + NUL
    uint32_t count;
} remote_list_t;

bool remote_store_list(remote_list_t *out);   // sorted case-insensitively;
                                              // true with count 0 = no dir yet
// "Living Room" -> creates 0:/remotes/Living Room.ir (header only) and puts
// the full path in path_out. False: already exists / bad name / IO error.
bool remote_store_create(const char *name, char *path_out, uint32_t path_max);
bool remote_store_append(const char *path, const ir_file_entry_t *e);
bool remote_store_modify(const char *path, remote_op_t op, uint32_t index,
                         const char *newname, const ir_file_entry_t *repl);
void remote_store_path(const char *file, char *out, uint32_t max);
#endif
```

Create `src/remote/remote_store.c`:

```c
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
    FRESULT fr = f_mkdir(REMOTE_DIR);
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
    // holds every entry â€” recoverable by hand, never silent data loss.
    if (f_unlink(path) != FR_OK) { f_unlink(REMOTE_TMP); return false; }
    // FatFs f_rename: the new name must not repeat the drive prefix.
    return f_rename(REMOTE_TMP, path + 2) == FR_OK;
}
```

Add to the firmware source list in `CMakeLists.txt`:

```cmake
    src/remote/remote_model.c
    src/remote/remote_store.c
```

- [ ] **Step 7: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 8: Commit**

```bash
git add src/remote src/db/db_sort.h src/db/db_sort.c tests CMakeLists.txt
git commit -m "feat: remote model - pure .ir stream-rewrite + FatFs store with temp-file swap"
```

---

### Task 8: Assign flows â€” name_input, remote_picker, browser long-press, Learn ASSIGN

**Files:**
- Create: `src/ui/name_input.h`, `src/ui/name_input.c`, `src/ui/remote_picker.h`, `src/ui/remote_picker.c`
- Modify: `src/ui/screen_browser.c`, `src/ui/screen_learn.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ui_modal_open/close`, `toast_show` (Task 3), `remote_store_list/create/append/path` (Task 7), `entry_pick`/`build_entry` (Task 6, inside screen_learn), LVGL keyboard/textarea.
- Produces: `void name_input_open(const char *title, uint32_t max_len, name_input_cb cb, void *user)` with `typedef void (*name_input_cb)(const char *name, void *user)` (name is NULL on cancel); `void remote_picker_open(remote_picker_cb cb, void *user)` with `typedef void (*remote_picker_cb)(const char *path, void *user)` (path is NULL on cancel) â€” Task 9 reuses both.

LVGL event nuance that matters here: `LV_EVENT_CLICKED` fires on release even after a long press. Rows that carry both a tap action and a long-press action must use `LV_EVENT_SHORT_CLICKED` for the tap and `LV_EVENT_LONG_PRESSED` for the hold.

No host test (LVGL); test cycle = build + suite green + Task 12 bench.

- [ ] **Step 1: Write name_input**

Create `src/ui/name_input.h`:

```c
// src/ui/name_input.h â€” modal one-line text entry (textarea + lv_keyboard).
#ifndef NAME_INPUT_H
#define NAME_INPUT_H
#include <stdint.h>
typedef void (*name_input_cb)(const char *name, void *user); // NULL = cancelled
void name_input_open(const char *title, uint32_t max_len,
                     name_input_cb cb, void *user);
#endif
```

Create `src/ui/name_input.c`:

```c
// src/ui/name_input.c
#include "name_input.h"
#include "ui_common.h"
#include "lvgl.h"
#include <string.h>

static lv_obj_t     *s_panel;
static lv_obj_t     *s_ta;
static name_input_cb s_cb;
static void         *s_user;

static void finish(const char *name) {
    // Copy before closing: the textarea's text dies with the modal.
    char buf[64];
    if (name) {
        strncpy(buf, name, sizeof buf - 1);
        buf[sizeof buf - 1] = 0;
    }
    name_input_cb cb = s_cb;
    void *user = s_user;
    s_cb = 0;
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    if (cb) cb(name ? buf : 0, user);
}

static void on_kb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        const char *txt = lv_textarea_get_text(s_ta);
        if (txt && txt[0]) finish(txt);       // empty name: stay open
    } else if (code == LV_EVENT_CANCEL) {
        finish(0);
    }
}

void name_input_open(const char *title, uint32_t max_len,
                     name_input_cb cb, void *user) {
    s_cb = cb;
    s_user = user;
    s_panel = ui_modal_open(460, 300);
    lv_obj_t *lbl = lv_label_create(s_panel);
    lv_label_set_text(lbl, title);
    lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_ta = lv_textarea_create(s_panel);
    ui_square(s_ta);
    lv_textarea_set_one_line(s_ta, true);
    lv_textarea_set_max_length(s_ta, max_len);
    lv_textarea_set_accepted_chars(s_ta,
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_- ");
    lv_obj_set_width(s_ta, 420);
    lv_obj_align(s_ta, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *kb = lv_keyboard_create(s_panel);
    ui_square(kb);
    lv_obj_set_size(kb, 430, 170);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, s_ta);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_READY, NULL);   // checkmark
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_CANCEL, NULL);  // close key
}
```

- [ ] **Step 2: Write remote_picker**

Create `src/ui/remote_picker.h`:

```c
// src/ui/remote_picker.h â€” modal "assign to which remote?" chooser.
// Lists 0:/remotes plus a NEW REMOTE row (which chains into name_input).
#ifndef REMOTE_PICKER_H
#define REMOTE_PICKER_H
typedef void (*remote_picker_cb)(const char *path, void *user); // NULL = cancelled
void remote_picker_open(remote_picker_cb cb, void *user);
#endif
```

Create `src/ui/remote_picker.c`:

```c
// src/ui/remote_picker.c
#include "remote_picker.h"
#include "ui_common.h"
#include "name_input.h"
#include "remote/remote_store.h"
#include "lvgl.h"

static lv_obj_t        *s_panel;
static remote_picker_cb s_cb;
static void            *s_user;
static remote_list_t    s_remotes;
static char             s_path[64];

static void finish(const char *path) {
    remote_picker_cb cb = s_cb;
    void *user = s_user;
    s_cb = 0;
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    if (cb) cb(path, user);
}

static void on_cancel(lv_event_t *e) { (void)e; finish(0); }

static void on_pick(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_remotes.count) return;
    remote_store_path(s_remotes.names[i], s_path, sizeof s_path);
    finish(s_path);
}

static void on_new_name(const char *name, void *user) {
    (void)user;
    if (!name) { finish(0); return; }
    if (remote_store_create(name, s_path, sizeof s_path)) {
        finish(s_path);
    } else {
        toast_show("Create failed");
        finish(0);
    }
}

static void on_new(lv_event_t *e) {
    (void)e;
    // Swap modals: close the picker, let name_input finish the job.
    if (s_panel) { ui_modal_close(s_panel); s_panel = 0; }
    name_input_open("New remote name", REMOTE_NAME_MAX, on_new_name, 0);
}

void remote_picker_open(remote_picker_cb cb, void *user) {
    s_cb = cb;
    s_user = user;
    if (!remote_store_list(&s_remotes)) s_remotes.count = 0;
    s_panel = ui_modal_open(320, 300);
    lv_obj_t *lbl = lv_label_create(s_panel);
    lv_label_set_text(lbl, "Assign to remote:");
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *list = lv_list_create(s_panel);
    ui_square(list);
    lv_obj_set_size(list, 290, 240);
    lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, 0);
    for (uint32_t i = 0; i < s_remotes.count; i++) {
        lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_FILE, s_remotes.names[i]);
        lv_obj_add_event_cb(b, on_pick, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }
    lv_obj_t *n = lv_list_add_button(list, LV_SYMBOL_PLUS, "NEW REMOTE");
    lv_obj_add_event_cb(n, on_new, LV_EVENT_CLICKED, NULL);
    lv_obj_t *c = lv_list_add_button(list, LV_SYMBOL_CLOSE, "Cancel");
    lv_obj_add_event_cb(c, on_cancel, LV_EVENT_CLICKED, NULL);
}
```

Add `src/ui/name_input.c` and `src/ui/remote_picker.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 3: Browser long-press = assign**

In `src/ui/screen_browser.c`:
1. Add `#include "ui/remote_picker.h"` and `#include "remote/remote_store.h"`.
2. In the buttons-mode loop in `rebuild()`, change the tap event to `LV_EVENT_SHORT_CLICKED` and register the long-press handler on the same row:

```c
            lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_PLAY, s_btns.names[i]);
            lv_obj_add_event_cb(b, on_button, LV_EVENT_SHORT_CLICKED,
                                (void *)(uintptr_t)i);
            lv_obj_add_event_cb(b, on_button_long, LV_EVENT_LONG_PRESSED,
                                (void *)(uintptr_t)i);
```

3. Add the handlers above `rebuild()`:

```c
// Long-press a code row: append it to a remote picked from the modal.
// (Task 9 adds the targeted assign-mode branch for the Remote screen's
// ADD/REASSIGN flows on top of this.)
static void picker_done(const char *path, void *user) {
    (void)user;
    if (!path) return;
    bool ok = remote_store_append(path, &s_entry);
    toast_show(ok ? "Assigned" : "Assign failed");
    DIAG("browser: assign [%s] -> %s %s\n", s_entry.name, path,
         ok ? "ok" : "FAIL");
}

static void on_button_long(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (!db_button_load(s_file, i, &s_entry)) {
        toast_show("Read failed");
        return;
    }
    remote_picker_open(picker_done, 0);
}
```

- [ ] **Step 4: Learn ASSIGN**

In `src/ui/screen_learn.c`:
1. Add includes `#include "ui/name_input.h"` and `#include "ui/remote_picker.h"`; add `static lv_obj_t *s_btn_assign;` next to the other buttons.
2. Add the flow (below `save_commit`); it chains Task 6's `entry_pick` â†’ button name â†’ remote pick â†’ append:

```c
/* ---- ASSIGN: pick interpretation -> name the button -> pick a remote ---- */
static ir_file_entry_t s_assign_entry;         // pending across the modals

static void assign_picker_done(const char *path, void *user) {
    (void)user;
    if (!path) return;
    bool ok = remote_store_append(path, &s_assign_entry);
    toast_show(ok ? "Assigned" : "Assign failed");
    DIAG("learn: assign [%s] -> %s %s\n", s_assign_entry.name, path,
         ok ? "ok" : "FAIL");
}

static void assign_name_done(const char *name, void *user) {
    (void)user;
    if (!name) return;
    strncpy(s_assign_entry.name, name, IR_FILE_MAX_NAME - 1);
    s_assign_entry.name[IR_FILE_MAX_NAME - 1] = 0;
    remote_picker_open(assign_picker_done, 0);
}

static void assign_commit(const ir_message_t *pick) {
    build_entry(pick, &s_assign_entry);
    name_input_open("Button name", IR_FILE_MAX_NAME - 1, assign_name_done, 0);
}

static void on_assign(lv_event_t *e) {
    (void)e;
    if (!s_have || !usb_store_mounted()) return;
    entry_pick(assign_commit);
}
```

3. In `screen_learn_create()`: `s_btn_assign = action_button(scr, LV_ALIGN_BOTTOM_RIGHT, "ASSIGN", on_assign);` then `lv_obj_align(s_btn_assign, LV_ALIGN_BOTTOM_RIGHT, -10, -10);`.
4. In `buttons_update()`: ASSIGN follows the same rule as SAVE (`s_have && usb_store_mounted()`).

- [ ] **Step 5: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 6: Commit**

```bash
git add src/ui CMakeLists.txt
git commit -m "feat: assign flows - keyboard input, remote picker, browser long-press, Learn ASSIGN"
```

---

### Task 9: Remote screen â€” grid UI, play/edit modes, targeted assign

**Files:**
- Create: `src/ui/screen_remote.h`, `src/ui/screen_remote.c`, `src/app/assign.h`, `src/app/assign.c`
- Modify: `src/ui/screen_browser.c`, `src/ui/screen_home.c`, `src/main.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: everything from Tasks 2â€“8 (`ir_sender_send`, `ui_*`, `name_input_open`, `remote_store_*`, `db_buttons_list/db_button_load`).
- Produces: `void screen_remote_create(void)`, `void screen_remote_poll(void)`; `assign_mode_t {ASSIGN_NONE, ASSIGN_APPEND, ASSIGN_REPLACE}`, `void assign_set(assign_mode_t, const char *remote_path, uint32_t index)`, `assign_mode_t assign_mode(void)`, `void assign_clear(void)`, `bool assign_commit_entry(const ir_file_entry_t *e)`.

UX contract: the remote list view shows remotes + NEW REMOTE. Opening one shows a 4Ã—3 button grid (entry order = grid order, MORE pages past 12). Play mode: tap = transmit. EDIT toggles edit mode: tapping a button opens RENAME / REASSIGN / DELETE / CANCEL; ADD appears in the bottom bar. ADD and REASSIGN park a pending target in `assign` and jump to the DB browser, where a long-press commits it and returns here (spec Â§7's assign-from-DB flow).

- [ ] **Step 1: Write the assign target module**

Create `src/app/assign.h`:

```c
// src/app/assign.h â€” pending assign-to-remote target. Set by the Remote
// screen's ADD/REASSIGN, consumed by the DB browser's long-press.
#ifndef APP_ASSIGN_H
#define APP_ASSIGN_H
#include "ir_file.h"

typedef enum { ASSIGN_NONE = 0, ASSIGN_APPEND, ASSIGN_REPLACE } assign_mode_t;

void assign_set(assign_mode_t mode, const char *remote_path, uint32_t index);
assign_mode_t assign_mode(void);
void assign_clear(void);
// Complete the pending assignment with e; clears the target on success.
bool assign_commit_entry(const ir_file_entry_t *e);
#endif
```

Create `src/app/assign.c`:

```c
// src/app/assign.c
#include "app/assign.h"
#include "remote/remote_store.h"
#include <string.h>

static assign_mode_t s_mode;
static char          s_path[64];
static uint32_t      s_index;

void assign_set(assign_mode_t mode, const char *remote_path, uint32_t index) {
    s_mode = mode;
    s_index = index;
    strncpy(s_path, remote_path, sizeof s_path - 1);
    s_path[sizeof s_path - 1] = 0;
}

assign_mode_t assign_mode(void) { return s_mode; }
void assign_clear(void)         { s_mode = ASSIGN_NONE; }

bool assign_commit_entry(const ir_file_entry_t *e) {
    bool ok = false;
    if (s_mode == ASSIGN_APPEND)
        ok = remote_store_append(s_path, e);
    else if (s_mode == ASSIGN_REPLACE)
        ok = remote_store_modify(s_path, REMOTE_OP_REPLACE, s_index, 0, e);
    if (ok) s_mode = ASSIGN_NONE;
    return ok;
}
```

- [ ] **Step 2: Write the Remote screen**

Create `src/ui/screen_remote.h`:

```c
// src/ui/screen_remote.h â€” universal remotes: list view + 4x3 button grid.
#ifndef SCREEN_REMOTE_H
#define SCREEN_REMOTE_H
void screen_remote_create(void);
void screen_remote_poll(void);
#endif
```

Create `src/ui/screen_remote.c`:

```c
// src/ui/screen_remote.c â€” universal remotes. A remote is a plain .ir file
// in 0:/remotes; entry order = grid order (left-to-right, top-to-bottom,
// 12 per page) â€” no layout sidecar. Play mode taps transmit; EDIT mode
// taps open rename/reassign/delete; ADD and REASSIGN park a target in
// app/assign and ride the DB browser's long-press.
#include "ui/screen_remote.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "ui/name_input.h"
#include "app/ir_sender.h"
#include "app/assign.h"
#include "app/led_flash.h"
#include "remote/remote_store.h"
#include "db/db_index.h"
#include "usb/usb_store.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define GRID_COLS 4
#define GRID_ROWS 3
#define GRID_PAGE (GRID_COLS * GRID_ROWS)

static bool     s_grid_mode;      // false = remote list, true = button grid
static bool     s_edit;
static uint32_t s_page;
static char     s_rpath[64];
static char     s_rname[REMOTE_NAME_MAX + 8];
static remote_list_t    s_remotes;
static db_buttons_t     s_btns;    // 2.1 KB
static ir_file_entry_t  s_entry;   // 2.3 KB send scratch
static bool     s_was_mounted;
static uint32_t s_sel;             // grid index for the edit-action modal
static lv_obj_t *s_action;

static void rebuild(void);

static void on_back(lv_event_t *e) {
    (void)e;
    if (s_grid_mode) {
        s_grid_mode = false;
        s_edit = false;
        s_page = 0;
        rebuild();
    } else {
        nav_request(SCREEN_HOME);
    }
}

/* ---- list view ---- */
static void on_open(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_remotes.count) return;
    strcpy(s_rname, s_remotes.names[i]);
    remote_store_path(s_rname, s_rpath, sizeof s_rpath);
    s_grid_mode = true;
    s_edit = false;
    s_page = 0;
    rebuild();
}

static void on_new_name(const char *name, void *user) {
    (void)user;
    if (!name) return;
    if (remote_store_create(name, s_rpath, sizeof s_rpath)) {
        snprintf(s_rname, sizeof s_rname, "%s.ir", name);
        s_grid_mode = true;
        s_edit = true;                 // a fresh remote is empty: start in edit
        s_page = 0;
        rebuild();
    } else {
        toast_show("Create failed");
    }
}

static void on_new(lv_event_t *e) {
    (void)e;
    name_input_open("New remote name", REMOTE_NAME_MAX, on_new_name, 0);
}

/* ---- grid view ---- */
static void send_button(uint32_t idx) {
    if (!db_button_load(s_rpath, idx, &s_entry)) {
        toast_show("Read failed");
        return;
    }
    bool ok = ir_sender_send(&s_entry);
    if (ok) led_flash(64, 0, 0);
    char msg[48];
    snprintf(msg, sizeof msg, "%s  %s", ok ? "Sent" : "Send failed", s_entry.name);
    toast_show(msg);
    DIAG("remote: send [%s] %s\n", s_entry.name, ok ? "ok" : "busy/fail");
}

static void on_rename_name(const char *name, void *user) {
    (void)user;
    if (!name) return;
    bool ok = remote_store_modify(s_rpath, REMOTE_OP_RENAME, s_sel, name, 0);
    toast_show(ok ? "Renamed" : "Rename failed");
    rebuild();
}

static void action_close(void) {
    if (s_action) { ui_modal_close(s_action); s_action = NULL; }
}

static void on_action(lv_event_t *e) {
    const char *act = lv_event_get_user_data(e);
    action_close();
    if (!strcmp(act, "rename")) {
        name_input_open("Button name", IR_FILE_MAX_NAME - 1, on_rename_name, 0);
    } else if (!strcmp(act, "delete")) {
        bool ok = remote_store_modify(s_rpath, REMOTE_OP_DELETE, s_sel, 0, 0);
        toast_show(ok ? "Deleted" : "Delete failed");
        rebuild();
    } else if (!strcmp(act, "reassign")) {
        assign_set(ASSIGN_REPLACE, s_rpath, s_sel);
        toast_show("Long-press a code in Browse DB");
        nav_request(SCREEN_BROWSER);
    }
    // "cancel": modal already closed, nothing else
}

static void action_open(void) {
    static const struct { const char *label; const char *act; } rows[] = {
        {"RENAME", "rename"},
        {"REASSIGN", "reassign"},
        {"DELETE", "delete"},
        {"CANCEL", "cancel"},
    };
    s_action = ui_modal_open(240, 240);
    for (uint32_t i = 0; i < 4; i++) {
        lv_obj_t *b = lv_button_create(s_action);
        ui_square(b);
        lv_obj_set_size(b, 180, 40);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, (int)i * 52);
        lv_obj_add_event_cb(b, on_action, LV_EVENT_CLICKED, (void *)rows[i].act);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, rows[i].label);
        lv_obj_center(l);
    }
}

static void on_grid_btn(lv_event_t *e) {
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= s_btns.count) return;
    if (s_edit) {
        s_sel = idx;
        action_open();
    } else {
        send_button(idx);
    }
}

static void on_edit(lv_event_t *e) { (void)e; s_edit = !s_edit; rebuild(); }

static void on_add(lv_event_t *e) {
    (void)e;
    assign_set(ASSIGN_APPEND, s_rpath, 0);
    toast_show("Long-press a code in Browse DB");
    nav_request(SCREEN_BROWSER);
}

static void on_more(lv_event_t *e) {
    (void)e;
    uint32_t pages = s_btns.count ? (s_btns.count + GRID_PAGE - 1) / GRID_PAGE : 1;
    s_page = (s_page + 1) % pages;
    rebuild();
}

static void bar_button(lv_obj_t *scr, lv_align_t align, int x,
                       const char *txt, lv_event_cb_t cb) {
    lv_obj_t *b = lv_button_create(scr);
    ui_square(b);
    lv_obj_set_size(b, 148, 44);
    lv_obj_align(b, align, x, -6);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_center(l);
}

static void rebuild(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    s_action = NULL;
    if (!usb_store_mounted()) {
        ui_header(scr, "Remotes", on_back);
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Insert USB drive");
        lv_obj_center(l);
        return;
    }
    if (!s_grid_mode) {
        ui_header(scr, "Remotes", on_back);
        lv_obj_t *list = lv_list_create(scr);
        ui_square(list);
        lv_obj_set_size(list, 470, 260);
        lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, -4);
        if (!remote_store_list(&s_remotes)) s_remotes.count = 0;
        for (uint32_t i = 0; i < s_remotes.count; i++) {
            lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_FILE,
                                             s_remotes.names[i]);
            lv_obj_add_event_cb(b, on_open, LV_EVENT_CLICKED,
                                (void *)(uintptr_t)i);
        }
        lv_obj_t *n = lv_list_add_button(list, LV_SYMBOL_PLUS, "NEW REMOTE");
        lv_obj_add_event_cb(n, on_new, LV_EVENT_CLICKED, NULL);
        return;
    }
    ui_header(scr, s_rname, on_back);
    if (!db_buttons_list(s_rpath, &s_btns)) {
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Read error");
        lv_obj_center(l);
        return;
    }
    uint32_t pages = s_btns.count ? (s_btns.count + GRID_PAGE - 1) / GRID_PAGE : 1;
    if (s_page >= pages) s_page = 0;
    uint32_t start = s_page * GRID_PAGE;
    uint32_t end = start + GRID_PAGE;
    if (end > s_btns.count) end = s_btns.count;
    for (uint32_t i = start; i < end; i++) {
        uint32_t cell = i - start;
        lv_obj_t *b = lv_button_create(scr);
        ui_square(b);
        lv_obj_set_size(b, 112, 62);
        lv_obj_set_pos(b, 6 + (int)(cell % GRID_COLS) * 118,
                       50 + (int)(cell / GRID_COLS) * 70);
        lv_obj_add_event_cb(b, on_grid_btn, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        if (s_edit) {
            lv_obj_set_style_border_color(b,
                lv_palette_main(LV_PALETTE_ORANGE), 0);
            lv_obj_set_style_border_width(b, 2, 0);
        }
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_btns.names[i]);
        lv_obj_set_width(l, 104);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_center(l);
    }
    if (!s_btns.count) {
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, s_edit ? "Tap ADD, then long-press a code in Browse DB"
                                    : "Empty remote - tap EDIT, then ADD");
        lv_obj_align(l, LV_ALIGN_CENTER, 0, -20);
    }
    bar_button(scr, LV_ALIGN_BOTTOM_LEFT, 6, s_edit ? "DONE" : "EDIT", on_edit);
    if (s_edit) bar_button(scr, LV_ALIGN_BOTTOM_MID, 0, "ADD", on_add);
    if (pages > 1) {
        char buf[24];
        snprintf(buf, sizeof buf, "MORE %lu/%lu",
                 (unsigned long)(s_page + 1), (unsigned long)pages);
        bar_button(scr, LV_ALIGN_BOTTOM_RIGHT, -6, buf, on_more);
    }
}

void screen_remote_create(void) {
    s_was_mounted = usb_store_mounted();
    rebuild();      // returning from an assign round-trip lands back in the grid
}

void screen_remote_poll(void) {
    bool m = usb_store_mounted();
    if (m == s_was_mounted) return;
    s_was_mounted = m;
    if (!m) {
        s_grid_mode = false;
        s_edit = false;
        s_page = 0;
    }
    rebuild();
}
```

- [ ] **Step 3: Teach the browser about targeted assigns**

In `src/ui/screen_browser.c`:
1. Add `#include "app/assign.h"`.
2. In `on_button_long()`, insert the targeted branch between the load and the picker:

```c
    if (assign_mode() != ASSIGN_NONE) {
        bool ok = assign_commit_entry(&s_entry);
        toast_show(ok ? "Assigned" : "Assign failed");
        DIAG("browser: assign-target [%s] %s\n", s_entry.name,
             ok ? "ok" : "FAIL");
        if (ok) nav_request(SCREEN_REMOTE);   // back to the grid
        return;
    }
    remote_picker_open(picker_done, 0);
```

3. In `rebuild()`'s buttons mode, surface the pending target as the first list row:

```c
        if (assign_mode() != ASSIGN_NONE)
            lv_list_add_text(list, "ASSIGN: long-press a code");
```

4. Abandoned targets must not fire days later: in `src/ui/screen_home.c`, add `#include "app/assign.h"` and make `assign_clear();` the first line of `screen_home_create()` â€” arriving at HOME always abandons any pending assign.

- [ ] **Step 4: Wire nav + home + main**

1. `src/ui/screen_home.c`: add `static void go_remote(lv_event_t *e) { (void)e; nav_request(SCREEN_REMOTE); }` and change the REMOTES tile to `tile(scr, 165, "REMOTES", go_remote, true);`.
2. `src/main.c`: add `#include "ui/screen_remote.h"`; add `case SCREEN_REMOTE: screen_remote_create(); break;` to the nav switch and `if (nav_current() == SCREEN_REMOTE) screen_remote_poll();` to the poll block.
3. Add `src/ui/screen_remote.c` and `src/app/assign.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 5: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 6: Commit**

```bash
git add src/ui src/app src/main.c CMakeLists.txt
git commit -m "feat: Remote screen - 4x3 grid, play/edit modes, targeted assign round-trip"
```

---

### Task 10: Settings screen

**Files:**
- Create: `src/ui/screen_settings.h`, `src/ui/screen_settings.c`
- Modify: `src/ui/screen_home.c`, `src/main.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `settings_*` (Task 1), `ui_header/ui_square/toast_show` (Task 3), `usb_store_mounted`.
- Produces: `void screen_settings_create(void)` (no poll needed â€” the screen is static between events).

- [ ] **Step 1: Write the screen**

Create `src/ui/screen_settings.h`:

```c
// src/ui/screen_settings.h
#ifndef SCREEN_SETTINGS_H
#define SCREEN_SETTINGS_H
void screen_settings_create(void);
#endif
```

Create `src/ui/screen_settings.c`:

```c
// src/ui/screen_settings.c â€” default TX carrier + repeat count. Values apply
// immediately (RAM) and persist to 0:/wiliir.cfg while a drive is mounted.
// TX duty is shown as fixed 33% â€” it's baked into the ir_tx PIO program
// (deliberate deviation from spec section 7; the .ir parser ignores
// duty_cycle: for the same reason).
#include "ui/screen_settings.h"
#include "ui/ui_common.h"
#include "ui/nav.h"
#include "app/settings.h"
#include "usb/usb_store.h"
#include "lvgl.h"

static void on_back(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

static void persist(void) {
    if (!usb_store_mounted()) {
        toast_show("Applied (RAM only - no drive)");
        return;
    }
    toast_show(settings_save() ? "Saved to 0:/wiliir.cfg" : "Save failed");
}

static void on_carrier(lv_event_t *e) {
    static const uint32_t hz[] = {36000, 38000, 40000, 56000};
    lv_obj_t *dd = lv_event_get_target(e);
    uint32_t i = lv_dropdown_get_selected(dd);
    if (i < 4 && settings_set_carrier(hz[i])) persist();
}

static void on_repeat(lv_event_t *e) {
    lv_obj_t *dd = lv_event_get_target(e);
    if (settings_set_repeat((uint8_t)(lv_dropdown_get_selected(dd) + 1)))
        persist();
}

static lv_obj_t *row(lv_obj_t *scr, int y, const char *txt) {
    lv_obj_t *l = lv_label_create(scr);
    lv_label_set_text(l, txt);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 20, y + 12);
    return l;
}

static lv_obj_t *dropdown(lv_obj_t *scr, int y, const char *opts,
                          uint32_t selected, lv_event_cb_t cb) {
    lv_obj_t *dd = lv_dropdown_create(scr);
    ui_square(dd);
    ui_square(lv_dropdown_get_list(dd));   // the open list is its own object
    lv_dropdown_set_options(dd, opts);
    lv_dropdown_set_selected(dd, selected);
    lv_obj_set_width(dd, 150);
    lv_obj_align(dd, LV_ALIGN_TOP_RIGHT, -20, y);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return dd;
}

void screen_settings_create(void) {
    lv_obj_t *scr = lv_screen_active();
    ui_header(scr, "Settings", on_back);

    row(scr, 60, "Default TX carrier");
    uint32_t sel;
    switch (settings_carrier_hz()) {
    case 36000: sel = 0; break;
    case 38000: sel = 1; break;
    case 40000: sel = 2; break;
    default:    sel = 3; break;
    }
    dropdown(scr, 60, "36 kHz\n38 kHz\n40 kHz\n56 kHz", sel, on_carrier);

    row(scr, 120, "Repeat count");
    dropdown(scr, 120, "1\n2\n3\n4\n5", settings_repeat() - 1u, on_repeat);

    row(scr, 180, "TX duty cycle");
    lv_obj_t *duty = lv_label_create(scr);
    lv_label_set_text(duty, "33% (fixed by the PIO carrier)");
    lv_obj_align(duty, LV_ALIGN_TOP_RIGHT, -20, 192);

    lv_obj_t *note = lv_label_create(scr);
    lv_label_set_text(note,
        "Persists to 0:/wiliir.cfg while a drive is mounted");
    lv_obj_align(note, LV_ALIGN_BOTTOM_MID, 0, -12);
}
```

- [ ] **Step 2: Wire home + main**

1. `src/ui/screen_home.c`: add `static void go_settings(lv_event_t *e) { (void)e; nav_request(SCREEN_SETTINGS); }` and change the SETTINGS tile to `tile(scr, 240, "SETTINGS", go_settings, true);`.
2. `src/main.c`: add `#include "ui/screen_settings.h"` and `case SCREEN_SETTINGS: screen_settings_create(); break;` to the nav switch.
3. Add `src/ui/screen_settings.c` to the firmware source list in `CMakeLists.txt`.

- [ ] **Step 3: Build + test**

Run: `powershell -File tools/build.ps1` â€” expected: clean.
Run: `powershell -File tools/test.ps1` â€” expected: all green.

- [ ] **Step 4: Commit**

```bash
git add src/ui src/main.c CMakeLists.txt
git commit -m "feat: Settings screen - carrier + repeat with cfg persistence"
```

---

### Task 11: Polish â€” mount retry, FatFs date, docs, SRAM re-measure

**Files:**
- Modify: `src/usb/usb_store.c`, `src/usb/msc_disk.c`, `third_party/fatfs/ffconf.h`, `CLAUDE.md`, `docs/harvest.md`

- [ ] **Step 1: usb_store mount retry (Plan 2 ride-along: f_mount failure wedged until physical replug)**

In `src/usb/usb_store.c`: add `#include "pico/stdlib.h"`, a `static absolute_time_t s_retry_at;`, factor the mount attempt out of `usb_store_task()`, and retry every 2 s while the drive stays ready but unmounted:

```c
static void try_mount(void) {
    FRESULT fr = f_mount(&s_fs, "0:", 1);          // force-mount now
    s_mounted = (fr == FR_OK);
    DIAG("usb_store: [%s] mount %s\n", usb_msc_drive_name(),
         s_mounted ? "OK" : "FAILED");
    if (s_mounted) list_root();
    else s_retry_at = make_timeout_time_ms(2000);
}

void usb_store_task(void) {
    usb_msc_task();
    bool ready = usb_msc_ready();
    if (ready != s_ready) {
        s_ready = ready;
        if (ready) {
            try_mount();
        } else {
            f_unmount("0:");
            s_mounted = false;
            DIAG("usb_store: drive removed, unmounted\n");
        }
        return;
    }
    // A failed mount no longer wedges until replug: retry on a 2 s cadence
    // while the drive stays ready but unmounted.
    if (s_ready && !s_mounted && time_reached(s_retry_at)) try_mount();
}
```

- [ ] **Step 2: FatFs timestamp cleanup (ride-along: get_fattime is dead code under FF_FS_NORTC 1)**

1. In `third_party/fatfs/ffconf.h`, update the fixed-timestamp constants to the project's present: `FF_NORTC_MON 7`, `FF_NORTC_MDAY 1`, `FF_NORTC_YEAR 2026`.
2. In `src/usb/msc_disk.c`, wrap the `get_fattime()` definition in `#if !FF_FS_NORTC ... #endif` (include `ffconf.h` is already transitive via `ff.h`) and update the file-top comment: under `FF_FS_NORTC 1` FatFs stamps the fixed date 2026-07-01 on every write; `get_fattime()` is kept, compiled out, for a future RTC.

- [ ] **Step 3: Docs**

1. `CLAUDE.md`: update the orientation paragraph (Plan 3 implemented; hardware verification per Task 12's session) and the repo map: add `src/remote/` and `src/app/` lines, note `ir_file_send` was replaced by `ir_resolve` + `ir_sender`, and refresh the SRAM headroom sentence with the figure measured in Step 4. Keep claims scoped to evidence: anything not yet bench-verified says so.
2. `docs/harvest.md`: one clarifying line â€” `src/app/`, `src/remote/`, and `src/ui/` are app-level and NOT part of the BSP harvest; the `usb_store.c` mount-retry change rides along with the `bsp/usbhost` harvest.

- [ ] **Step 4: Re-measure SRAM**

Run: `powershell -File tools/build.ps1` and record the linker's RAM usage line (copy_to_ram: .text+.rodata+.data+.bss all count). Put the number in CLAUDE.md's build/memory section. If free SRAM fell below ~20 KB, flag it as a review concern rather than silently proceeding.

- [ ] **Step 5: Build + test + commit**

Run: `powershell -File tools/build.ps1` and `powershell -File tools/test.ps1` â€” expected: clean/green.

```bash
git add src/usb third_party/fatfs/ffconf.h CLAUDE.md docs/harvest.md
git commit -m "fix: mount retry + FatFs date stamp; docs: Plan 3 map + SRAM re-measure"
```

---

### Task 12: Hardware session + golden fixtures (needs Dave at the bench)

**Files:**
- Create: `tests/test_ir_golden.c`
- Modify: `tests/CMakeLists.txt`, `docs/hardware-notes.md`

This task's data comes from the bench â€” the fixture arrays cannot be written in advance. The board + CMSIS-DAP probe are attached to this machine; the human partner does the physical actions (button presses, USB stick, remote pointing) while the agent drives `tools/flash.ps1` / `tools/rtt.ps1` and reads the log (use the scratchpad `rtt-window.ps1` helper pattern: start rtt.ps1 as a job, sleep, stop, receive).

- [ ] **Step 1: Flash + smoke**

Run: `powershell -File tools/build.ps1` then `powershell -File tools/flash.ps1`. RTT must show boot, `selftest: 10/10 protocols round-tripped`, mount OK with the stick seated.

- [ ] **Step 2: Bench checklist (each line = a PASS/FAIL note for hardware-notes)**

1. **Learn capture:** Dave presses his NECext remote (address 0xC7EA) at the receiver â†’ Learn shows `NECext A:0xC7EA C:...`, the trace draws, `ovr 0`, RTT carries the `learn: raw n=...` dump.
2. **Replay loopback:** TX on the Learn screen â†’ the replayed frame re-captures and decodes to the same message.
3. **SAVE:** save twice â†’ `0:/learned.ir` shows `Learn_01`/`Learn_02` in Browse DB; tapping them transmits (toast + RTT confirm).
4. **Settings:** carrier 40 kHz + repeat 3 â†’ a browser tap produces 3 frames on RTT; reboot with the stick in â†’ settings reload from `0:/wiliir.cfg`.
   (Reset repeat to 1 afterwards so later checks see single frames.)
5. **Remote build:** NEW REMOTE via keyboard â†’ ADD â†’ long-press a flipper-irdb code â†’ grid shows the button â†’ tap transmits (loopback decode on RTT).
6. **Edit flows:** rename (keyboard), reassign (long-press a different code; label survives), delete â€” grid updates after each.
7. **Learn ASSIGN:** capture â†’ ASSIGN â†’ name it â†’ pick the remote â†’ it appears on the grid.
8. **Hotplug:** pull the stick on the grid â†’ "Insert USB drive"; replug â†’ remount and recovery (exercises the Task 11 retry path only if the first mount fails â€” note whichever happened).
9. **Overruns:** `ovr` still 0 on the Learn screen and no `overrun` lines on RTT across the whole session.

- [ ] **Step 3: Golden fixtures**

Copy one clean real-remote capture (the `learn: raw n=...` lines) from the RTT log. Create `tests/test_ir_golden.c` â€” paste the durations into the array and set the expected command from the decode line RTT printed alongside that same capture:

```c
// tests/test_ir_golden.c â€” golden timing fixture captured from a real remote
// (Learn-screen raw dump, hardware session; see docs/hardware-notes.md).
// Closes the Plan 1 follow-up: decoders verified against off-board hardware,
// not just our own encoder.
#include "test_util.h"
#include "ir_decode.h"

static const uint32_t FIX_NECEXT[] = {
    /* PASTE the learn: raw dump lines here, e.g.
       9034, 4459, 573, 551, 573, 1663, ... */
};
#define FIX_NECEXT_N (sizeof FIX_NECEXT / sizeof FIX_NECEXT[0])

int main(void) {
    ir_message_t m;
    ASSERT_TRUE(ir_decode(FIX_NECEXT, FIX_NECEXT_N, &m));
    ASSERT_TRUE(m.protocol == IR_PROTO_NECEXT);
    ASSERT_TRUE(m.address == 0xC7EA);
    ASSERT_TRUE(m.command == 0x0 /* SET from the session's decode line */);
    TEST_RETURN();
}
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(test_ir_golden test_ir_golden.c ${SRC}/ir/ir_decode.c
    ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_golden PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_golden COMMAND test_ir_golden)
```

Run: `powershell -File tools/test.ps1` â€” expected: all green, `ir_golden` passing with the real data (an empty array must never be committed â€” the test is meaningless until the paste happens).

If other-protocol remotes are on hand (Samsung, Sony, RC5...), add one fixture array + assert block each, same pattern.

- [ ] **Step 4: Record + commit**

Append a Plan 3 hardware-session section to `docs/hardware-notes.md`: date, each checklist line's PASS/FAIL, overrun count, SRAM figure, any surprises (LVGL memory behavior of keyboard/dropdown/grid is the thing to watch â€” same 32 KB pool that bit twice in Plan 2).

```bash
git add tests/test_ir_golden.c tests/CMakeLists.txt docs/hardware-notes.md
git commit -m "test: golden real-remote fixture; docs: Plan 3 hardware session results"
```

---

## Self-review notes (spec coverage)

- Spec Â§7 Learn screen: decoded result âœ“ (Task 5), signal trace via PSRAM blit âœ“ (Tasks 4â€“5), WS2812 activity âœ“ (Task 5), SAVE âœ“ (Task 6), TX âœ“ (Task 5), ASSIGN âœ“ (Task 8).
- Spec Â§7 DB Browser long-press assign âœ“ (Tasks 8â€“9). Spec Â§7 Remote: user-built grid, add/rename/reassign/delete, multiple remotes as `.ir` files âœ“ (Tasks 7, 9). Spec Â§7 Settings: carrier âœ“, repeat âœ“ (Tasks 1, 10); duty cycle deliberately fixed at 33% â€” see Global Constraints.
- Spec Â§8: ambiguity pick-one dialog âœ“ (Task 6); drive-absent banners on every FatFs-backed screen âœ“ (Tasks 5, 9 + existing browser); unknown signals stay savable/assignable as RAW âœ“ (Tasks 5â€“6, 8).
- Spec Â§9: remote model assign/rename/delete/save/load host tests âœ“ (Task 7); golden real-remote fixtures âœ“ (Task 12); `.ir` round-trip already covered by Plan 2's `test_ir_file`.
- Spec Â§11 open question (layout persistence): resolved â€” pure `.ir`, entry order = grid order (Task 7 design note).
- Plan 2 ride-alongs: mount-retry âœ“ (T11), NORTC date âœ“ (T11), tap feedback âœ“ (T3), overrun counter in Learn âœ“ (T5), B&O clamp left as-is (documented decision), FF_VOLUMES 2 left as-is (harmless), stack watermark addressed by the no-big-locals constraint + bench session.

## Execution handoff

Plan complete. Execute on a branch (suggested: `plan3-ui-remote` off `main`), Task 12 last â€” it needs the bench and Dave.
