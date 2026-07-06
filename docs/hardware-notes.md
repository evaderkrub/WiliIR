# Hardware notes — IR engine (Task 9 on-hardware loopback)

Verified hardware truth from flashing + RTT on the real FreeWili2 / RP2350B
board (debug probe attached, `tools/flash.ps1` + `tools/rtt.ps1`). This
supersedes any assumptions baked into code comments where they conflict.

## Final result: 10/10 protocols round-trip on-board

`ir_selftest()` (src/main.c, boots at reset), after the two fixes below:

```
selftest NEC: PASS (got NEC A:0x4 C:0x8)
selftest NECext: PASS (got NECext A:0xBEEF C:0x1234)
selftest Samsung32: PASS (got Samsung32 A:0x7 C:0x2)
selftest SIRC: PASS (got SIRC A:0x1 C:0x15)
selftest SIRC15: PASS (got SIRC15 A:0x97 C:0x15)
selftest SIRC20: PASS (got SIRC20 A:0x1A37 C:0x15)
selftest RCA: PASS (got RCA A:0xA C:0x55)
selftest RC5: PASS (got RC5 A:0x5 C:0x35)
selftest RC6: PASS (got RC6 A:0x7 C:0xD)
selftest Kaseikyo: PASS (got Kaseikyo A:0x2002 C:0x30D)
selftest: 10/10 protocols round-tripped
```

## Root cause 1: the IR hardware is power-gated behind the PCAL6524 (P2_0)

The initial run was 0/10 with `NO FRAME` everywhere and GPIO24 stuck LOW
under every condition — including against the RP2350's internal pull-up,
which is what an **unpowered** (not floating, not inverted) receiver looks
like: its output stage clamps the line and can't idle high.

The sensorview repo's fuller pin table for this same board
(`sensorview/src/platform/ioexp_pcal6524.h`) defines `IOEXP_IR_PWR` at
enum index 16, and its convention "Px_y maps to absolute bit index x*8+y"
puts index 16 at **byte 2, bit 0 = P2_0**. Our BSP copy
(`src/platform/ioexp.c`) wrote Port 2's output register as a constant
`0x00`, driving IR_PWR low = IR rail unpowered. (Cross-check: the same
table puts `IOEXP_MCLR` at index 18 = P2_2, matching our existing config
byte `0x04` that leaves P2_2 as the only input — the table is consistent
with our code.)

Fix: `ioexp_ir_pwr(bool)` added to `src/platform/ioexp.{c,h}` (P2 shadow
byte mirroring the `s_p1`/`ioexp_mic_pwr` pattern, `P2_IR_PWR = 0x01`,
active-high — confirmed on hardware, no inversion needed), called from the
top of `ir_capture_init()` (which owns the rail the way `pdm_capture_init`
owns MIC_PWR). The rail feeds at least the IR receiver; treat IR_PWR as
feeding the whole IR section.

RTT confirms: `ioexp: IR_PWR (P2_0) -> 1` at boot, and the receiver
immediately came alive.

**No explicit settle delay:** `ir_capture_init()` calls `ioexp_ir_pwr(true)`
and immediately proceeds to claim the PIO SM + DMA channel — there is no
`sleep_ms()` between powering the rail and arming capture. This has worked
on this board only because `main()` brings up the display and LVGL (tens of
milliseconds of I2C/SPI traffic) *before* calling `ir_capture_init()`, which
incidentally gives the rail time to stabilize. Anyone reusing this driver in
a context where `ir_capture_init()` runs earlier in boot (e.g. a minimal
harvest test harness with no display bring-up first) should add an explicit
settle delay after `ioexp_ir_pwr(true)` rather than depend on that ordering.
See `docs/harvest.md` for the harvest-side callout.

## Root cause 2: capture SM restart resumed mid-program (stale first word)

With power fixed, the run was 1/10: NEC (the very first capture after
power-on) PASSED, and every subsequent case failed `NO DECODE` with a
telltale bogus leading "mark" of ~21-22 ms, e.g.:

```
selftest NECext: NO DECODE (68 edges, first 21986,9009,4503)
selftest Samsung32: NO DECODE (68 edges, first 21731,4507,4503)
selftest SIRC: NO DECODE (26 edges, first 22101,2404,632)
```

