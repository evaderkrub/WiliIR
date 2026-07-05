# WiliIR Plan 2 — USB Thumb Drive + Flipper .ir Database Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Mount a USB flash drive on the FreeWili 2's host port, parse Flipper `.ir` database files, and browse/transmit any code from an LVGL touch browser — plus the capture ring-overrun guard the Plan 1 final review made a precondition.

**Architecture:** The vendored `usbmsc` host driver (polled, no IRQs — same policy as the IR engine) exposes a 512-byte-sector block API; FatFs R0.15b sits on it via a thin `diskio` glue; a mount manager tracks hotplug edges. The `.ir` parser/writer is pure line-based logic (host-tested), fed by `f_gets`. A directory/button browser screen joins the LVGL nav shell. Transmitting a parsed entry reuses Plan 1's `ir_encode` + `ir_tx_send`; raw entries transmit at their file-declared carrier.

**Tech Stack:** Pico SDK 2.2.0, RP2350B, vendored `usbmsc` (from `C:/~prj/Dropbox/vibeProjects/usbmsc`), FatFs R0.15b (vendored from movieplayer), LVGL v9.3, SEGGER RTT, host tests via MinGW GCC + CTest.

**Spec:** `docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md` — this plan covers spec milestone 6 (+ the `.ir` parser/writer from §5) plus the Plan 1 final-review precondition. Milestones 5/7/8 (Learn screen, remote builder, polish) are Plan 3.

**Hardware prerequisite:** a FAT32-formatted USB flash drive containing at least one folder of Flipper `.ir` files (e.g. a checkout of the community Flipper-IRDB repo), plugged into the FreeWili 2's USB-A port. Tasks 2, 3, and 7 have on-hardware steps that need it. The debug probe workflow (`tools/flash.ps1`, `tools/rtt.ps1`) is known-working.

## Global Constraints

- Everything from Plan 1 still binds: Pico SDK 2.2.0; `PICO_BOARD=freewili2` in CMake only; SEGGER RTT (`DIAG()`) only — no stdio; `copy_to_ram`; C11; commit per task.
- **No interrupts anywhere** — usbmsc is polled by design (its own AGENTS.md: "No interrupts anywhere. Everything polls, every wait has a timeout"), matching the IR engine's polled-DMA policy. Do not add IRQ handlers.
- PIO budget unchanged: pio2 = IR (capture + TX). USB uses the RP2350's USB controller, no PIO.
- usbmsc sources vendored VERBATIM from `C:/~prj/Dropbox/vibeProjects/usbmsc/src/` into `src/usb/` — no edits (they are self-contained; any printf they contain is inert with stdio disabled).
- FatFs vendored from `C:/~prj/Dropbox/vibeProjects/movieplayer/third_party/fatfs/` (R0.15b, LFN enabled). Only `ffconf.h` may be edited, and only these values: `FF_FS_READONLY` → `0`, `FF_USE_STRFUNC` → `1`; verify `FF_FS_MINIMIZE` is `0` (set it if not). Everything else stays.
- USB port power: the CH334F hub's port rails are gated by the PCAL6524 I/O expander — **HP1 = P0 bit 0, HP2 = P1 bit 4, active-high** (pin table: `sensorview/src/platform/ioexp_pcal6524.h`, same enum that located the IR power gate). Both are currently driven LOW by our `ioexp.c`. `ioexp_usb_pwr(true)` must be called before USB enumeration can see a stick.
- Volume root is `"0:/"` (single FatFs volume, drive 0).
- Flipper `.ir` protocol names map to Plan 1's enum via `ir_protocol_name()`'s vocabulary: NEC, NECext, Samsung32, RC5, RC6, SIRC, SIRC15, SIRC20, Kaseikyo, RCA; plus `RC5X` → `IR_PROTO_RC5` (command bit 6 carries the S2 field). `NEC42`/`NEC42ext`/anything else → unsupported: the entry is skipped and counted, never a crash (spec §8: malformed community-DB content must not break the browser).
- `.ir` `address:`/`command:` fields are **4 hex bytes, little-endian** ("EE 87 00 00" → 0x87EE).
- Timing arrays keep Plan 1 conventions (mark-first, µs, `IR_MAX_TIMINGS` 512). Raw `.ir` entries longer than 512 timings are truncated at 512 (they cannot round-trip anyway).
- Spec deviation (recorded): spec §5 sketched the browse tree "in PSRAM"; this plan uses static SRAM (~14 KB: one 200-entry listing + one 64-name button list + one entry scratch + an 8 KB line buffer) with on-demand FatFs listing, no cached tree. Rationale: YAGNI — per-directory listing is instant at USB speeds, and SRAM headroom is ample. PSRAM remains for Plan 3 (Learn-screen clips).
- Plan 1's boot self-test (`IR_SELFTEST`) and live-decode RTT loop keep working throughout.
- Host tests grow from 7 to 9 binaries: + `ir_file` (parser+writer), + `db_sort`.

## File Structure (this plan)

```
src/ir/ir_capture.{c,h}     MODIFIED: ring-overrun guard + ir_capture_overruns()
src/platform/ioexp.{c,h}    MODIFIED: s_p0 shadow + ioexp_usb_pwr()
src/usb/                    NEW
  usb_core|usb_hcd|usb_hub|usb_msc|usb_parse .{c,h}   vendored verbatim (usbmsc)
  msc_disk.c                FatFs diskio glue over usb_msc_* (+ get_fattime)
  usb_store.{c,h}           mount manager: power, poll, mount/unmount edges
third_party/fatfs/          NEW: ff.c ff.h ffconf.h ffunicode.c diskio.h README.md
src/db/                     NEW
  ir_file.{c,h}             Flipper .ir parser + writer          (pure)
  db_sort.{c,h}             listing types, comparator, .ir-name filter (pure)
  db_index.{c,h}            FatFs-backed dir listing + button list/load
  ir_file_send.{c,h}        entry -> ir_encode/ir_tx_send bridge (firmware)
src/ui/                     NEW screens
  nav.{c,h}                 subghz nav pattern (HOME/BROWSER)
  screen_home.{c,h}         tiles: BROWSE DB (live), LEARN/REMOTES (Plan 3, disabled)
  screen_browser.{c,h}      dir/button browser, tap = descend/transmit
src/main.c                  MODIFIED: nav shell + usb_store polling
tests/test_ir_file.c        NEW; tests/test_db_sort.c  NEW
```

---

### Task 1: Capture ring-overrun guard (Plan 1 final-review precondition)

**Files:**
- Modify: `src/ir/ir_capture.h`, `src/ir/ir_capture.c`

**Interfaces:**
- Produces: `uint32_t ir_capture_overruns(void);` — cumulative count since `ir_capture_init`. Poll behavior: if the un-drained backlog ever reaches half the ring, the driver assumes possible DMA lap (which would silently invert mark/space parity), drops the backlog, restarts capture, and counts it.

Why: `s_tail != head` cannot distinguish "empty" from "lapped by exactly N·4096 words"; an odd missed count inverts `s_next_is_low` for every later word and all decodes fail silently as RAW. Unreachable at Plan 1's 2 ms poll cadence — but this plan puts USB work into the same loop.

- [ ] **Step 1: Add the API to `src/ir/ir_capture.h`** — after `ir_capture_poll`:

```c
// Cumulative overrun count since init. An overrun means ir_capture_poll found
// the DMA ring more than half full (poll starvation): the backlog was dropped
// and capture restarted, because a full lap cannot be detected after the fact
// and an odd missed word count would invert mark/space parity from then on.
// Keep poll cadence such that this stays 0 (at TSOP edge rates, the ring
// covers roughly half a second of continuous signal).
uint32_t ir_capture_overruns(void);
```

- [ ] **Step 2: Implement in `src/ir/ir_capture.c`** — add a static near the others:

```c
static uint32_t s_overruns;      // see ir_capture_overruns()
```

At the top of `ir_capture_poll`, immediately after `uint32_t head = dma_head();`:

```c
    uint32_t backlog = (head - s_tail) & (IR_RING_LEN - 1u);
    if (backlog >= IR_RING_LEN / 2u) {
        // Starved: cannot rule out a DMA lap, so parity is untrustworthy.
        s_overruns++;
        DIAG("ir_capture: overrun (backlog %lu), resync\n", (unsigned long)backlog);
        ir_capture_start();              // clean restart: PIO PC, DMA, parity, builder
        return false;
    }
```

And at the end of the file:

```c
uint32_t ir_capture_overruns(void) { return s_overruns; }
```

(`s_overruns` is intentionally NOT reset in `ir_capture_start()` — it is a lifetime diagnostic. Zero-init at load covers `ir_capture_init`.)

- [ ] **Step 3: Build + host tests**

Run: `powershell -File tools/build.ps1` → `Build OK -> C:/buildfiles/wiliir/wiliir.uf2`
Run: `powershell -File tools/test.ps1` → `100% tests passed ... out of 7`

