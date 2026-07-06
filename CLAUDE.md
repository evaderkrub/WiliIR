# WiliIR — agent orientation

Bare-metal FreeWili 2 (RP2350B) firmware: an IR receive/decode/transmit
toolset (Plan 1: TX→RX loopback verified, 10/10 protocols; real-remote golden
fixture pending) plus a USB thumb-drive `.ir` database (Plan 2: implemented —
FatFs mount, DB browser, tap-to-transmit — but not yet hardware-verified; no
USB stick was on hand during implementation, see `docs/hardware-notes.md`).
An LVGL universal-remote UI (Plan 3) is next.

Read [`docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md`](docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md)
for the design and [`docs/harvest.md`](docs/harvest.md) for the BSP
extraction contract (`src/ir/` → `wilibsp/bsp/ir/`, `src/usb/` →
`wilibsp/bsp/usbhost/`). Verified on-hardware findings live in
[`docs/hardware-notes.md`](docs/hardware-notes.md).

## Repo map

- `src/ir/` — capture/decode/encode/TX engine (harvest-ready, `bsp/ir/`).
- `src/usb/` — vendored polled USB host driver (`usb_core/hcd/hub/msc/parse`)
  + `msc_disk.c` FatFs diskio glue + `usb_store.{c,h}` mount manager
  (harvest-ready, `bsp/usbhost/`).
- `third_party/fatfs/` — vendored FatFs (R0.15b) sitting on `msc_disk.c`.
- `src/db/` — `.ir` parser/writer + directory index/sort (pure logic in
  `ir_file`/`db_sort`; FatFs-backed `db_index`/`ir_file_send` are app-level).
- `src/ui/` — LVGL v9 nav shell, Home, DB Browser screens.

## Commands

| Command | Purpose |
|---|---|
| `powershell -File tools/build.ps1` | configure + build `wiliir.uf2`/`.elf` |
| `powershell -File tools/flash.ps1` | OpenOCD SWD program + verify + reset |
| `powershell -File tools/rtt.ps1` | live SEGGER RTT console (Ctrl+C to stop) |
| `powershell -File tools/test.ps1` | host unit tests (MinGW GCC + Ninja + CTest), 9 binaries |

Note: exercising the DB Browser (mount/browse/tap-to-send) on real hardware
requires a FAT32 USB stick seated in one of the HP1/HP2 ports — without one,
`tools/rtt.ps1` will show the power gate coming up but no `usb: drive ready`
line, and the Browse DB screen stays on its "insert USB drive" state.

## Hardware invariants (don't relitigate these)

1. **pio2 = IR.** Capture (GPIO24) is SM0, TX carrier modulator (GPIO20) is
   SM1 — a consequence of init order (`ir_capture_init()` runs before
   `ir_tx_init()` in `main.c`), not a hardware requirement. pio0 is audio,
   pio1 is WS2812 LEDs — do not repurpose pio2 for anything else.
2. **Polled, no IRQs, for IR or USB.** The capture DMA ring, the TX DMA
   streamer, and the USB host driver are all drained/fed by polling from the
   main loop — matches the `gdo_capture`/`pdm_capture` precedent on this
   board. Don't wire up DMA, PIO, or USB interrupts.
3. **RTT-only diagnostics.** No UART/USB stdio; all boot and runtime logging
   goes through SEGGER RTT (`DIAG(...)`), read with `tools/rtt.ps1`.

One more that bites easily: the IR rail is power-gated behind the PCAL6524
I/O expander (P2 bit 0, `ioexp_ir_pwr()`), off at power-on — every IR driver
init path must turn it on before touching GPIO20/24. The two USB-A ports
(HP1/HP2) are gated the same way via `ioexp_usb_pwr()` — see `docs/harvest.md`.

## Build / memory

`-Os` (not `-O3`) is set globally via `CMAKE_C_FLAGS_RELEASE` overridden
before `project()` in the top-level `CMakeLists.txt` — SRAM headroom is
tight (~51 KB free after Plan 2, on a 512 KB RP2350 SRAM budget shared with
`copy_to_ram` .text/.rodata, LVGL, and static DB browser buffers). Re-measure
free SRAM before adding Plan 3 features (remote builder screens, more LVGL
widgets); don't assume the current margin holds.
