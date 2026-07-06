# BSP harvest contract — `src/ir/` → `wilibsp/bsp/ir/`

This is the side goal from the design spec (§1 item 6, §5 "harvest
contract"): every hardware-facing IR module is written so `wilibsp`'s
`freewili2-add-driver` skill can lift it into `bsp/ir/` with minimal rework.
This doc is the map for doing that lift.

## Status: harvested 2026-07-06

The lift described below is done. `wilibsp` branch `harvest-ir-usbhost`
carries it in five commits: `e36b5fb` (pure IR engine + 11 host tests),
`bad5877` (capture/TX PIO drivers + `ioexp`/`board.h`/`fw2.h` wiring),
`1e21308` (`apps/hello_ir` demo, bench-verified: 6/6 NEC TX→RX loopback
pairs, `ovr 0`), `ea5ffb1` (`src/usb/` → `bsp/usbhost/` + FatFs R0.15b
vendoring), `ca551d9` (`apps/hello_usbdrive` demo, bench-verified: mount OK
+ full root listing + correct `.ir` count). Target locations:
`wilibsp/bsp/ir/` (this module map) and `wilibsp/bsp/usbhost/` (the USB
host stack below). One post-contract addition rode along beyond the
original map: `src/db/ir_resolve.{c,h}` (the pure entry→timings resolver
that replaced `ir_file_send`) travelled with `ir_file`/`db_sort` into
`bsp/ir/`, since it is pure and host-tested like its neighbors. See
`wilibsp/docs/hardware/catalog.md` and `wilibsp/docs/drivers/{ir,usbhost}.md`
for the harvested-side docs.

## Module map

| WiliIR file | wilibsp target | Depends on |
|---|---|---|
| `src/ir/ir_types.h`, `ir_protocols.{c,h}`, `ir_decode.{c,h}`, `ir_encode.{c,h}`, `ir_frame.{c,h}`, `ir_tx_pack.{c,h}` | `bsp/ir/` (pure logic + host tests come along unchanged) | nothing (C11 stdlib only — no Pico SDK, no platform headers) |
| `src/ir/ir_capture.{c,h}`, `ir_capture.pio` | `bsp/ir/` | `platform/board.h` (`PIN_IR_RX`), `platform/diag.h` (RTT `DIAG`), `platform/ioexp.h` (`ioexp_ir_pwr`), pio2 + 1 SM + 1 DMA channel |
| `src/ir/ir_tx.{c,h}`, `ir_tx.pio` | `bsp/ir/` | `platform/board.h` (`PIN_IR_TX`), `platform/diag.h`, pio2 + 1 SM + 1 DMA channel |
| `src/usb/usb_{core,hcd,hub,msc,parse}.{c,h}` | `bsp/usbhost/` | Pico SDK only (self-contained vendored driver, polled) |
| `src/usb/msc_disk.c`, `src/usb/usb_store.{c,h}` | `bsp/usbhost/` | usbmsc + FatFs + `platform/ioexp.h` (`ioexp_usb_pwr`) + `platform/diag.h` |
| `src/db/ir_file.{c,h}`, `src/db/db_sort.{c,h}`, `src/db/ir_resolve.{c,h}` (post-contract addition, harvested 2026-07-06) | `bsp/ir/` (pure; tests travel) | C11 stdlib + `ir_types.h` / `ir_file.h` |
| `src/db/db_index.{c,h}`, `src/db/ir_file_write.{c,h}` | app-level (not BSP) | FatFs + ir engine |

`src/app/`, `src/remote/`, and `src/ui/` are app-level and NOT part of the
BSP harvest; the `usb_store.c` mount-retry change (Task 11) rides along with
the `bsp/usbhost` harvest.

**`ioexp_usb_pwr()` (HP1 = P0_0, HP2 = P1_4) must travel with any USB-host
harvest**, exactly like `ioexp_ir_pwr()` for IR — see the power-gate callout
below.

The pure-logic group has **no hardware surface at all** — it is plain C11
operating on `uint32_t` timing arrays and `ir_message_t` structs, so it
compiles and passes its host tests unmodified wherever it lands.

The two driver files (`ir_capture`, `ir_tx`) are the only pieces that touch
the SDK. Both follow bsp convention already: `ir_*` naming, doc-comment
headers, explicit `init`/`start`/`stop` (no implicit global state beyond one
static instance), and pure logic (`ir_frame`, `ir_tx_pack`) kept out of the
driver files entirely.

## `board.h` additions required

wilibsp's `board.h` needs two new pin defines (copy straight from WiliIR's
`src/platform/board.h`):