- [ ] **Step 4: (hardware, quick regression) Flash + confirm selftest still 10/10**

Run: `powershell -File tools/flash.ps1`, then capture ~15 s of `powershell -File tools/rtt.ps1` (bounded-window technique from Task 9: background job or `timeout`).
Expected: `selftest: 10/10 protocols round-tripped`, no `ir_capture: overrun` lines.

- [ ] **Step 5: Commit**

```bash
git add -A && git commit -m "feat: ir_capture ring-overrun guard (Plan 2 precondition)"
```

---

### Task 2: USB port power + vendored usbmsc host driver + enumeration smoke

**Files:**
- Modify: `src/platform/ioexp.h`, `src/platform/ioexp.c`
- Copy in: `src/usb/{usb_core,usb_hcd,usb_hub,usb_msc,usb_parse}.{c,h}` from `C:/~prj/Dropbox/vibeProjects/usbmsc/src/`
- Modify: `CMakeLists.txt`, `src/main.c`

**Interfaces:**
- Consumes: existing `ioexp.c` internals — `s_p1` shadow, `write_outputs(p0, p1)` (which reads the `s_p2` shadow added in Plan 1 Task 9), `P0_OUT` constant.
- Produces:
  - `void ioexp_usb_pwr(bool on);` — drives HP1 (P0_0) and HP2 (P1_4) together, active-high.
  - Vendored usbmsc API used later: `void usb_msc_init(void); void usb_msc_task(void); bool usb_msc_ready(void); uint32_t usb_msc_block_count(void); uint32_t usb_msc_block_size(void); msc_result_t usb_msc_read(uint32_t lba, uint32_t count, void *buf); msc_result_t usb_msc_write(uint32_t lba, uint32_t count, const void *buf); const char *usb_msc_drive_name(void);` (`msc_result_t`: `MSC_OK/MSC_NOT_READY/MSC_MEDIA_ERROR/MSC_TRANSPORT_ERROR/MSC_DISCONNECTED`).

- [ ] **Step 1: Add `ioexp_usb_pwr` to `src/platform/ioexp.h`** — after the `ioexp_ir_pwr` declaration:

```c
// USB host port power (CH334F hub rails): HP1 = P0 bit 0, HP2 = P1 bit 4,
// both active-high (pin table: sensorview ioexp_pcal6524.h). Off at power-on;
// usb_store_init() turns both on before enumeration.
void ioexp_usb_pwr(bool on);
```

- [ ] **Step 2: Implement in `src/platform/ioexp.c`**

The file currently passes the constant `P0_OUT` to `write_outputs()`. Introduce a Port-0 shadow (mirroring how `s_p1`/`s_p2` work):

```c
static uint8_t s_p0 = P0_OUT;    // Port-0 output shadow (SPI dirs + HP1 power)
#define P0_HP1_EN 0x01           // P0 bit 0: USB host port 1 power, active-high
#define P1_HP2_EN 0x10           // P1 bit 4: USB host port 2 power, active-high
```

Replace every `write_outputs(P0_OUT, ...)` call with `write_outputs(s_p0, ...)`, then add (next to `ioexp_ir_pwr`):

```c
void ioexp_usb_pwr(bool on) {
    s_p0 = on ? (uint8_t)(s_p0 | P0_HP1_EN) : (uint8_t)(s_p0 & (uint8_t)~P0_HP1_EN);
    s_p1 = on ? (uint8_t)(s_p1 | P1_HP2_EN) : (uint8_t)(s_p1 & (uint8_t)~P1_HP2_EN);
    write_outputs(s_p0, s_p1);
    DIAG("ioexp: USB HP1(P0_0)+HP2(P1_4) -> %d\n", on ? 1 : 0);
}
```

