# WiliIR — FreeWili 2 IR toolset

Bare-metal firmware for the **FreeWili 2** (Raspberry Pi **RP2350B**) that turns
its IR transmitter (GPIO20), IR receiver (GPIO24), and 480×320 touch LCD into a
handheld IR tool:

1. **Receive anything** — PIO+DMA edge capture of any IR signal.
2. **Identify it** — a decoder layer names the protocol and extracts
   address/command; undecodable signals stay usable as raw timings.
3. **Transmit anything** — protocol encoders and raw timing arrays both feed
   one PIO carrier-modulating transmitter.
4. **Thumb-drive database** — hotplug-mount a USB flash drive (FAT32),
   browse Flipper-IRDB `.ir` files folder by folder on the touchscreen, and
   tap a button entry to transmit it; both parsed (protocol/address/command)
   and raw-timing entries play back. *Implemented; hardware verification is
   pending a USB stick + a touchscreen tap (none were available this
   session — see [`docs/hardware-notes.md`](docs/hardware-notes.md)).*
5. **Universal remote builder** *(planned)* — LVGL touch remotes; each button
   assigned a code from the DB or a learned capture; remotes save to the
   drive as `.ir` files.
6. **Side goal: BSP harvestability** — every hardware-facing IR module is
   written in `wilibsp/bsp/` convention, ready to lift into the board support
   package (see [`docs/harvest.md`](docs/harvest.md)).

Items 1–3 (the IR engine) are implemented and verified on real hardware.
Item 4 (USB/DB browser, Plan 2) is implemented but not yet hardware-verified
end-to-end (no USB stick was on hand to test mount/browse/tap-to-send). Item
5 (universal remote builder) is Plan 3, written next.

## Hardware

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

The IR section (RX and, per the schematic, likely the TX LED driver too) sits
behind a power gate on the PCAL6524 I/O expander (P2 bit 0) — off at
power-on. See [`docs/hardware-notes.md`](docs/hardware-notes.md) for the full
story.

## Build / flash / test

Toolchain: **Pico SDK 2.2.0** + ARM GCC (via `~/.pico-sdk`). Host: Windows +
PowerShell.

```powershell
powershell -File tools/build.ps1        # build -> C:/buildfiles/wiliir/wiliir.uf2 + .elf
                                         #   "Build OK -> C:/buildfiles/wiliir/wiliir.uf2"
powershell -File tools/flash.ps1        # OpenOCD SWD program + verify + reset
                                         #   "Flashed + reset via OpenOCD -> ...wiliir.elf"
powershell -File tools/rtt.ps1          # live SEGGER RTT diagnostics (Ctrl+C to stop)
powershell -File tools/test.ps1         # host unit tests (MinGW GCC + Ninja + CTest)
                                         #   "All host tests passed." (9/9 binaries)
```

The pure-logic IR core (`ir_types`, `ir_protocols`, `ir_decode`, `ir_encode`,
`ir_frame`, `ir_tx_pack`) plus the pure-logic DB layer (`ir_file` parser/
writer, `db_sort`) have zero Pico SDK dependencies and are compiled and
unit-tested on the host under `tests/` — no hardware required. The 9 test
binaries cover per-protocol decode/encode goldens (synthetic timing
fixtures), encoder→decoder round-trips, frame-builder gap logic, TX pack
words, `.ir` parser/writer round-trips, and directory-listing sort order.

## What happens on boot

At reset the firmware brings up the board, display, and LVGL, and shows the
**Home screen** (Browse DB tile plus placeholders for the Plan 3 screens)
immediately. Then, over RTT only (nothing on-screen depends on these):

1. Runs a **loopback self-test** (`ir_selftest()` in `src/main.c`): for each
   of the 10 supported protocol variants, it encodes a fixed test message,
   transmits it on GPIO20, captures the result on GPIO24, decodes it, and
   checks the round-trip. RTT prints one `selftest <proto>: PASS/FAIL` line
   per case and a final `selftest: N/10 protocols round-tripped` — on
   verified hardware this reads `10/10`.
2. Starts the **live-decode loop**: any IR signal received on GPIO24 (a real
   remote, another WiliIR, etc.) is captured, decoded, and printed over RTT
   as `ir: frame <n> edges | <Protocol> A:0x.. C:0x..` (or `RAW` with the
   first few raw timings if no decoder matches).

From then on the main loop also polls `usb_store_task()` every iteration, so
a thumb drive can be hot-plugged at any time; tapping **Browse DB** from Home
opens the DB Browser screen (folder/file navigation, tap-to-transmit) once a
drive is mounted, or an "insert USB drive" state otherwise.

Supported protocols (v1, the Flipper set): NEC, NECext, Samsung32, RC5/RC5X,
RC6, SIRC/SIRC15/SIRC20, Kaseikyo, RCA. The `.ir` database reader supports
the same set; `NEC42`/`NEC42ext` entries are not supported and are skipped
(counted and shown as "(unsupported entries hidden)" rather than crashing on
unknown protocol names).

## Design

Full design spec:
[`docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md`](docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md).
Verified on-hardware findings from bring-up:
[`docs/hardware-notes.md`](docs/hardware-notes.md).

## ⚠️ Responsible use

`TX` makes the IR LED **transmit real remote-control codes**. Only transmit
to **devices you own** or have permission to control, and don't use this
tool to interfere with equipment that isn't yours. This project is for
**education and personal automation** on your own equipment. You are
responsible for how you use it.
