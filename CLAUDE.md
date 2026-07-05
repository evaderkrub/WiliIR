# WiliIR — agent orientation

Bare-metal FreeWili 2 (RP2350B) firmware: an IR receive/decode/transmit
toolset (Plan 1: TX→RX loopback verified, 10/10 protocols; real-remote golden fixture pending) growing into a USB thumb-drive `.ir` database (Plan 2)
and an LVGL universal-remote UI (Plan 3).

Read [`docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md`](docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md)
for the design and [`docs/harvest.md`](docs/harvest.md) for the BSP
extraction contract (`src/ir/` → `wilibsp/bsp/ir/`). Verified on-hardware
findings live in [`docs/hardware-notes.md`](docs/hardware-notes.md).

## Commands

| Command | Purpose |
|---|---|
| `powershell -File tools/build.ps1` | configure + build `wiliir.uf2`/`.elf` |
| `powershell -File tools/flash.ps1` | OpenOCD SWD program + verify + reset |
| `powershell -File tools/rtt.ps1` | live SEGGER RTT console (Ctrl+C to stop) |
| `powershell -File tools/test.ps1` | host unit tests (MinGW GCC + Ninja + CTest), 7 binaries |

## Hardware invariants (don't relitigate these)

1. **pio2 = IR.** Capture (GPIO24) is SM0, TX carrier modulator (GPIO20) is
   SM1. pio0 is audio, pio1 is WS2812 LEDs — do not repurpose pio2 for
   anything else.
2. **Polled, no IRQs, for IR.** Both the capture DMA ring and the TX DMA
   streamer are drained/fed by polling from the main loop — matches the
   `gdo_capture`/`pdm_capture` precedent on this board. Don't wire up DMA or
   PIO interrupts for IR.
3. **RTT-only diagnostics.** No UART/USB stdio; all boot and runtime logging
   goes through SEGGER RTT (`DIAG(...)`), read with `tools/rtt.ps1`.

One more that bites easily: the IR rail is power-gated behind the PCAL6524
I/O expander (P2 bit 0, `ioexp_ir_pwr()`), off at power-on — every IR driver
init path must turn it on before touching GPIO20/24.
