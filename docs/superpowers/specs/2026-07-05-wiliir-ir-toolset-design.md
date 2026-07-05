# WiliIR — FreeWili 2 IR Toolset: Design Spec

**Date:** 2026-07-05
**Status:** Approved by Dave (design review 2026-07-05)
**Repo:** `C:\~prj\Dropbox\vibeProjects\WiliIR` (standalone firmware repo, subghz-style)

## 1. Summary

Bare-metal firmware for the **FreeWili 2** (Raspberry Pi **RP2350B**) that turns
its IR transmitter (GPIO20), IR receiver (GPIO24), and 480×320 touch LCD into a
handheld IR tool:

1. **Receive anything** — PIO+DMA edge capture of any IR signal.
2. **Identify it** — decoder layer names the protocol and extracts address/command;
   undecodable signals stay usable as raw timings.
3. **Transmit anything** — protocol encoders and raw timing arrays both feed one
   PIO carrier-modulating transmitter.
4. **Thumb-drive database** — mount a USB flash drive, browse Flipper-IRDB `.ir`
   files, transmit any code from them.
5. **Universal remote builder** — LVGL touch remotes; each button assigned a code
   from the DB or a learned capture; remotes save to the drive as `.ir` files.
6. **Side goal: BSP harvestability** — every hardware-facing module written in
   `wilibsp/bsp/` convention, ready to lift into the board support package.

## 2. Decisions made (design review)

| Decision | Choice |
|---|---|
| Project home | Standalone repo in `WiliIR`, vendoring what it needs from `wilibsp` and `subghz` |
| Database format | Flipper `.ir` text format only (read **and** write — files round-trip with Flipper devices and the community Flipper-IRDB) |
| Universal remote UX | On-screen touch remote, user-built: grid of buttons, each assigned from DB or learned capture; layouts saved to the drive |
| IR receiver hardware | Demodulating TSOP-style receiver (fixed ~38 kHz bandpass, active-low demodulated envelope). Carrier is **assumed, not measured**; captures tagged with configured default |
| Engine architecture | **Unified raw-timing core** — one capture path, one TX path, protocol decode/encode as a pure-logic layer on top |
| Side goal | IR driver and USB/FatFs modules must be extractable into `wilibsp/bsp/` |

## 3. Hardware facts (from wilibsp docs)

| Part | Detail |
|---|---|
| MCU | RP2350B (48 GPIO, 16 MB flash, 8 MB APS6404L PSRAM memory-mapped) |
| IR TX | **GPIO20** (IR transmitter LED) — driver status TODO in BSP |
| IR RX | **GPIO24** (IR receiver, TSOP-style demodulating) — driver status TODO in BSP |
| Display | ST7796 480×320 SPI LCD on SPI1 |
| Touch | FT6336U capacitive over I2C1 (polled, no INT pin) |
| LEDs | 16× WS2812, pio1, GPIO21, inverted output |
| USB | Native USB port behind a **CH334F hub** (ports HP1/HP2, power via I/O expander) |
| Diagnostics | SEGGER RTT only (no UART/USB stdio) |

Source references:
- `wilibsp/docs/hardware/pinmap.md`, `catalog.md`, `facts.md`
- `wilibsp/bsp/` — platform, display, input, leds drivers (copy from here)
- `subghz/` — LVGL v9 integration, PIO+DMA edge capture (`gdo_capture`), PSRAM
  clip store, screen/trace-blit patterns, build tooling (`tools/*.ps1`)
- `usbmsc/` — from-scratch RP2350 USB full-speed **host** MSC driver (no TinyUSB):
  Bulk-Only Transport, works behind a single hub tier, hotplug, 3-tier error
  recovery, polled (no interrupts), 512-byte-sector block API. FatFs drops on top.

## 4. Architecture — unified raw-timing core

The universal currency is a timing array: `uint32_t timings[]` of alternating
mark/space durations in µs, plus carrier frequency (Hz) and duty cycle.
Everything converts to/from it.

