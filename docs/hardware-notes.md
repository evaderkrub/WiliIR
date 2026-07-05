# Hardware notes — IR engine (Task 9 on-hardware loopback)

Verified hardware truth from flashing + RTT on the real FreeWili2 / RP2350B
board (debug probe attached, `tools/flash.ps1` + `tools/rtt.ps1`). This
supersedes any assumptions baked into code comments where they conflict.

## Result: on-board TX->RX optical loopback does not work (0/10)

`ir_selftest()` (src/main.c, boots at reset) produces:

```
selftest NEC: NO FRAME
selftest NECext: NO FRAME
selftest Samsung32: NO FRAME
selftest SIRC: NO FRAME
selftest SIRC15: NO FRAME
selftest SIRC20: NO FRAME
selftest RCA: NO FRAME
selftest RC5: NO FRAME
selftest RC6: NO FRAME
selftest Kaseikyo: NO FRAME
selftest: 0/10 protocols round-tripped
```

Every case reports `NO FRAME`, i.e. `ir_capture_poll` never even completes a
frame — meaning **zero edges** were captured on GPIO24 (PIN_IR_RX) during any
of the 500 ms per-case windows. This is not a decode/tolerance problem; no
edges reach the frame builder at all.

## Triage performed (beyond the brief's phone-camera check)

No phone/camera was available to this agent session, so triage was done
electrically instead: a temporary diagnostic (`ir_raw_probe`, since removed
from `src/main.c` — see git history of this commit for the exact code) read
`PIN_IR_RX` directly via `gpio_get()` (bypassing PIO/capture entirely) under
several conditions, each sampled for several thousand reads:

| Condition | RX samples |
|---|---|
| Quiet, no pull, before touching TX | hi=0 lo=32603 |
| RX internal pull-**up** enabled, still quiet | hi=0 lo=32607 |
| RX internal pull-**down** enabled, still quiet | hi=0 lo=32598 |
| TX driven low (plain GPIO, no carrier) | hi=0 lo=32605 |
| TX bit-banged ~38 kHz carrier, 5 ms (bypassing PIO) | hi=0 lo=193 |
| 3 ms after that burst | hi=0 lo=32603 |
| TX driven high steady (DC, no modulation), 3 ms | hi=0 lo=32606 |
| TX bit-banged carrier, **inverted drive** (idle=1/on=0), 20 ms | hi=0 lo=770 |
| TX bit-banged carrier, **normal drive** (idle=0/on=1), 20 ms | hi=0 lo=770 |

**Every single sample across every condition read LOW.** Across over
100,000 total samples, GPIO24 never once read HIGH — not at idle, not
during any TX activity, not under either TX drive polarity, and (crucially)
not even with the RP2350's internal pull-**up** forced on. A true floating
pin would flip HIGH under an internal pull-up (RP2350 pull-up is a real,
if weak, resistor); it did not, so the line is not simply floating — the
line is either read at a physical location that is disconnected from an
IR receiver, or the receiver is genuinely stuck/output-low, or GPIO24 is
not wired to the on-board TSOP the spec assumes.

Conclusion: this is **not** a polarity problem. Both `gpio_set_outover`
TX-invert and RX pull direction were exercised and neither changed anything,
which rules out the two triage paths the brief anticipates for "NO FRAME
everywhere." No mark-bias/stretch constant applies either — there are no
edges to bias, let alone stretch.

## What is verified

- `ir_capture_init()` and `ir_tx_init()` both claim PIO2 SMs and DMA
  channels without error (`ir_capture: init pio2 sm=0 dma=1 pin=24`,
  `ir_tx: init pio2 sm=1 dma=2 pin=20`) — the drivers themselves initialize
  correctly on real silicon; sharing pio2 between the two SMs is fine.
- The firmware boots fully to the live-decode loop after the self-test
  (`wiliir: live IR decode running`) with no crash, hang, or fault.
- Host-side logic (7 protocol encoders/decoders, frame builder, dispatcher,
  TX packer) all remain verified via `tools/test.ps1` (7/7 green) — the
  bug, whatever it is, is purely in the physical TX->RX light path or its
  GPIO wiring, not in any of the pure-logic modules.

## What is NOT verified / still open

- Whether GPIO20 (PIN_IR_TX) actually drives a physical IR LED at all —
  could not be confirmed without a camera (IR is invisible to the naked
  eye) or a scope/multimeter on the LED pins directly.
- Whether GPIO24 (PIN_IR_RX) is actually wired to a populated TSOP-style
  receiver on this board revision, vs. unpopulated/miswired/faulty.
- True TSOP idle polarity for this part — moot until basic continuity is
  confirmed, since the electrical evidence shows no coupling in either
  direction, not just an inverted one.
- Task 4 (real-remote fixtures) — **skipped entirely**, as instructed; it
  requires a human pressing buttons on physical remotes, which cannot be
  done from this session. No fixture arrays were added to
  `tests/ir_synth.h`.

## Recommended next physical-access step (for whoever has the board in hand)

1. Multimeter/scope directly on the GPIO20 pad (or the LED's own leads) to
   confirm it toggles 0V/3.3V during a TX burst — this is already expected
   to work since it's a plain GPIO drive, but rules out a solder/trace
   fault between the RP2350 and the LED.
2. Phone camera aimed at the IR LED during a TX burst (shows as a purple/
   violet glow on most phone cameras) to confirm actual light emission.
3. Multimeter on the TSOP's output pin at rest — per the datasheet for
   whatever part is populated, confirm it's actually at the expected idle
   rail (should read ~3.3V idle-high for a standard TSOP381x-style part)
   and not stuck at 0V, which would point to a dead part, missing VCC, or
   wrong physical pin mapped to GPIO24.
4. Re-run `ir_selftest()` after any physical fix; it requires no code
   changes to re-verify once the optical path is confirmed working.

## Status

Reported as **DONE_WITH_CONCERNS** per the task brief's own escalation
path: NO FRAME on everything, and the polarity checks (both TX-invert and
RX pull direction) do not explain it. Code changes for Task 9 (the
`ir_selftest()` wiring itself, and the carried-over `ir_tx_stop()` restart
fix) are complete, built, and committed; the board-side optical loopback
requires physical hardware inspection beyond what this session can perform.