Note `9009,4503` at indexes 1-2 — the real NEC-style header, shifted by
one. Diagnosis: `ir_capture_start()` used `pio_sm_clear_fifos` +
`pio_sm_restart`, but **`pio_sm_restart` does not reset the program
counter or the X scratch register**. After `ir_capture_stop()` the SM sits
mid-`high_loop` (counting idle time), so on the next start it resumed that
stale count and its first pushed word was a leftover HIGH duration
(~22 ms of inter-case idle) — while the software labels the first word LOW
(`s_next_is_low = true`), shifting every mark/space label in the frame by
one. The first capture ever was immune because `pio_sm_init` (from
`ir_capture_init`) had set the PC to the program start.

Fix: `ir_capture_start()` now executes
`pio_sm_exec(s_pio, s_sm, pio_encode_jmp(s_offset));` after the restart,
so every capture begins at the program's first instruction (`mov x,
~null`) in the low-first order the software assumes. This is the capture-
side twin of the `ir_tx_stop()` PC-reset fix from the Task 8 review.

## Receiver behavior (measured, point-blank TX LED -> on-board receiver)

No mark-bias constant is needed. Measured vs nominal at 38 kHz, same-board
loopback:

- NEC header: mark 9009 vs 9000 nominal (+9 us), space 4503 vs 4500 (+3 us).
- SIRC header: mark 2404 vs 2400 (+4 us); data space 632 vs 600 (+32 us).
- RC5 half-bits: 903/898 vs 889 nominal (+9..14 us).

Stretch is on the order of tens of microseconds at worst — far inside the
decoders' 30%+60 us tolerance. The AGC-saturation stretching the Task 9
brief warned about did not materialize at this drive level (33% duty
carrier). No `gpio_set_outover` inversion is needed anywhere:

- **TX (GPIO20)**: active-high drive, idle low — works as built.
- **RX (GPIO24)**: TSOP-style, idle HIGH, mark = LOW — the original
  assumption is correct once the rail is powered.

## What is verified

- IR_PWR gate: PCAL6524 P2_0, active-high, off at power-on; required for
  any IR RX (and effectively TX->RX) function.
- Full encode -> PIO/DMA TX (GPIO20) -> optical path -> receiver (GPIO24)
  -> PIO/DMA capture -> frame builder -> decoder round-trip for all 10
  protocol variants (NEC, NECext, Samsung32, SIRC, SIRC15, SIRC20, RCA,
  RC5, RC6, Kaseikyo), 38 kHz carrier.
- pio2 sharing between capture SM0 and TX SM1 (+ 2 DMA channels) works.
- Repeated capture start/stop cycles work (10 back-to-back cases) after
  the PC-reset fix.

## Recommended next physical-access step

The two IR-relevant unknowns from spec §11 (TSOP receiver behavior, pio2 SM/instruction budget) are retired: the receiver's polarity/
idle-level assumption is confirmed correct, and the loopback self-test
proves the full encode→TX→optical→RX→capture→decode path for all 10
protocol variants. Plan 1's loopback-verifiable exit criteria are met; the one remaining open criterion is real-remote golden fixture + live real-remote decode check (pending a human with physical remotes).

The one remaining item that needs a human with physical remotes (not a
blocker, a coverage improvement — captured for whoever next has the board in
hand):

- **Real-remote golden fixtures.** With the live-decode loop running, press
  2-3 buttons on real remotes (TV, soundbar, AC), copy one full RAW duration
  line per remote from RTT into `tests/ir_synth.h` as
  `static const uint32_t fixture_<name>[]` arrays, add golden decode
  assertions to the matching protocol tests, re-run `tools/test.ps1`. All 7
  host test binaries currently pass on synthetic timing fixtures only; this
  step adds real-world jitter coverage on top. Skipped so far — requires a
  human pressing buttons on real remotes near the board.

# Hardware notes — USB port power (Task 2, Plan 2)

## Root cause: USB-A ports are power-gated behind the PCAL6524 too

Same trap as the IR rail (Root cause 1 above): the CH334F USB hub's two
downstream USB-A port power rails (HP1, HP2) are gated by the expander and
are off at power-on. Per the brief (sensorview's `ioexp_pcal6524.h` pin
table): HP1 = P0 bit 0, HP2 = P1 bit 4, both active-high. Added
`ioexp_usb_pwr(bool)` (mirrors `ioexp_ir_pwr`/`ioexp_mic_pwr`): ORs
`P0_HP1_EN` into a new `s_p0` Port-0 shadow and `P1_HP2_EN` into the
existing `s_p1` shadow, then rewrites both output registers. Confirmed on
hardware: `ioexp: USB HP1(P0_0)+HP2(P1_4) -> 1` appears in RTT right after
`ir_tx: init ...`, i.e. before the boot selftest runs.

## Enumeration smoke: no drive seen in this session

Two bounded RTT windows were captured after flashing (first ~20 s spanning
boot through the end of the IR selftest and into the live-decode loop;
second ~25 s attached later while the board was already running). Neither
showed a `usb: drive ready [...]` line — `usb_msc_task()` is polled every
loop iteration alongside `lvgl_port_run()`, so absence of that line across
~45 s of combined observation means the polled usbmsc driver never saw a
device attach on whichever port the stick was in.

```
--- RTT connected (port 9090) ---
ioexp: init ok (LCD reset released; CC1101 + 433 MHz antenna default)
psram: 8192 KiB, selftest PASS
ft6336: init ok id=0x64
wiliir: hello up
ioexp: IR_PWR (P2_0) -> 1
ir_capture: init pio2 sm=0 dma=1 pin=24
ir_tx: init pio2 sm=1 dma=2 pin=20
ioexp: USB HP1(P0_0)+HP2(P1_4) -> 1
selftest NEC: PASS (got NEC A:0x4 C:0x8)
... (all 10 protocols PASS) ...
selftest: 10/10 protocols round-tripped
wiliir: live IR decode running
```

followed by a second, later window with `--- RTT connected (port 9090) ---`
and no further lines (no IR traffic, no USB event) in ~25 s.

The boot selftest stayed 10/10 and no `ir_capture: overrun` lines appeared
in either window during idle USB polling, validating that idle-state register-read
polling does not starve IR capture. However, the enumeration-active case
(hcd_bus_reset, core_enumerate, hub port-reset polling with synchronous waits
up to seconds) has not been exercised and remains the critical poll-starvation
scenario that the ir_capture_overrun guard was added for. When a stick is
first inserted, transient `ir_capture: overrun` lines during enumeration are
possible and acceptable — the guard resyncs the ring. Task 3/7 hardware runs
must record whether any overruns appear. The lack of `usb: drive ready` output
suggests either no thumb drive was physically inserted, or it was inserted in
a port/orientation the hub didn't like. This session did not physically
swap the stick to the other USB-A port (HP1 vs HP2) — that requires a
human at the board. **Action item for whoever has the board next:** confirm
a FAT32 stick is seated in a USB-A port, try both ports, and re-run
`tools/rtt.ps1` to confirm the `usb: drive ready [...]` line and blocks
line appear; update this note with which port(s) work.

# USB host bring-up (Plan 2) status summary

Consolidated status across Tasks 2/3/7, as far as it can be retired without
a physical stick.

Power gates (verified on hardware): HP1 = PCAL6524 P0 bit 0, HP2 = P1 bit 4,
both active-high, off at power-on. ioexp_usb_pwr(true) (called from
usb_store_init()) drives both; RTT confirms "ioexp: USB HP1(P0_0)+HP2(P1_4)
-> 1" every boot, right after "ir_tx: init". This is the one piece of the
USB story that is hardware-confirmed.

Which port the drive enumerated on: unknown. No USB stick was available on
any session in which this plan was implemented (Tasks 2, 3, and 7 all ran
with no drive physically inserted), so enumeration has never been observed
on either HP1 or HP2. This is "never attempted with hardware present," not
"tried and failed."

Mount behavior: the FatFs + mount-manager stack (usb_store_init() /
usb_store_task(), Task 3) and the DB index/browser UI built on top of it
(Task 7) are implemented. Their pure-logic pieces (the .ir parser/writer in
ir_file.c, the directory-sort logic in db_sort.c) pass host-side CTest
binaries (test_ir_file, test_db_sort) with no hardware involved - that only
proves the parsing/sorting logic is correct against synthetic fixtures, not
that mounting works. The FatFs diskio glue, the mount manager, db_index's
FatFs directory walk, and the DB Browser UI cannot be host-tested (they need
a real block device) and have zero hardware evidence of an actual mount,
directory listing, or file read from a real drive - because no stick was
present. usb_store_mounted() going true, the DB Browser's folder/file
navigation, and tap-to-transmit against a real Flipper-IRDB tree are all
implemented, not hardware-verified.

ir_capture: overrun with USB active: confirmed absent (0 overruns) during
about 45 seconds of combined RTT observation across boot, the IR selftest,
and idle usb_msc_task() polling with no device attached (see the
enumeration smoke test above) - this validates that idle-state
register-read polling alone does not starve IR capture. The scenario the
overrun guard was actually built for - hcd_bus_reset / core_enumerate / hub
port-reset polling with synchronous waits up to seconds, which only happens
while a drive is actively enumerating - has never been exercised, because
enumeration has never happened. Whether transient overruns appear during
real enumeration remains an open, un-run experiment, not a verified-clean
result.

Bottom line: software for USB mount/browse/tap-to-send is implemented;
only its pure-logic pieces (.ir parser/writer, sort) are host-tested;
all hardware behavior awaits a USB stick + touchscreen session. The
hardware side so far is limited to the two power-gate bits, which are
confirmed on. Enumeration, mount, DB browsing against a
real Flipper-IRDB tree, and overrun behavior during enumeration all require
a physical USB stick and are the top priority for whoever next has the
board in hand.

## UPDATE — hardware session 2026-07-05 evening: ALL VERIFIED

The stick + touchscreen session ran (operator at the bench, agent watching
RTT). Results, in the order the section above asked for them:

- **Enumeration + mount: PASS.** FAT32 stick behind the CH334F hub:
  `usb_store: [ USB] mount OK` followed by the root listing (six entries
  including `Flipper-IRDB/` and `Roku_Standalone.ir`). Hotplug insert while
  the firmware was running mounted cleanly on the ready edge.
- **Overruns during enumeration and during large-directory rebuilds: ZERO.**
  No `ir_capture: overrun` line appeared at any point in the session — not
  during hotplug enumeration, not while walking the 118-entry
  `Flipper-IRDB/TVs/` directory.
- **Real-remote live decode: PASS.** A physical remote (extended-NEC device,
  address 0xC7EA) decoded consistently across ~20 button presses
  (`ir: frame 67 edges | NECext A:0xC7EA C:...`). This closes Plan 1's
  "pressing real remote buttons prints live decodes" exit criterion. (The
  golden *timing-array* fixture for the host tests is still pending — the
  live-decode DIAG prints decoded fields, not raw durations.)
- **Tap-to-send loopback: PASS.** Browser tap on `Vol_up` from a `.ir` file:
  `browser: send [Vol_up] ok` immediately followed by the on-board receiver
  decoding the transmission as `NECext A:0xC7EA C:0xF00F` — the same address
  as the operator's physical remote, i.e. the file targets the same device
  family and the whole stick → FatFs → parser → encoder → TX → RX → decoder
  chain is verified end-to-end.
- **Two LVGL memory bugs found and fixed during the session** (both
  hardware-only manifestations, invisible to host tests):
  1. `727d913` — rendering one list button per directory entry exhausted the
     32 KB LVGL pool on real IRDB directories (49-118 entries):
     `lv_realloc: couldn't reallocate memory` + OOM assert. Fixed by
     paginating the browser list (18 rows + MORE button, bounded memory).
  2. `9740c65` — the list's theme-default rounded-corner child clipping made
     LVGL composite through ~11 KB intermediate draw-layer buffers the pool
     couldn't spare (`lv_draw_layer_alloc_buf` warning flood while
     scrolling). Fixed by squaring the list corners (`radius 0`,
     `clip_corner false`) — direct-to-buffer rendering, zero extra memory.
  Lesson for Plan 3 screens: with a 32 KB LVGL pool, avoid unbounded widget
  counts and avoid styles that force draw layers (clip_corner, transforms,
  opacity layers).