```
RX: GPIO24 (TSOP, active-low envelope)
      → PIO edge capture + DMA ring (adapt subghz gdo_capture; polled, no IRQ)
      → timing array (PSRAM clip)
      → decoder chain (pure logic)
      → {protocol, address, command, repeat} … or RAW if nothing matches

TX: {protocol, address, command} → encoder (pure logic) → timing array
    RAW capture / .ir raw entry  ─────────────────────→ timing array
      → PIO carrier modulator on GPIO20
        (PIO generates the carrier; marks gate it on, spaces gate it off;
         durations streamed via DMA; carrier 36/38/40/56 kHz selectable)
```

Key properties:

- **"Anycode" falls out for free** — capture, save, replay, and remote-button
  assignment all operate on timing arrays; protocol identification is a bonus
  layer, never a requirement.
- **Decoders/encoders are table-driven pure functions** — no hardware types,
  host-unit-testable.
- **Protocol set (v1)** — the Flipper set, so `.ir` parsed entries map 1:1:
  NEC, NECext, NEC42, Samsung32, RC5, RC6, SIRC/SIRC15/SIRC20, Kaseikyo, RCA.
  (Start with NEC + NECext + Samsung32 + RC5 + RC6 + SIRC; add the rest behind
  the same decoder-table interface.)
- **PSRAM** holds capture clips, the parsed DB index, and LVGL framebuffers
  (subghz pattern).
- **TSOP limitation** — carrier is assumed (default 38 kHz, editable before
  save); this is recorded in the `.ir` `frequency:` field for raw entries.

## 5. Repo layout

```
WiliIR/
  CMakeLists.txt, CMakePresets.json, pico_sdk_import.cmake
  src/
    main.c
    boards/freewili2.h          copied from wilibsp
    platform/                   copied from wilibsp bsp/platform (board, ioexp,
                                psram, spi_bus, diag)
    display/                    ST7796 driver (wilibsp copy)
    input/                      FT6336 driver (wilibsp copy)
    leds/                       WS2812 driver (wilibsp copy)
    ir/                         ★ harvest-ready, bsp-convention
      ir_capture.{c,h}, ir_capture.pio    GPIO24 edge capture, DMA ring, polled
      ir_tx.{c,h}, ir_tx.pio              GPIO20 carrier modulator
      ir_decode.{c,h}                     decoder chain over timing arrays
      ir_encode.{c,h}                     encoders → timing arrays
      ir_protocols.{c,h}                  shared protocol timing tables
    usb/                        ★ harvest-ready
      (usbmsc host driver vendored: usb_core/usb_hcd/usb_hub/usb_msc/usb_parse)
      msc_disk.{c,h}                      FatFs diskio glue over the block API
    db/
      ir_file.{c,h}                       Flipper .ir parser + writer
      db_index.{c,h}                      browse tree (folders/files/buttons) in PSRAM
    remote/
      remote_model.{c,h}                  button↔code mapping, load/save as .ir
    ui/                         LVGL v9 screens (home, learn, browser, remote,
                                settings) + trace blit (subghz pattern)
    lv_conf.h
  lib/lvgl                      vendored LVGL v9 (from subghz)
  third_party/segger_rtt        vendored
  third_party/fatfs             vendored FatFs (new)
  tests/                        host CTest tree (MinGW GCC + Ninja, subghz pattern)
  tools/                        build.ps1 / flash.ps1 / rtt.ps1 / test.ps1
  docs/
```

★ **Harvest contract:** `src/ir/` and `src/usb/` must compile with only
`platform/` + Pico SDK dependencies, follow bsp naming (`ir_*`, doc comments,
init/deinit pairs), keep pure logic separate from hardware I/O, and ship a demo
usage snippet — so `wilibsp`'s `freewili2-add-driver` skill can lift them as
`bsp/ir/` and `bsp/usbhost/` with minimal rework.

## 6. Resource budget (avoid conflicts, subghz-informed)

- **PIO:** WS2812 uses pio1; subghz used pio2 for capture. Plan: IR capture on
  pio2 SM0, IR TX carrier on pio2 SM1 (verify SM/instruction budget at
  implementation; pio0 free as fallback).
- **DMA:** capture ring (endless, polled) + TX duration streamer + display flush.
  No DMA IRQs for IR (polled, matching gdo_capture and pdm_capture precedent).
- **USB:** native controller in host mode (usbmsc), polled — no interrupts.
- **SPI1** shared LCD via existing `spi_bus` arbiter (no radio in this project,
  so contention is display-only).

