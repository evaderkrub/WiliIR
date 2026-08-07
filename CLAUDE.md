# WiliIR — agent orientation

Bare-metal FreeWili 2 (RP2350B) firmware: an IR receive/decode/transmit
toolset (Plan 1: TX→RX loopback verified, 10/10 protocols, plus real-remote
golden fixtures — `tests/test_ir_golden.c` pins three real-remote captures
and a RAW negative) and a USB thumb-drive `.ir` database (Plan 2: FatFs
mount, DB browser, tap-to-transmit — bench-verified 2026-07-05 evening) are
both hardware-verified. Plan 3 (Learn screen, user-built universal remotes,
Settings) is implemented and bench-verified 2026-07-06, with two named
exceptions that are implemented but NOT hardware-verified: the
`usb_store` mount-retry path (the bench session's first mount always
succeeded, so the retry path was never exercised) and the stack high-water
mark (not measured this session). See `docs/hardware-notes.md` for the
evidence baseline.

Read [`docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md`](docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md)
for the design and [`docs/harvest.md`](docs/harvest.md) for the BSP
extraction contract (`src/ir/` → `wilibsp/bsp/ir/`, `src/usb/` →
`wilibsp/bsp/usbhost/`). Verified on-hardware findings live in
[`docs/hardware-notes.md`](docs/hardware-notes.md).

## Repo map

- `src/ir/` — capture/decode/encode/TX engine (harvested into `wilibsp`
  `bsp/ir/` 2026-07-06, bench-verified there via `apps/hello_ir`).
- `src/usb/` — vendored polled USB host driver (`usb_core/hcd/hub/msc/parse`)
  + `msc_disk.c` FatFs diskio glue + `usb_store.{c,h}` mount manager
  (harvested into `wilibsp` `bsp/usbhost/` 2026-07-06, bench-verified there
  via `apps/hello_usbdrive`; see `docs/harvest.md`).
- `third_party/fatfs/` — vendored FatFs (R0.15b) sitting on `msc_disk.c`.
- `src/db/` — `.ir` parser/writer + directory index/sort (pure logic in
  `ir_file`/`db_sort`/`ir_resolve`; FatFs-backed `db_index`/`ir_file_write`
  are app-level). `ir_file_send` was replaced by `ir_resolve` (pure
  entry→timings resolver) + `app/ir_sender.c` (polled, settings-aware TX
  with repeats).
- `src/app/` — app glue: `settings`/`settings_store` (TX carrier + repeat
  prefs, `/appdata/wiliir/wiliir.cfg`), `ir_sender`, `led_flash` (WS2812 activity blip),
  `assign` (pending assign-to-remote target).
- `src/remote/` — user-built universal remotes: `remote_model` (pure
  stream-rewrite: delete/rename/replace) + `remote_store`
  (`/appdata/wiliir/remotes/*.ir` list/create/append/modify, FatFs).
- `src/ui/` — LVGL v9 nav shell: Home, DB Browser, Learn (live capture +
  PSRAM signal trace + replay/save/assign), Remote (universal-remote grid),
  Settings screens, plus shared `ui_common` helpers.
- `src/platform/psram_layout.h` — single source of truth for the PSRAM
  carve-out map (Learn trace framebuffer + the three FatFs scratch buffers
  below).

## Commands

| Command | Purpose |
|---|---|
| `powershell -File tools/build.ps1` | configure + build `wiliir.uf2`/`.elf` |
| `powershell -File tools/flash.ps1` | OpenOCD SWD program + verify + reset |
| `powershell -File tools/rtt.ps1` | live SEGGER RTT console (Ctrl+C to stop) |
| `powershell -File tools/test.ps1` | host unit tests (MinGW GCC + Ninja + CTest), 14 binaries |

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
tight on a 512 KB (0x80000) RP2350 RAM budget shared with `copy_to_ram`
.text/.data/.bss, LVGL, and the app's static buffers. It fell to ~3.6 KB
free by the end of Plan 3 Task 10 (Settings), well under the 20 KB review
threshold — Task 11 relocated three CPU-only FatFs scratch buffers
(`screen_browser.c`'s `db_listing_t`, `db_index.c`'s 8 KB line buffer,
`ir_file_write.c`'s 8 KB format buffer, ~29 KB combined) from `.bss` into
PSRAM carve-outs (see `src/platform/psram_layout.h`), reclaiming free SRAM
to **32,936 B (~32 KiB)** (measured via `arm-none-eabi-size -A wiliir.elf`:
`.ram_vector_table`+`.text`+`.data`+`.bss`+`.heap`+`.stack_dummy` vs. the
512 KB RAM region). Re-measure before adding more Plan 3/4 features (more
LVGL widgets, remote builder screens); don't assume this margin holds, and
don't move anything DMA-fed into PSRAM (only CPU-accessed scratch is safe
there).
Read and follow the repository's [AGENTS.md](AGENTS.md) before making changes.