## USB action list for the pending hardware session

In addition to the port/orientation check above, whoever next has the
board in hand should also:

- (a) Watch RTT for `ir_capture: overrun` DIAGs not just during hotplug
  enumeration but also during large-directory DB Browser **rebuilds**
  (opening a folder with many `.ir` files re-walks the FatFs directory
  synchronously) — that FatFs walk is another synchronous-wait window that
  could starve IR capture the same way enumeration can.
- (b) Note that tap failures in the DB Browser are DIAG-only today: a bad
  parse, an unsupported protocol, or a transmit error is logged over RTT
  but produces no on-screen feedback — a human tapping a bad entry on the
  actual touchscreen won't see anything happen. This is a known gap, not a
  regression; fixing it is a Plan 3 candidate.
- (c) If feasible, capture a stack high-water-mark reading during this
  session. The deepest new call path added in Plan 2 is LVGL click handler
  -> DB Browser rebuild -> `parse_file()`, which places a `FIL`, `DIR`, and
  `FILINFO` on the stack simultaneously (all three are sizeable FatFs
  structs) — this is the best real-world stress point for confirming the
  task's stack allocation is adequate.

## UPDATE — hardware session 2026-07-06: Plan 3 verified on the bench

Full-stack session on the Plan 3 firmware (branch `plan3-ui-remote`,
operator at the bench, agent watching RTT). Boot smoke first: PSRAM selftest
PASS with the relocated scratch buffers, `selftest: 10/10 protocols
round-tripped`, mount OK.