## 7. UI screens (LVGL v9, 480×320 touch)

- **HOME** — Learn / Browse DB / Remotes / Settings tiles.
- **Learn** — live capture view: decoded result ("NEC A:0x04 C:0x08" or
  "RAW · 67 edges · 24.3 ms"), logic-style signal trace (direct PSRAM→LCD DMA
  blit, subghz pattern), WS2812 activity indication. Buttons: **SAVE** (write
  `.ir` to drive), **TX** (instant replay), **ASSIGN** (pick a remote + button).
- **DB Browser** — folder/file list from the thumb drive; inside a `.ir` file,
  list of named buttons. Tap = transmit; long-press = assign to a remote button.
  Unmounted drive shows a clear "insert USB drive" state.
- **Remote** — user-built grid (power / vol± / ch± / nav pad / OK / custom).
  Edit mode: add, rename, reassign, delete buttons. Multiple remotes, each one
  `.ir` file (+ layout sidecar or comment convention) on the drive.
- **Settings** — default TX carrier (36/38/40/56 kHz), duty cycle, repeat count.

## 8. Error handling

- **Drive absent / removed mid-use:** Learn and replay keep working from PSRAM;
  DB browser and remote save/load disable with a banner. usbmsc hotplug +
  3-tier recovery handles re-enumeration; UI re-enables on mount.
- **Unknown signals:** never dropped — any capture with more than a handful of
  edges is savable/transmittable/assignable as RAW.
- **Decode ambiguity:** run all decoders, accept strict-tolerance matches only;
  if multiple match, surface the tie to the user (pick-one dialog on save).
- **Malformed `.ir` files:** skip bad entries with a per-file warning count;
  never crash the browser on community-DB content.
- **TX safety:** duration/length caps on timing arrays (bounded PIO/DMA
  streams); TX disabled while capture-save in progress on the same PIO block if
  budget requires.

## 9. Testing

**Host CTest (no hardware, subghz/wilibsp pattern):**
- Decoder goldens: recorded real-remote timing fixtures per protocol → expected
  {protocol, addr, cmd}.
- Encoder→decoder round-trip for every protocol and edge cases (repeat frames,
  toggle bits in RC5/RC6).
- `.ir` parse → write → parse round-trip; malformed-input fuzz cases.
- Remote model: assign/rename/delete/save/load.
- DB index build from a fixture directory tree.

**On-hardware:**
- RTT diagnostics at every milestone.
- **Loopback integration test:** TX GPIO20 → RX GPIO24 (the receiver sees our
  own transmitter): encode → transmit → capture → decode must round-trip for
  each protocol. This is the killer end-to-end test and runs on the bench with
  zero extra equipment.

## 10. Build milestones

1. **Repo bring-up** — scaffold, BSP mirror copies, LVGL, tools/*.ps1; a
   hello-display screen boots.
2. **IR RX** — PIO capture on GPIO24, raw timings streamed over RTT.
   **Verify TSOP assumption on real hardware** (polarity, idle level, envelope
   behavior) — this retires the main hardware unknown.
3. **Decode** — protocol layer + host tests; live "what code is this" over RTT.
4. **IR TX** — PIO carrier modulator; loopback round-trip test passes.
5. **Learn screen** — capture/decode/replay/save UI.
6. **USB + DB** — usbmsc vendored + FatFs + `.ir` parser + DB browser screen.
7. **Universal remote** — builder UI, save/load, assign-from-Learn and
   assign-from-DB flows.
8. **Polish & harvest prep** — settings, LED feedback, docs, harvest notes for
   BSP extraction (`src/ir/`, `src/usb/` → `wilibsp/bsp/`).

## 11. Open questions (resolved at bring-up, not blockers)

- TSOP receiver behavior on real hardware (milestone 2 verifies polarity/idle
  level; spec assumes active-low demodulated envelope).
- CH334F hub path: usbmsc claims single-hub-tier support, which matches the
  board — confirm the on-board hub enumerates and port power (I/O expander
  switched) is on by default.
- PIO SM/instruction budget for capture + TX on one block (fallback: split
  across pio0/pio2).
- Remote layout persistence detail: pure `.ir` (buttons only, grid inferred)
  vs. `.ir` + small layout sidecar file — decide at milestone 7.