```c
#define PIN_IR_TX  20   // IR transmitter LED (PIO carrier-modulated, pio2)
#define PIN_IR_RX  24   // IR receiver, TSOP-style demodulated envelope: idle HIGH, mark = LOW
```

## The power gate travels with the harvest

**The IR rail is power-gated at PCAL6524 P2 bit 0** (`IOEXP_IR_PWR`,
active-high, off at power-on) — this is not optional plumbing, it is load-
bearing. `ioexp_ir_pwr(bool)` (defined in `src/platform/ioexp.c` here) must
land in wilibsp's `platform/ioexp.c` alongside the existing `ioexp_mic_pwr`
so `bsp/ir/ir_capture.c` can call it from `ir_capture_init()` the way it does
today. Without it the receiver reads a permanently unpowered, stuck-LOW
line (see `docs/hardware-notes.md` root cause 1) — it is not a "nice to
have", the IR block does not function without it.

Note: `ir_capture_init()` applies **no explicit settle delay** after
`ioexp_ir_pwr(true)` before arming the PIO/DMA capture. That has worked on
this board only because display/LVGL bring-up (tens of milliseconds) runs
before `ir_capture_init()` in `main.c`'s boot sequence, giving the rail time
to stabilize incidentally. Any harvest consumer that calls `ir_capture_init()`
earlier in boot (before display bring-up, or in a minimal test harness)
should add an explicit settle delay after `ioexp_ir_pwr(true)` — don't rely
on the incidental ordering.

## PIO / IRQ policy

- **pio2** hosts both IR state machines: capture on SM0, TX carrier modulator
  on SM1. pio0 is free as a fallback if a future harvest consumer needs a
  different block.
- **2 DMA channels**, one per direction: an endless ring for capture, a
  one-shot streamer for TX duration words.
- **Polled, no IRQs** — matches the `gdo_capture`/`pdm_capture` precedent.
  The main loop calls `ir_capture_poll()`; nothing runs off a DMA or PIO
  interrupt.

## Tests to carry into `wilibsp/tests/`

All 9 host CTest binaries under `tests/` build only pure-logic files
(`ir_decode.c`, `ir_encode.c`, `ir_protocols.c`, `ir_frame.c`, `ir_tx_pack.c`,
plus Plan 2's `ir_file.c`, `db_sort.c`) against MinGW GCC — no Pico SDK, no
cross-compiler:

- `test_ir_nec`, `test_ir_pd` — NEC/NECext + shared pulse-distance decode.
- `test_ir_manchester` — RC5/RC6.
- `test_ir_kaseikyo` — Kaseikyo 48-bit.
- `test_ir_dispatch` — decoder dispatcher + `ir_decode_all` ambiguity.
- `test_ir_frame` — burst-to-frame gap logic.
- `test_ir_tx_pack` — duration → PIO FIFO word packing.
- `test_ir_file` — Flipper `.ir` parser/writer round-trips (`bsp/ir/` group).
- `test_db_sort` — directory-listing sort order (`bsp/ir/` group).

These carry over verbatim (same `tests/CMakeLists.txt` pattern subghz and
wilibsp already use for host tests).

## Demo app

The harvest's demo/usage app is Task 7's **live-decode loop** in
`src/main.c`: init capture, start it, poll each iteration, decode, print.
That loop (minus the WiliIR-specific self-test) is the reference
"init → start → poll → decode" usage for the catalog entry.

## Usage snippet (init → start → poll → decode; encode → send)

```c
#include "ir/ir_capture.h"
#include "ir/ir_decode.h"
#include "ir/ir_tx.h"
#include "ir/ir_encode.h"

ir_capture_init();                 // claims pio2 SM + DMA, powers IR rail
ir_tx_init(38000);                 // claims pio2 SM + DMA, default carrier
ir_capture_start();                // arm the capture ring

ir_frame_t frame;
if (ir_capture_poll(&frame)) {     // call every main-loop iteration
    ir_message_t msg;
    if (ir_decode(frame.durs, frame.count, &msg))
        /* msg.protocol / .address / .command */;
}

ir_message_t out = {IR_PROTO_NEC, 0x04, 0x08, false};
uint32_t durs[IR_MAX_TIMINGS];
uint32_t n = ir_encode(&out, durs, IR_MAX_TIMINGS);
if (n) ir_tx_send(durs, n, 38000);
```