- **Learn screen: PASS.** Live captures from three sources: the known
  extended-NEC remote (A:0xC7EA, many keys), a second extended-NEC device
  (A:0xC0E0), and a 35-edge unknown-protocol remote (1 ms header, ~500/1480 us
  bits) that correctly fell through to RAW. Trace rendered; decode labels
  matched RTT. `ovr` stayed **0** for the entire session (operator-confirmed
  on the info line) — including keyboard entry, file rewrites, and hotplug.
  This also answers action item (a) above: no overruns during any rebuild.
- **TX replay: PASS** (operator-confirmed; the replay re-captures itself and
  refreshes the decode label — visible loopback).
- **SAVE: PASS.** `learn: save [Learn_NN] ok` through Learn_06;
  `0:/learned.ir` browsable and its entries transmit
  (`browser: send [Learn_06] ok` + matching loopback decode `C:0xFC03`).
- **Learn ASSIGN (keyboard flow): PASS.**
  `learn: assign [tpm] -> 0:/remotes/roku.ir ok` — and the assigned button
  is the *unknown-protocol* capture: tapping `tpm` on the grid replayed the
  same 35-edge pattern (`remote: send [tpm] ok` + 35-edge RAW re-capture).
  Learn -> assign -> replay of an undecodable protocol from a universal
  remote button: the unified raw-timing architecture's headline feature,
  verified.