(Names above are from the current file; if a local name differs slightly, keep the file's convention — the semantic is: OR the two bits into the port shadows and rewrite the output registers.)

- [ ] **Step 3: Vendor usbmsc** (Git Bash):

```bash
cd "C:/~prj/Dropbox/vibeProjects/WiliIR"
mkdir -p src/usb src/db
cp "C:/~prj/Dropbox/vibeProjects/usbmsc/src/"{usb_core.c,usb_core.h,usb_hcd.c,usb_hcd.h,usb_hub.c,usb_hub.h,usb_msc.c,usb_msc.h,usb_parse.c,usb_parse.h} src/usb/
```

- [ ] **Step 4: Wire into `CMakeLists.txt`** — add to the executable source list:

```cmake
    src/usb/usb_core.c
    src/usb/usb_hcd.c
    src/usb/usb_hub.c
    src/usb/usb_msc.c
    src/usb/usb_parse.c
```

and extend the include path (the vendored files include each other unqualified):

```cmake
target_include_directories(wiliir PRIVATE src src/ir src/usb third_party/segger_rtt)
```

If the link asks for more SDK libs (the driver touches USB controller registers directly), add `hardware_resets` to `target_link_libraries` — expected; anything beyond that, investigate before adding.

- [ ] **Step 5: Boot smoke in `src/main.c`** — add includes:

```c
#include "platform/ioexp.h"
#include "usb/usb_msc.h"
```

After `ir_tx_init(38000);` add:

```c
    ioexp_usb_pwr(true);
    usb_msc_init();
```

In the main loop (alongside `lvgl_port_run()`), add:

```c
        usb_msc_task();
        static bool usb_was_ready = false;
        if (usb_msc_ready() != usb_was_ready) {
            usb_was_ready = !usb_was_ready;
            if (usb_was_ready)
                DIAG("usb: drive ready [%s] %lu blocks x %lu\n", usb_msc_drive_name(),
                     (unsigned long)usb_msc_block_count(), (unsigned long)usb_msc_block_size());
            else
                DIAG("usb: drive removed\n");
        }
```

(Task 3 replaces this direct wiring with `usb_store`; the static-local style keeps it self-contained until then.)

- [ ] **Step 6: Build + host tests** — `tools/build.ps1` → Build OK; `tools/test.ps1` → 7/7.

- [ ] **Step 7: (hardware) Flash with the thumb drive inserted**

Run: `tools/flash.ps1`, then bounded `tools/rtt.ps1` (~20 s window).
Expected: the `ioexp: USB HP1...` line, then within a few seconds `usb: drive ready [<vendor/product>] N blocks x 512`. The boot selftest must still print 10/10 (USB polling must not starve IR capture — if `ir_capture: overrun` appears, record the evidence and report it; do not tune blindly).
If the drive never enumerates: try the board's other USB-A port (HP1 vs HP2), and record which port works in `docs/hardware-notes.md`. This retires spec §11's CH334F open question.

- [ ] **Step 8: Commit**

```bash
git add -A && git commit -m "feat: USB port power + vendored usbmsc host driver, enumeration smoke"
```

---

### Task 3: FatFs + diskio glue + mount manager, root listing over RTT

**Files:**
- Copy in: `third_party/fatfs/{ff.c,ff.h,ffconf.h,ffunicode.c,diskio.h,README.md}` from `C:/~prj/Dropbox/vibeProjects/movieplayer/third_party/fatfs/`
- Modify: `third_party/fatfs/ffconf.h` (two values, one verification)
- Create: `src/usb/msc_disk.c`, `src/usb/usb_store.h`, `src/usb/usb_store.c`
- Modify: `CMakeLists.txt`, `src/main.c`

**Interfaces:**
- Consumes: usbmsc API (Task 2), `ioexp_usb_pwr` (Task 2), FatFs `FATFS/f_mount/f_unmount/f_opendir/f_readdir/f_open/f_gets/f_close` and diskio contract (`disk_initialize/disk_status/disk_read/disk_write/disk_ioctl`, `get_fattime`).
- Produces (Tasks 6-7 rely on these):
  - `void usb_store_init(void);` — powers the ports, inits usbmsc.
  - `void usb_store_task(void);` — call every main-loop iteration; drives usbmsc + mount/unmount edges.
  - `bool usb_store_mounted(void);` — true while a FAT volume is mounted at `"0:/"`.

- [ ] **Step 1: Vendor FatFs**

```bash
cd "C:/~prj/Dropbox/vibeProjects/WiliIR"
mkdir -p third_party/fatfs
cp "C:/~prj/Dropbox/vibeProjects/movieplayer/third_party/fatfs/"{ff.c,ff.h,ffconf.h,ffunicode.c,diskio.h,README.md} third_party/fatfs/
```

(If `README.md` doesn't exist at the source, skip it — but keep FatFs's license header intact in `ff.h`.)

- [ ] **Step 2: Edit `third_party/fatfs/ffconf.h`** — exactly these:
- `#define FF_FS_READONLY 1` → `#define FF_FS_READONLY 0` (Plan 3 saves remotes; write path also lets `get_fattime` matter)
- `#define FF_USE_STRFUNC 0` → `#define FF_USE_STRFUNC 1` (we read `.ir` files line-by-line with `f_gets`)
- Verify `#define FF_FS_MINIMIZE 0` (directory listing needs `f_opendir`/`f_readdir`); set to 0 if it isn't.

- [ ] **Step 3: Write `src/usb/msc_disk.c`** — the diskio glue:

```c
// src/usb/msc_disk.c — FatFs diskio over the usbmsc block API. Single volume
// (pdrv 0), 512-byte sectors only. No RTC on board: get_fattime is a fixed
// date so written files carry a sane, constant timestamp.
#include "ff.h"
#include "diskio.h"
#include "usb/usb_msc.h"

DSTATUS disk_status(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return usb_msc_ready() ? 0 : (STA_NOINIT | STA_NODISK);
}

DSTATUS disk_initialize(BYTE pdrv) {
    // usbmsc enumerates on its own from usb_msc_task(); nothing to start here.
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0) return RES_PARERR;
    if (!usb_msc_ready()) return RES_NOTRDY;
    return usb_msc_read((uint32_t)sector, count, buff) == MSC_OK ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0) return RES_PARERR;
    if (!usb_msc_ready()) return RES_NOTRDY;
    return usb_msc_write((uint32_t)sector, count, buff) == MSC_OK ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0) return RES_PARERR;
    switch (cmd) {
    case CTRL_SYNC:
        return RES_OK;                        // usb_msc_write is synchronous
    case GET_SECTOR_COUNT:
        if (!usb_msc_ready()) return RES_NOTRDY;
        *(LBA_t *)buff = usb_msc_block_count();
        return RES_OK;
    case GET_SECTOR_SIZE:
        if (!usb_msc_ready()) return RES_NOTRDY;
        if (usb_msc_block_size() != 512) return RES_ERROR;   // only 512 supported
        *(WORD *)buff = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)buff = 1;                   // erase block unknown -> 1 sector
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

DWORD get_fattime(void) {
    // No RTC: fixed 2026-07-05 00:00:00 (bits: y-1980 << 25 | m << 21 | d << 16).
    return ((DWORD)(2026 - 1980) << 25) | ((DWORD)7 << 21) | ((DWORD)5 << 16);
}
```

- [ ] **Step 4: Write `src/usb/usb_store.h` + `.c`**

```c
// src/usb/usb_store.h — thumb-drive lifecycle: port power, hotplug, FAT mount.
// Polled from the main loop; volume root is "0:/" while usb_store_mounted().
#ifndef USB_STORE_H
#define USB_STORE_H
#include <stdbool.h>

void usb_store_init(void);      // ioexp_usb_pwr(true) + usb_msc_init()
void usb_store_task(void);      // usb_msc_task() + mount/unmount on ready edges
bool usb_store_mounted(void);
#endif
```

```c
// src/usb/usb_store.c
#include "usb/usb_store.h"
#include "usb/usb_msc.h"
#include "platform/ioexp.h"
#include "platform/diag.h"
#include "ff.h"

static FATFS s_fs;
static bool  s_ready;           // usbmsc ready, edge-tracked
static bool  s_mounted;

void usb_store_init(void) {
    ioexp_usb_pwr(true);
    usb_msc_init();
}

bool usb_store_mounted(void) { return s_mounted; }

static void list_root(void) {
    DIR dir; FILINFO fi;
    if (f_opendir(&dir, "0:/") != FR_OK) { DIAG("usb_store: opendir root failed\n"); return; }
    int shown = 0;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0] && shown < 10) {
        DIAG("usb_store:   %s%s\n", fi.fname, (fi.fattrib & AM_DIR) ? "/" : "");
        shown++;
    }
    f_closedir(&dir);
}

void usb_store_task(void) {
    usb_msc_task();
    bool ready = usb_msc_ready();
    if (ready == s_ready) return;
    s_ready = ready;
    if (ready) {
        FRESULT fr = f_mount(&s_fs, "0:", 1);      // force-mount now
        s_mounted = (fr == FR_OK);
        DIAG("usb_store: [%s] mount %s\n", usb_msc_drive_name(),
             s_mounted ? "OK" : "FAILED");
        if (s_mounted) list_root();
    } else {
        f_unmount("0:");
        s_mounted = false;
        DIAG("usb_store: drive removed, unmounted\n");
    }
}
```

- [ ] **Step 5: Wire into `CMakeLists.txt`** — sources:

```cmake
    src/usb/msc_disk.c
    src/usb/usb_store.c
    third_party/fatfs/ff.c
    third_party/fatfs/ffunicode.c
```

include path gains the FatFs dir:

```cmake
target_include_directories(wiliir PRIVATE src src/ir src/usb third_party/fatfs third_party/segger_rtt)
```

- [ ] **Step 6: Swap `src/main.c` to the store** — replace Task 2's direct `ioexp_usb_pwr/usb_msc_init` calls with `usb_store_init();` (include `"usb/usb_store.h"`, drop the now-unused `usb/usb_msc.h` + `platform/ioexp.h` includes if nothing else uses them), and replace the loop's `usb_msc_task()` + ready-edge block with a single `usb_store_task();`.

- [ ] **Step 7: Build + host tests** — Build OK; 7/7.

- [ ] **Step 8: (hardware) Flash with the IRDB stick in**

Expected RTT: `usb_store: [<name>] mount OK` followed by up to 10 root entries (the IRDB folder names). Pull the stick: `usb_store: drive removed, unmounted`; reinsert: mounts again. Selftest still 10/10.

- [ ] **Step 9: Commit**

```bash
git add -A && git commit -m "feat: FatFs over usbmsc + hotplug mount manager with RTT root listing"
```

---

### Task 4: Flipper .ir parser (pure logic, TDD)

**Files:**
- Create: `src/db/ir_file.h`, `src/db/ir_file.c`, `tests/test_ir_file.c`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Consumes: `ir_types.h` (`ir_message_t`, `ir_protocol_t`, `IR_MAX_TIMINGS`), `ir_protocol_name()` (writer, Task 5).
- Produces:
  - `#define IR_FILE_MAX_NAME 32u`
  - `typedef struct { char name[IR_FILE_MAX_NAME]; bool is_raw; ir_message_t msg; uint32_t frequency; uint32_t timings[IR_MAX_TIMINGS]; uint32_t timing_count; } ir_file_entry_t;`
  - `typedef struct { ir_file_entry_t cur; bool in_entry; bool have_proto, have_addr, have_cmd; uint32_t skipped; } ir_file_parser_t;`
  - `void ir_file_parser_init(ir_file_parser_t *p);`
  - `bool ir_file_parser_line(ir_file_parser_t *p, const char *line, ir_file_entry_t *out);` — feed one NUL-terminated line (trailing `\r` tolerated); returns true when a COMPLETED entry (the previous one) was copied to `*out`
  - `bool ir_file_parser_finish(ir_file_parser_t *p, ir_file_entry_t *out);` — flush at EOF
  - `ir_protocol_t ir_file_protocol_from_name(const char *name);`

Format reference (Flipper `.ir`): header `Filetype: IR signals file` / `Version: 1`; entries separated by `#` comment lines; parsed entry = `name:`, `type: parsed`, `protocol: <Name>`, `address: XX XX XX XX` (4 hex bytes little-endian), `command: XX XX XX XX`; raw entry = `name:`, `type: raw`, `frequency: <Hz>`, `duty_cycle: <float, ignored>`, `data: <space-separated µs, mark first>`. An entry is complete when the next `name:` or EOF arrives. Invalid/unsupported entries increment `skipped` and are never emitted.

- [ ] **Step 1: Write the failing test `tests/test_ir_file.c`**

```c
#include "test_util.h"
#include "ir_file.h"
#include <string.h>
#include <stdio.h>

static const char *k_lines[] = {
    "Filetype: IR signals file",
    "Version: 1",
    "#",
    "name: Power",
    "type: parsed",
    "protocol: NEC",
    "address: 04 00 00 00",
    "command: 08 00 00 00",
    "#",
    "name: Vol_up",
    "type: parsed",
    "protocol: NECext",
    "address: EE 87 00 00",
    "command: 5D A2 00 00",
    "#",
    "name: Raw_1",
    "type: raw",
    "frequency: 38000",
    "duty_cycle: 0.330000",
    "data: 8996 4515 542 591 542 1701 542",
    "#",
    "name: Odd",                   // NEC42 is unsupported -> skipped
    "type: parsed",
    "protocol: NEC42",
    "address: 01 00 00 00",
    "command: 02 00 00 00",
    "#",
    "name: Broken",                // malformed address -> skipped
    "type: parsed",
    "protocol: NEC",
    "address: ZZ 00 00 00",
    "command: 02 00 00 00",
    "#",
    "name: Rc5x_btn",
    "type: parsed",
    "protocol: RC5X",
    "address: 10 00 00 00",
    "command: 4A 00 00 00",
};

int main(void) {
    ir_file_parser_t p;
    ir_file_entry_t e[8];
    unsigned n = 0;

    ir_file_parser_init(&p);
    for (unsigned i = 0; i < sizeof k_lines / sizeof k_lines[0]; i++)
        if (ir_file_parser_line(&p, k_lines[i], &e[n])) n++;
    if (ir_file_parser_finish(&p, &e[n])) n++;

    ASSERT_EQ(n, 4);
    ASSERT_EQ(p.skipped, 2);                       // NEC42 + broken address

    ASSERT_TRUE(strcmp(e[0].name, "Power") == 0);
    ASSERT_TRUE(!e[0].is_raw);
    ASSERT_EQ(e[0].msg.protocol, IR_PROTO_NEC);
    ASSERT_EQ(e[0].msg.address, 0x04);
    ASSERT_EQ(e[0].msg.command, 0x08);

    ASSERT_EQ(e[1].msg.protocol, IR_PROTO_NECEXT);
    ASSERT_EQ(e[1].msg.address, 0x87EE);           // little-endian bytes
    ASSERT_EQ(e[1].msg.command, 0xA25D);

    ASSERT_TRUE(e[2].is_raw);
    ASSERT_EQ(e[2].frequency, 38000);
    ASSERT_EQ(e[2].timing_count, 7);
    ASSERT_EQ(e[2].timings[0], 8996);
    ASSERT_EQ(e[2].timings[6], 542);

    ASSERT_EQ(e[3].msg.protocol, IR_PROTO_RC5);    // RC5X folds into RC5
    ASSERT_EQ(e[3].msg.command, 0x4A);

    // Windows line endings tolerated.
    ir_file_parser_init(&p);
    ir_file_entry_t w;
    ASSERT_TRUE(!ir_file_parser_line(&p, "name: CrLf\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "type: parsed\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "protocol: NEC\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "address: 01 00 00 00\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "command: 02 00 00 00\r", &w));
    ASSERT_TRUE(ir_file_parser_finish(&p, &w));
    ASSERT_TRUE(strcmp(w.name, "CrLf") == 0);
    ASSERT_EQ(w.msg.address, 0x01);

    // Oversized raw data caps at IR_MAX_TIMINGS, excess ignored, entry kept.
    static char big[8192];
    int off = snprintf(big, sizeof big, "data:");
    for (int i = 0; i < 600; i++) off += snprintf(big + off, sizeof big - off, " 500");
    ir_file_parser_init(&p);
    ir_file_parser_line(&p, "name: Big", &w);
    ir_file_parser_line(&p, "type: raw", &w);
    ir_file_parser_line(&p, "frequency: 38000", &w);
    ir_file_parser_line(&p, big, &w);
    ASSERT_TRUE(ir_file_parser_finish(&p, &w));
    ASSERT_EQ(w.timing_count, IR_MAX_TIMINGS);

    // Protocol name mapping directly.
    ASSERT_EQ(ir_file_protocol_from_name("Samsung32"), IR_PROTO_SAMSUNG32);
    ASSERT_EQ(ir_file_protocol_from_name("SIRC20"), IR_PROTO_SIRC20);
    ASSERT_EQ(ir_file_protocol_from_name("NEC42"), IR_PROTO_UNKNOWN);
    ASSERT_EQ(ir_file_protocol_from_name("Kaseikyo"), IR_PROTO_KASEIKYO);

    TEST_RETURN();
}
```

- [ ] **Step 2: Register in `tests/CMakeLists.txt`**

```cmake
add_executable(test_ir_file test_ir_file.c ${SRC}/db/ir_file.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_file PRIVATE ${SRC}/ir ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_file COMMAND test_ir_file)
```

- [ ] **Step 3: Run tests — new test fails to build** (`ir_file.h` missing).

- [ ] **Step 4: Write `src/db/ir_file.h`**

```c
// src/db/ir_file.h — Flipper .ir signal file parser + writer (pure logic).
// Line-based: the caller reads lines (f_gets on firmware, arrays in tests)
// and feeds them one at a time. Malformed or unsupported entries are counted
// in `skipped` and never emitted — community DB content must not crash us.
#ifndef IR_FILE_H
#define IR_FILE_H
#include "ir_types.h"

#define IR_FILE_MAX_NAME 32u

typedef struct {
    char     name[IR_FILE_MAX_NAME];
    bool     is_raw;
    ir_message_t msg;                  // valid when !is_raw
    uint32_t frequency;                // raw only, Hz (0 = absent)
    uint32_t timings[IR_MAX_TIMINGS];  // raw only, mark-first us
    uint32_t timing_count;
} ir_file_entry_t;

typedef struct {
    ir_file_entry_t cur;
    bool in_entry;
    bool have_proto, have_addr, have_cmd;
    uint32_t skipped;                  // malformed/unsupported entries dropped
} ir_file_parser_t;

void ir_file_parser_init(ir_file_parser_t *p);
// Feed one NUL-terminated line (trailing \r tolerated). Returns true when the
// PREVIOUS entry completed (triggered by this line starting the next one).
bool ir_file_parser_line(ir_file_parser_t *p, const char *line, ir_file_entry_t *out);
// Flush at end-of-file; true if a final entry was emitted.
bool ir_file_parser_finish(ir_file_parser_t *p, ir_file_entry_t *out);

// Flipper protocol name -> enum. IR_PROTO_UNKNOWN for unsupported (e.g. NEC42).
// RC5X maps to IR_PROTO_RC5 (command bit 6 carries the S2 field, matching our
// encoder/decoder convention).
ir_protocol_t ir_file_protocol_from_name(const char *name);
#endif
```

- [ ] **Step 5: Write `src/db/ir_file.c`**

```c
// src/db/ir_file.c — pure logic, no Pico SDK.
#include "ir_file.h"
#include <string.h>
#include <stdlib.h>

static const struct { const char *name; ir_protocol_t proto; } k_names[] = {
    {"NEC", IR_PROTO_NEC},       {"NECext", IR_PROTO_NECEXT},
    {"Samsung32", IR_PROTO_SAMSUNG32},
    {"RC5", IR_PROTO_RC5},       {"RC5X", IR_PROTO_RC5},
    {"RC6", IR_PROTO_RC6},
    {"SIRC", IR_PROTO_SIRC},     {"SIRC15", IR_PROTO_SIRC15},
    {"SIRC20", IR_PROTO_SIRC20},
    {"Kaseikyo", IR_PROTO_KASEIKYO}, {"RCA", IR_PROTO_RCA},
};

ir_protocol_t ir_file_protocol_from_name(const char *name) {
    for (unsigned i = 0; i < sizeof k_names / sizeof k_names[0]; i++)
        if (strcmp(name, k_names[i].name) == 0) return k_names[i].proto;
    return IR_PROTO_UNKNOWN;
}

static const char *skip_ws(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

// Copy src into dst (max bytes incl. NUL), trimming trailing \r/space/tab.
static void copy_trim(char *dst, size_t max, const char *src) {
    size_t n = 0;
    while (src[n] && n < max - 1) { dst[n] = src[n]; n++; }
    dst[n] = 0;
    while (n > 0 && (dst[n-1] == '\r' || dst[n-1] == ' ' || dst[n-1] == '\t'))
        dst[--n] = 0;
}

// "EE 87 00 00" -> 0x87EE (little-endian byte list, 1..4 bytes).
static bool parse_hex_le(const char *s, uint32_t *out) {
    uint32_t v = 0;
    int i = 0;
    for (; i < 4; i++) {
        s = skip_ws(s);
        if (*s == 0 || *s == '\r') break;
        char *end;
        unsigned long b = strtoul(s, &end, 16);
        if (end == s || b > 0xFFu) return false;
        v |= (uint32_t)b << (8 * i);
        s = end;
    }
    if (i == 0) return false;
    *out = v;
    return true;
}

static bool entry_valid(const ir_file_parser_t *p) {
    if (!p->in_entry) return false;
    if (p->cur.is_raw) return p->cur.frequency > 0 && p->cur.timing_count >= 3;
    return p->have_proto && p->have_addr && p->have_cmd;
}

// Emit the pending entry if valid, count it as skipped if it existed but
// wasn't. Returns whether *out was written.
static bool emit_pending(ir_file_parser_t *p, ir_file_entry_t *out) {
    bool ok = entry_valid(p);
    if (ok) *out = p->cur;
    else if (p->in_entry) p->skipped++;
    p->in_entry = false;
    return ok;
}

void ir_file_parser_init(ir_file_parser_t *p) { memset(p, 0, sizeof *p); }

bool ir_file_parser_line(ir_file_parser_t *p, const char *line, ir_file_entry_t *out) {
    if (line[0] == '#') return false;              // entry separator / comment
    const char *colon = strchr(line, ':');
    if (!colon) return false;                      // blank or junk line
    char key[16];
    size_t klen = (size_t)(colon - line);
    if (klen == 0 || klen >= sizeof key) return false;
    memcpy(key, line, klen);
    key[klen] = 0;
    const char *val = skip_ws(colon + 1);

    bool emitted = false;
    if (strcmp(key, "name") == 0) {
        emitted = emit_pending(p, out);
        memset(&p->cur, 0, sizeof p->cur);
        p->have_proto = p->have_addr = p->have_cmd = false;
        copy_trim(p->cur.name, IR_FILE_MAX_NAME, val);
        p->in_entry = true;
    } else if (!p->in_entry) {
        // Header lines (Filetype/Version) or keys before any entry: ignore.
    } else if (strcmp(key, "type") == 0) {
        char t[8];
        copy_trim(t, sizeof t, val);
        p->cur.is_raw = strcmp(t, "raw") == 0;
    } else if (strcmp(key, "protocol") == 0) {
        char nm[16];
        copy_trim(nm, sizeof nm, val);
        p->cur.msg.protocol = ir_file_protocol_from_name(nm);
        p->have_proto = p->cur.msg.protocol != IR_PROTO_UNKNOWN;
    } else if (strcmp(key, "address") == 0) {
        p->have_addr = parse_hex_le(val, &p->cur.msg.address);
    } else if (strcmp(key, "command") == 0) {
        p->have_cmd = parse_hex_le(val, &p->cur.msg.command);
    } else if (strcmp(key, "frequency") == 0) {
        p->cur.frequency = (uint32_t)strtoul(val, NULL, 10);
    } else if (strcmp(key, "data") == 0) {
        const char *s = val;
        while (*s && p->cur.timing_count < IR_MAX_TIMINGS) {
            char *end;
            unsigned long us = strtoul(s, &end, 10);
            if (end == s) break;
            p->cur.timings[p->cur.timing_count++] = (uint32_t)us;
            s = end;
        }
        // Timings past IR_MAX_TIMINGS are ignored: they can't round-trip
        // through capture/TX buffers anyway (spec: cap, don't crash).
    }
    // duty_cycle and unknown keys: intentionally ignored.
    return emitted;
}

bool ir_file_parser_finish(ir_file_parser_t *p, ir_file_entry_t *out) {
    return emit_pending(p, out);
}
```

- [ ] **Step 6: Run tests — 8/8 pass** (`tools/test.ps1`).

- [ ] **Step 7: Commit**

```bash
git add -A && git commit -m "feat: Flipper .ir file parser with skip-counting"
```

---

### Task 5: .ir writer + round-trip tests

**Files:**
- Modify: `src/db/ir_file.h`, `src/db/ir_file.c`, `tests/test_ir_file.c`

**Interfaces:**
- Consumes: `ir_protocol_name()` (Plan 1 — already emits Flipper vocabulary; RC5X entries write back as "RC5", an accepted equivalence since command bit 6 carries the distinction).
- Produces:
  - `uint32_t ir_file_format_header(char *buf, uint32_t max);` — writes `Filetype/Version` lines; returns bytes written, 0 if it didn't fit
  - `uint32_t ir_file_format_entry(const ir_file_entry_t *e, char *buf, uint32_t max);` — one `#`-prefixed entry block; returns bytes, 0 on overflow or unknown protocol

- [ ] **Step 1: Add the failing round-trip tests to `tests/test_ir_file.c`** (append inside `main` before `TEST_RETURN()`):

```c
    // ---- Writer round-trips (Task 5) ----
    static char fbuf[8192];
    uint32_t len = ir_file_format_header(fbuf, sizeof fbuf);
    ASSERT_TRUE(len > 0);
    ASSERT_TRUE(strstr(fbuf, "Filetype: IR signals file") == fbuf);

    ir_file_entry_t in;
    memset(&in, 0, sizeof in);
    strcpy(in.name, "Power");
    in.is_raw = false;
    in.msg.protocol = IR_PROTO_NECEXT;
    in.msg.address = 0x87EE;
    in.msg.command = 0xA25D;
    uint32_t elen = ir_file_format_entry(&in, fbuf + len, sizeof fbuf - len);
    ASSERT_TRUE(elen > 0);

    ir_file_entry_t raw;
    memset(&raw, 0, sizeof raw);
    strcpy(raw.name, "Zap");
    raw.is_raw = true;
    raw.frequency = 40000;
    raw.timing_count = 5;
    raw.timings[0] = 8996; raw.timings[1] = 4515; raw.timings[2] = 542;
    raw.timings[3] = 1701; raw.timings[4] = 542;
    uint32_t rlen = ir_file_format_entry(&raw, fbuf + len + elen, sizeof fbuf - len - elen);
    ASSERT_TRUE(rlen > 0);

    // Parse the formatted text back: split on '\n' and feed line by line.
    ir_file_parser_t rp;
    ir_file_parser_init(&rp);
    ir_file_entry_t back[4];
    unsigned nb = 0;
    char *save = fbuf;
    for (char *nl; (nl = strchr(save, '\n')) != NULL; save = nl + 1) {
        *nl = 0;
        if (ir_file_parser_line(&rp, save, &back[nb])) nb++;
    }
    if (ir_file_parser_finish(&rp, &back[nb])) nb++;

    ASSERT_EQ(nb, 2);
    ASSERT_EQ(rp.skipped, 0);
    ASSERT_TRUE(strcmp(back[0].name, "Power") == 0);
    ASSERT_EQ(back[0].msg.protocol, IR_PROTO_NECEXT);
    ASSERT_EQ(back[0].msg.address, 0x87EE);
    ASSERT_EQ(back[0].msg.command, 0xA25D);
    ASSERT_TRUE(back[1].is_raw);
    ASSERT_EQ(back[1].frequency, 40000);
    ASSERT_EQ(back[1].timing_count, 5);
    ASSERT_EQ(back[1].timings[3], 1701);

    // Unknown protocol refuses to format; tiny buffer refuses cleanly.
    ir_file_entry_t bad = in;
    bad.msg.protocol = IR_PROTO_UNKNOWN;
    ASSERT_EQ(ir_file_format_entry(&bad, fbuf, sizeof fbuf), 0);
    char tiny[16];
    ASSERT_EQ(ir_file_format_entry(&in, tiny, sizeof tiny), 0);
```

- [ ] **Step 2: Run tests — fails** (formatters undeclared).

- [ ] **Step 3: Add declarations to `src/db/ir_file.h`** (before `#endif`):

```c
// Writer: Flipper-compatible text. Both return bytes written (no NUL
// accounting surprises: the NUL is written but not counted), or 0 when the
// buffer is too small or the entry is not representable (unknown protocol).
uint32_t ir_file_format_header(char *buf, uint32_t max);
uint32_t ir_file_format_entry(const ir_file_entry_t *e, char *buf, uint32_t max);
```

- [ ] **Step 4: Implement in `src/db/ir_file.c`** (append; add `#include <stdio.h>` at the top):

```c
uint32_t ir_file_format_header(char *buf, uint32_t max) {
    int n = snprintf(buf, max, "Filetype: IR signals file\nVersion: 1\n");
    return (n > 0 && (uint32_t)n < max) ? (uint32_t)n : 0;
}

uint32_t ir_file_format_entry(const ir_file_entry_t *e, char *buf, uint32_t max) {
    int n;
    if (!e->is_raw) {
        if (e->msg.protocol == IR_PROTO_UNKNOWN || e->msg.protocol >= IR_PROTO_COUNT)
            return 0;
        unsigned a = e->msg.address, c = e->msg.command;
        n = snprintf(buf, max,
            "#\nname: %s\ntype: parsed\nprotocol: %s\n"
            "address: %02X %02X %02X %02X\ncommand: %02X %02X %02X %02X\n",
            e->name, ir_protocol_name(e->msg.protocol),
            a & 0xFFu, (a >> 8) & 0xFFu, (a >> 16) & 0xFFu, (a >> 24) & 0xFFu,
            c & 0xFFu, (c >> 8) & 0xFFu, (c >> 16) & 0xFFu, (c >> 24) & 0xFFu);
        return (n > 0 && (uint32_t)n < max) ? (uint32_t)n : 0;
    }
    n = snprintf(buf, max,
        "#\nname: %s\ntype: raw\nfrequency: %lu\nduty_cycle: 0.330000\ndata:",
        e->name, (unsigned long)e->frequency);
    if (n <= 0 || (uint32_t)n >= max) return 0;
    uint32_t len = (uint32_t)n;
    for (uint32_t i = 0; i < e->timing_count; i++) {
        n = snprintf(buf + len, max - len, " %lu", (unsigned long)e->timings[i]);
        if (n <= 0 || len + (uint32_t)n >= max) return 0;
        len += (uint32_t)n;
    }
    n = snprintf(buf + len, max - len, "\n");
    if (n <= 0 || len + (uint32_t)n >= max) return 0;
    return len + (uint32_t)n;
}
```

- [ ] **Step 5: Run tests — 8/8 binaries pass** (`ir_file` now covers parser + writer).

- [ ] **Step 6: Commit**

```bash
git add -A && git commit -m "feat: .ir writer with parse round-trip tests"
```

---

### Task 6: Directory index + button listing (sort logic pure, FatFs thin)

**Files:**
- Create: `src/db/db_sort.h`, `src/db/db_sort.c`, `src/db/db_index.h`, `src/db/db_index.c`, `tests/test_db_sort.c`
- Modify: `tests/CMakeLists.txt`, `CMakeLists.txt`

**Interfaces:**
- Consumes: FatFs (`f_opendir/f_readdir/f_open/f_gets/f_close`, `FILINFO`, `AM_DIR/AM_HID/AM_SYS`), `ir_file` parser (Task 4).
- Produces (Task 7 relies on these exact names):
  - `db_sort.h`: `#define DB_MAX_ENTRIES 200` / `#define DB_NAME_MAX 64` / `typedef struct { char name[DB_NAME_MAX]; bool is_dir; } db_entry_t;` / `typedef struct { db_entry_t e[DB_MAX_ENTRIES]; uint32_t count; uint32_t dropped; } db_listing_t;` / `int db_entry_cmp(const void *a, const void *b);` / `void db_listing_sort(db_listing_t *l);` / `bool db_name_is_ir(const char *name);`
  - `db_index.h`: `bool db_index_list(const char *path, db_listing_t *out);` / `#define DB_MAX_BUTTONS 64` / `typedef struct { char names[DB_MAX_BUTTONS][IR_FILE_MAX_NAME]; uint32_t count; uint32_t skipped; uint32_t dropped; } db_buttons_t;` / `bool db_buttons_list(const char *path, db_buttons_t *out);` / `bool db_button_load(const char *path, uint32_t index, ir_file_entry_t *out);`

- [ ] **Step 1: Write the failing test `tests/test_db_sort.c`**

```c
#include "test_util.h"
#include "db_sort.h"
#include <string.h>

int main(void) {
    db_listing_t l;
    l.count = 4;
    l.dropped = 0;
    strcpy(l.e[0].name, "zeta.ir");   l.e[0].is_dir = false;
    strcpy(l.e[1].name, "Alpha");     l.e[1].is_dir = true;
    strcpy(l.e[2].name, "beta.ir");   l.e[2].is_dir = false;
    strcpy(l.e[3].name, "gamma");     l.e[3].is_dir = true;

    db_listing_sort(&l);

    // Directories first, then files; case-insensitive alphabetical within each.
    ASSERT_TRUE(strcmp(l.e[0].name, "Alpha") == 0);
    ASSERT_TRUE(l.e[0].is_dir);
    ASSERT_TRUE(strcmp(l.e[1].name, "gamma") == 0);
    ASSERT_TRUE(strcmp(l.e[2].name, "beta.ir") == 0);
    ASSERT_TRUE(!l.e[2].is_dir);
    ASSERT_TRUE(strcmp(l.e[3].name, "zeta.ir") == 0);

    ASSERT_TRUE(db_name_is_ir("tv.ir"));
    ASSERT_TRUE(db_name_is_ir("TV.IR"));
    ASSERT_TRUE(!db_name_is_ir("tv.txt"));
    ASSERT_TRUE(!db_name_is_ir(".ir"));      // needs a stem
    ASSERT_TRUE(!db_name_is_ir("ir"));

    TEST_RETURN();
}
```

Register in `tests/CMakeLists.txt`:

```cmake
add_executable(test_db_sort test_db_sort.c ${SRC}/db/db_sort.c)
target_include_directories(test_db_sort PRIVATE ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME db_sort COMMAND test_db_sort)
```

- [ ] **Step 2: Run tests — fails** (db_sort.h missing).

- [ ] **Step 3: Write `src/db/db_sort.h` + `.c`** (pure logic):

```c
// src/db/db_sort.h — directory-listing types + ordering (pure logic).
#ifndef DB_SORT_H
#define DB_SORT_H
#include <stdint.h>
#include <stdbool.h>

#define DB_MAX_ENTRIES 200u
#define DB_NAME_MAX    64u    // FatFs LFN names longer than this are dropped
                              // (truncating would break reopening the path)

typedef struct { char name[DB_NAME_MAX]; bool is_dir; } db_entry_t;
typedef struct {
    db_entry_t e[DB_MAX_ENTRIES];
    uint32_t count;
    uint32_t dropped;         // over-cap or over-length entries not listed
} db_listing_t;

int  db_entry_cmp(const void *a, const void *b);  // dirs first, then name (ci)
void db_listing_sort(db_listing_t *l);
bool db_name_is_ir(const char *name);             // "*.ir", case-insensitive
#endif
```

```c
// src/db/db_sort.c
#include "db_sort.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

int db_entry_cmp(const void *pa, const void *pb) {
    const db_entry_t *a = pa, *b = pb;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    const char *x = a->name, *y = b->name;
    while (*x && *y) {
        int cx = tolower((unsigned char)*x), cy = tolower((unsigned char)*y);
        if (cx != cy) return cx - cy;
        x++; y++;
    }
    return (unsigned char)*x - (unsigned char)*y;
}

void db_listing_sort(db_listing_t *l) {
    qsort(l->e, l->count, sizeof l->e[0], db_entry_cmp);
}

bool db_name_is_ir(const char *name) {
    size_t n = strlen(name);
    return n > 3 && name[n-3] == '.' &&
           tolower((unsigned char)name[n-2]) == 'i' &&
           tolower((unsigned char)name[n-1]) == 'r';
}
```

- [ ] **Step 4: Run tests — 9/9 pass.**

- [ ] **Step 5: Write `src/db/db_index.h` + `.c`** (FatFs-backed; not host-tested — the logic lives in db_sort and ir_file, both already covered):

```c
// src/db/db_index.h — thumb-drive .ir database access (FatFs-backed).
// Listing is on-demand per directory; button access re-parses the file
// (files are small; no cache, no allocation).
#ifndef DB_INDEX_H
#define DB_INDEX_H
#include "db_sort.h"
#include "ir_file.h"

#define DB_MAX_BUTTONS 64u

typedef struct {
    char names[DB_MAX_BUTTONS][IR_FILE_MAX_NAME];
    uint32_t count;
    uint32_t skipped;    // malformed/unsupported entries in the file
    uint32_t dropped;    // valid entries beyond DB_MAX_BUTTONS
} db_buttons_t;

// List directories + *.ir files at path (e.g. "0:/"), sorted dirs-first.
// False if the directory can't be opened (unmounted, bad path).
bool db_index_list(const char *path, db_listing_t *out);

// Names of all valid entries in one .ir file.
bool db_buttons_list(const char *path, db_buttons_t *out);

// Load the index'th valid entry (same ordering as db_buttons_list).
bool db_button_load(const char *path, uint32_t index, ir_file_entry_t *out);
#endif
```

```c
// src/db/db_index.c
#include "db_index.h"
#include "ff.h"
#include <string.h>

// Raw .ir "data:" lines routinely run to thousands of characters — one line
// buffer for the whole module (single-threaded main loop).
static char s_line[8192];
static ir_file_entry_t s_scratch;

bool db_index_list(const char *path, db_listing_t *out) {
    out->count = 0;
    out->dropped = 0;
    DIR dir;
    FILINFO fi;
    if (f_opendir(&dir, path) != FR_OK) return false;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fattrib & (AM_HID | AM_SYS)) continue;
        bool is_dir = (fi.fattrib & AM_DIR) != 0;
        if (!is_dir && !db_name_is_ir(fi.fname)) continue;
        if (strlen(fi.fname) >= DB_NAME_MAX || out->count >= DB_MAX_ENTRIES) {
            out->dropped++;
            continue;
        }
        db_entry_t *e = &out->e[out->count++];
        strcpy(e->name, fi.fname);
        e->is_dir = is_dir;
    }
    f_closedir(&dir);
    db_listing_sort(out);
    return true;
}

// Run the parser over a file, invoking cb for every valid entry (in file
// order). cb returns false to stop early. Returns false only on open failure.
typedef bool (*entry_cb_t)(const ir_file_entry_t *e, uint32_t idx, void *ctx);

static bool parse_file(const char *path, entry_cb_t cb, void *ctx, uint32_t *skipped) {
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return false;
    ir_file_parser_t p;
    ir_file_parser_init(&p);
    uint32_t idx = 0;
    bool go = true;
    while (go && f_gets(s_line, sizeof s_line, &f)) {
        // f_gets keeps the trailing \n; the parser trims \r and the \n is
        // stripped here so key matching sees clean lines.
        size_t n = strlen(s_line);
        if (n && s_line[n-1] == '\n') s_line[n-1] = 0;
        if (ir_file_parser_line(&p, s_line, &s_scratch))
            go = cb(&s_scratch, idx++, ctx);
    }
    if (go && ir_file_parser_finish(&p, &s_scratch))
        cb(&s_scratch, idx++, ctx);
    if (skipped) *skipped = p.skipped;
    f_close(&f);
    return true;
}

static bool collect_name(const ir_file_entry_t *e, uint32_t idx, void *ctx) {
    db_buttons_t *out = ctx;
    if (idx >= DB_MAX_BUTTONS) { out->dropped++; return true; }
    strcpy(out->names[idx], e->name);
    out->count = idx + 1;
    return true;
}

bool db_buttons_list(const char *path, db_buttons_t *out) {
    memset(out, 0, sizeof *out);
    return parse_file(path, collect_name, out, &out->skipped);
}

typedef struct { uint32_t want; ir_file_entry_t *dst; bool found; } load_ctx_t;

static bool pick_entry(const ir_file_entry_t *e, uint32_t idx, void *ctx) {
    load_ctx_t *lc = ctx;
    if (idx != lc->want) return true;
    *lc->dst = *e;
    lc->found = true;
    return false;                        // stop parsing
}

bool db_button_load(const char *path, uint32_t index, ir_file_entry_t *out) {
    load_ctx_t lc = { index, out, false };
    if (!parse_file(path, pick_entry, &lc, NULL)) return false;
    return lc.found;
}
```

- [ ] **Step 6: Wire into `CMakeLists.txt`** — sources `src/db/ir_file.c src/db/db_sort.c src/db/db_index.c`; include path gains `src/db`:

```cmake
target_include_directories(wiliir PRIVATE src src/ir src/db src/usb third_party/fatfs third_party/segger_rtt)
```

- [ ] **Step 7: Build + host tests** — Build OK; 9/9.

- [ ] **Step 8: Commit**

```bash
git add -A && git commit -m "feat: db index — sorted dir listings + .ir button list/load"
```

---

### Task 7: LVGL nav shell + home + DB browser, end-to-end loopback-verified

**Files:**
- Create: `src/ui/nav.h`, `src/ui/nav.c`, `src/ui/screen_home.h`, `src/ui/screen_home.c`, `src/ui/screen_browser.h`, `src/ui/screen_browser.c`, `src/db/ir_file_send.h`, `src/db/ir_file_send.c`
- Modify: `src/main.c`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `db_index_list/db_buttons_list/db_button_load` (Task 6), `usb_store_mounted` (Task 3), `ir_encode`/`ir_tx_send` (Plan 1), LVGL v9 (`lv_list_create`, `lv_list_add_button`, `lv_list_add_text`, `lv_button_create`, `lv_label_create`, `LV_SYMBOL_DIRECTORY/FILE/PLAY`).
- Produces:
  - `nav.h`: `typedef enum { SCREEN_HOME = 0, SCREEN_BROWSER = 1 } app_screen_t;` + `nav_request/nav_take_request/nav_current/nav_set_current` (subghz signatures)
  - `void screen_home_create(void);`
  - `void screen_browser_create(void);` / `void screen_browser_poll(void);`
  - `bool ir_file_entry_send(const ir_file_entry_t *e);` — parsed → encode+TX @38 kHz; raw → TX @ file frequency (38 kHz fallback if 0)

- [ ] **Step 1: Write `src/ui/nav.h` + `nav.c`** — the subghz pattern with our two screens:

```c
// src/ui/nav.h — one-slot screen-switch request queue (subghz pattern).
#ifndef NAV_H
#define NAV_H
typedef enum { SCREEN_HOME = 0, SCREEN_BROWSER = 1 } app_screen_t;
void         nav_request(app_screen_t s);          // a screen button calls this
int          nav_take_request(app_screen_t *out);  // 1 + writes *out if pending
app_screen_t nav_current(void);
void         nav_set_current(app_screen_t s);
#endif
```

```c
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
```

- [ ] **Step 2: Write `src/ui/screen_home.h` + `.c`**

```c
// src/ui/screen_home.h
#ifndef SCREEN_HOME_H
#define SCREEN_HOME_H
void screen_home_create(void);
#endif
```

```c
// src/ui/screen_home.c — landing screen. LEARN and REMOTES ship in Plan 3;
// their tiles exist but are disabled so the layout doesn't shift later.
#include "ui/screen_home.h"
#include "ui/nav.h"
#include "lvgl.h"

static void go_browser(lv_event_t *e) { (void)e; nav_request(SCREEN_BROWSER); }

static lv_obj_t *tile(lv_obj_t *scr, int y, const char *txt,
                      lv_event_cb_t cb, bool enabled) {
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_size(b, 300, 70);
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
    tile(scr, 30,  "LEARN  (Plan 3)",   NULL,       false);
    tile(scr, 120, "BROWSE DB",         go_browser, true);
    tile(scr, 210, "REMOTES  (Plan 3)", NULL,       false);
}
```

- [ ] **Step 3: Write `src/db/ir_file_send.h` + `.c`**

```c
// src/db/ir_file_send.h — transmit a .ir entry via the Plan 1 TX engine.
#ifndef IR_FILE_SEND_H
#define IR_FILE_SEND_H
#include "ir_file.h"
// Parsed entries: encode at 38 kHz. Raw entries: transmit their file-declared
// carrier (38 kHz when the file omitted it). False if TX is busy, the entry
// doesn't encode, or timings are empty.
bool ir_file_entry_send(const ir_file_entry_t *e);
#endif
```

```c
// src/db/ir_file_send.c
#include "ir_file_send.h"
#include "ir/ir_encode.h"
#include "ir/ir_tx.h"

bool ir_file_entry_send(const ir_file_entry_t *e) {
    if (e->is_raw)
        return e->timing_count > 0 &&
               ir_tx_send(e->timings, e->timing_count,
                          e->frequency ? e->frequency : 38000u);
    static uint32_t durs[IR_MAX_TIMINGS];
    uint32_t n = ir_encode(&e->msg, durs, IR_MAX_TIMINGS);
    return n > 0 && ir_tx_send(durs, n, 38000u);
}
```

- [ ] **Step 4: Write `src/ui/screen_browser.h` + `.c`**

```c
// src/ui/screen_browser.h
#ifndef SCREEN_BROWSER_H
#define SCREEN_BROWSER_H
void screen_browser_create(void);
void screen_browser_poll(void);   // call each loop while the browser is current
#endif
```

```c
// src/ui/screen_browser.c — thumb-drive .ir database browser.
// Directory mode lists folders + .ir files; button mode lists one file's
// entries. Tap = descend / transmit. BACK walks up (and finally home);
// unplugging the drive drops to an "Insert USB drive" banner.
#include "ui/screen_browser.h"
#include "ui/nav.h"
#include "db/db_index.h"
#include "db/ir_file_send.h"
#include "usb/usb_store.h"
#include "platform/diag.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define BROWSER_PATH_MAX 224

static char s_path[BROWSER_PATH_MAX] = "0:/";
static char s_file[BROWSER_PATH_MAX + DB_NAME_MAX];
static bool s_buttons_mode;
static bool s_was_mounted;
static db_listing_t s_list;       // ~13 KB static, single instance
static db_buttons_t s_btns;
static ir_file_entry_t s_entry;   // ~2.3 KB scratch for taps

static void rebuild(void);

static void on_home(lv_event_t *e) { (void)e; nav_request(SCREEN_HOME); }

// "0:/a/b" -> "0:/a"; stops at the "0:/" root.
static void path_up(char *path) {
    char *last = strrchr(path, '/');
    if (!last || last == path + 2) { path[3] = 0; return; }
    *last = 0;
}

static void on_back(lv_event_t *e) {
    (void)e;
    if (s_buttons_mode) s_buttons_mode = false;
    else if (strcmp(s_path, "0:/") != 0) path_up(s_path);
    else { nav_request(SCREEN_HOME); return; }
    rebuild();
}

static void on_entry(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= s_list.count) return;
    const db_entry_t *en = &s_list.e[i];
    size_t len = strlen(s_path);
    bool slash = s_path[len - 1] == '/';
    if (en->is_dir) {
        if (len + !slash + strlen(en->name) + 1 > sizeof s_path) return;
        if (!slash) strcat(s_path, "/");
        strcat(s_path, en->name);
    } else {
        snprintf(s_file, sizeof s_file, "%s%s%s", s_path, slash ? "" : "/", en->name);
        s_buttons_mode = true;
    }
    rebuild();
}

static void on_button(lv_event_t *e) {
    uint32_t i = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (!db_button_load(s_file, i, &s_entry)) {
        DIAG("browser: load entry %lu failed\n", (unsigned long)i);
        return;
    }
    bool ok = ir_file_entry_send(&s_entry);
    DIAG("browser: send [%s] %s\n", s_entry.name, ok ? "ok" : "busy/fail");
}

static void header(lv_obj_t *scr, const char *title) {
    lv_obj_t *back = lv_button_create(scr);
    lv_obj_set_size(back, 70, 40);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 4, 4);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, "BACK");
    lv_obj_center(bl);

    lv_obj_t *home = lv_button_create(scr);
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

static void rebuild(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    if (!usb_store_mounted()) {
        header(scr, "DB Browser");
        lv_obj_t *l = lv_label_create(scr);
        lv_label_set_text(l, "Insert USB drive");
        lv_obj_center(l);
        return;
    }
    lv_obj_t *list = lv_list_create(scr);
    lv_obj_set_size(list, 470, 260);
    lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, -4);
    if (s_buttons_mode) {
        header(scr, s_file);
        if (!db_buttons_list(s_file, &s_btns)) {
            lv_list_add_text(list, "read error");
            return;
        }
        for (uint32_t i = 0; i < s_btns.count; i++) {
            lv_obj_t *b = lv_list_add_button(list, LV_SYMBOL_PLAY, s_btns.names[i]);
            lv_obj_add_event_cb(b, on_button, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
        if (s_btns.skipped) lv_list_add_text(list, "(unsupported entries hidden)");
        if (s_btns.dropped) lv_list_add_text(list, "(list truncated)");
    } else {
        header(scr, s_path);
        if (!db_index_list(s_path, &s_list)) {
            lv_list_add_text(list, "read error");
            return;
        }
        for (uint32_t i = 0; i < s_list.count; i++) {
            lv_obj_t *b = lv_list_add_button(list,
                s_list.e[i].is_dir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE,
                s_list.e[i].name);
            lv_obj_add_event_cb(b, on_entry, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
        if (s_list.dropped) lv_list_add_text(list, "(listing truncated)");
    }
}

void screen_browser_create(void) {
    s_was_mounted = usb_store_mounted();
    rebuild();
}

void screen_browser_poll(void) {
    bool m = usb_store_mounted();
    if (m == s_was_mounted) return;
    s_was_mounted = m;
    if (!m) {
        s_buttons_mode = false;
        strcpy(s_path, "0:/");
    }
    rebuild();
}
```

- [ ] **Step 5: Rework `src/main.c` into the nav shell** — includes:

```c
#include "ui/nav.h"
#include "ui/screen_home.h"
#include "ui/screen_browser.h"
```

Replace the hello-label block (after `lvgl_port_init();`) with:

```c
    screen_home_create();
    nav_set_current(SCREEN_HOME);
```

In the main loop, after `usb_store_task();` add:

```c
        app_screen_t want;
        if (nav_take_request(&want) && want != nav_current()) {
            lv_obj_clean(lv_screen_active());
            if (want == SCREEN_HOME) screen_home_create();
            else                     screen_browser_create();
            nav_set_current(want);
        }
        if (nav_current() == SCREEN_BROWSER) screen_browser_poll();
```

Keep the live-decode DIAG block and the selftest exactly as they are — the live decoder now doubles as the end-to-end verifier (our own TSOP hears what the browser transmits).

- [ ] **Step 6: Wire into `CMakeLists.txt`** — sources `src/ui/nav.c src/ui/screen_home.c src/ui/screen_browser.c src/db/ir_file_send.c`.

- [ ] **Step 7: Build + host tests** — Build OK; 9/9.

- [ ] **Step 8: (hardware) End-to-end: browse the stick, tap a code, hear ourselves**

Flash; on the LCD: HOME → BROWSE DB → navigate into an IRDB folder → open a `.ir` file → tap a **parsed** button.
Expected on RTT: `browser: send [<name>] ok` immediately followed by the live decoder printing the SAME protocol/address/command the file declares (the on-board receiver hears our own transmission — this is the closing of the loop: file → parse → encode → TX → capture → decode).
Also verify: tap a **raw** entry (decoder may print RAW or a decode — either is fine, edge count should be plausible); pull the stick mid-browse (banner appears); reinsert (listing returns after touching BACK/HOME — `screen_browser_poll` rebuilds on the mount edge).
Note: touch taps on hardware need a finger — if no human is present for this step, verify what is verifiable (screens render, banner state via RTT mount logs) and report the tap test as pending.

- [ ] **Step 9: Commit**

```bash
git add -A && git commit -m "feat: LVGL nav shell + home + .ir database browser with tap-to-send"
```

---

### Task 8: Docs + carried-over docs fixes

**Files:**
- Modify: `README.md`, `CLAUDE.md`, `docs/harvest.md`, `docs/hardware-notes.md`, `src/ir/ir_capture.pio`

**Interfaces:** none — docs + comments only.

- [ ] **Step 1: `README.md`** — move "load an IR database from a USB thumb drive (Flipper-IRDB format)" from planned to done (describe: hotplug FAT32 mount, browse by folder, tap-to-transmit, parsed + raw entries). Add a "Supported protocols" line: NEC, NECext, Samsung32, RC5/RC5X, RC6, SIRC/SIRC15/SIRC20, Kaseikyo, RCA — and state explicitly: `NEC42/NEC42ext .ir entries are not supported and are skipped (counted, shown as "(unsupported entries hidden)")`. Update the test-binary count (9) and boot behavior (selftest → home screen).

- [ ] **Step 2: `docs/harvest.md`** — add rows:

| WiliIR file | wilibsp target | Depends on |
|---|---|---|
| `src/usb/usb_{core,hcd,hub,msc,parse}.{c,h}` | `bsp/usbhost/` | Pico SDK only (self-contained vendored driver, polled) |
| `src/usb/msc_disk.c`, `src/usb/usb_store.{c,h}` | `bsp/usbhost/` | usbmsc + FatFs + `platform/ioexp.h` (`ioexp_usb_pwr`) + `platform/diag.h` |
| `src/db/ir_file.{c,h}`, `src/db/db_sort.{c,h}` | `bsp/ir/` (pure; tests travel) | C11 stdlib + `ir_types.h` |
| `src/db/db_index.{c,h}`, `src/db/ir_file_send.{c,h}` | app-level (not BSP) | FatFs + ir engine |

and note: **`ioexp_usb_pwr()` (HP1 = P0_0, HP2 = P1_4) must travel with any USB-host harvest**, exactly like `ioexp_ir_pwr()` for IR.

- [ ] **Step 3: `docs/hardware-notes.md`** — add a "USB host bring-up (Plan 2)" section: HP1/HP2 power gates (expander bits, which physical port the drive enumerated on), mount behavior, and whether any `ir_capture: overrun` was ever observed with USB active (Task 2/3/7 RTT evidence).

- [ ] **Step 4: `src/ir/ir_capture.pio`** — reword the inaccurate underflow comment (Plan 1 final-review carry-over). Replace the sentence "On counter underflow the pushed value saturates near 0xFFFFFFFF -> software reads it as idle." with:

```
; Long levels push values growing toward 0xFFFFFFFF; software treats anything
; >= 0x40000000 (IR_SAT_US) as idle. At true counter underflow (~71 min of one
; unbroken level) the program pushes 0 and a spurious 0-length opposite-level
; word — both are filtered by IR_NOISE_US with mark/space parity preserved.
```

- [ ] **Step 5: `CLAUDE.md`** — fix the SM wording (final-review carry-over): "capture = SM0, TX = SM1" is a consequence of init order (`ir_capture_init` before `ir_tx_init`), not a hardware fact — say so in one clause. Add the USB module + FatFs to the repo map lines and the stick prerequisite to the command table notes.

- [ ] **Step 6: Build + host tests** (comment edit touches a .pio that regenerates a header) — Build OK; 9/9.

- [ ] **Step 7: Commit**

```bash
git add -A && git commit -m "docs: Plan 2 status, USB harvest rows, capture underflow comment fix"
```

---

## Plan 2 exit criteria

- `tools/test.ps1`: 9 host test binaries, 100% pass (parser, writer round-trip, sort logic join the Plan 1 seven).
- `tools/build.ps1`: clean build.
- On hardware: stick hotplug mounts/unmounts cleanly (RTT evidence); DB browser walks a real Flipper-IRDB tree; tapping a parsed button transmits and **our own receiver decodes it back to the file's exact protocol/address/command** (RTT evidence); boot selftest still 10/10; `ir_capture_overruns()` stays 0 through USB activity.
- `docs/hardware-notes.md` records the USB findings (port power gates, which port, hub behavior) — retiring spec §11's CH334F question.
- Deferred (unchanged from Plan 1): real-remote golden fixtures need a human with remotes; browser tap test needs a finger on the touchscreen if no human was present at Task 7.
- Plan 3 (Learn screen, universal remote builder, settings, polish) is next.