- **Remote builder: PASS.** Remote created via keyboard (`roku.ir`), buttons
  added by browser long-press (`browser: assign-target [Power/Up/Back] ok`),
  grid taps transmit with loopback decodes. Rename verified by the operator
  (grid updated); delete exercised in the same edit session.
- **Settings: PASS.** `0:/wiliir.cfg` created on first change and survived a
  power cycle (present in the post-reboot root listing). Repeat count 3
  produced exactly **3 loopback frames per send** on both browser taps and
  grid taps (`send ok` + 3x `ir: frame 67 edges | ...`).
- **Hotplug: PASS.** `usb_store: drive removed, unmounted` on pull, clean
  remount with full root listing on replug, mid-session on the remote grid.
  (First mount succeeded, so the Task 11 mount-retry path was not exercised
  — implemented but unverified.)
- **Golden fixtures captured and landed.** Four raw dumps from the session
  became `tests/test_ir_golden.c`: two keys from the 0xC7EA remote, one from
  the 0xC0E0 remote (all three decode to the exact live values), and the
  35-edge unknown signal as a negative fixture (must not match any decoder).
  All pass on the host — the decoders are now pinned to off-board hardware,
  closing the Plan 1 follow-up and superseding the "golden fixture pending"
  note in the 2026-07-05 section. Action item (b) above is also closed:
  send/save/assign results now show as on-screen toasts.
- **Session tooling note:** the agent-side RTT capture helper originally ran
  `tools/rtt.ps1` inside a background job and killed the job on timeout —
  orphaning the spawned OpenOCD, which held port 9090 and silently consumed
  all RTT output for subsequent windows. Fix: invoke `rtt.ps1 -Seconds N`
  directly (its own timed mode cleans up its OpenOCD). Symptom to recognize:
  "RTT connected" banners with permanently empty output while the firmware
  is demonstrably alive.
- **Not measured:** stack high-water mark (action item (c) above) — still
  open; nothing in the session suggested distress, but it remains unproven.

Bottom line: every Plan 3 feature is hardware-verified except the
mount-retry path (needs a stick that fails its first mount) and the stack
watermark. SRAM: 32,936 B free at link after the PSRAM relocation.
