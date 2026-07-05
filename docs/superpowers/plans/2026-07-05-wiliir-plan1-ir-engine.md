# WiliIR Plan 1 — Foundation + IR Engine Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Stand up the WiliIR firmware repo and build the complete IR engine — PIO+DMA capture on GPIO24, protocol decode/encode for the Flipper protocol set, PIO carrier-modulated transmit on GPIO20 — through an on-hardware TX→RX loopback round-trip test.

**Architecture:** Unified raw-timing core: every signal is a `uint32_t` array of alternating mark/space µs durations. Capture (PIO edge-timer + endless DMA ring, polled) produces timing arrays; pure-logic decoders identify protocols; pure-logic encoders produce timing arrays; a PIO carrier modulator transmits any array. All pure-logic modules compile and test on the host with zero hardware.

**Tech Stack:** Pico SDK 2.2.0, RP2350B (`PICO_BOARD=freewili2`), LVGL v9.3, SEGGER RTT diagnostics, CMake+Ninja, host tests via MinGW GCC + CTest, PowerShell tooling.

**Spec:** `docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md` (this plan covers spec milestones 1–4; USB/DB and UI/remote are Plans 2 and 3).

## Global Constraints

- Pico SDK **2.2.0**, toolchain from `~/.pico-sdk` (versions pinned in `tools/build.ps1`).
- `PICO_BOARD=freewili2` is set in CMakeLists.txt — **never pass `-DPICO_BOARD` on the command line** (it would override RP2350B back to RP2350A).
- Diagnostics are **SEGGER RTT only** (`DIAG()` from `platform/diag.h`); no UART/USB stdio.
- Binary type `copy_to_ram`; system clock 250 MHz (set by `board_init()`).
- PIO budget: **pio0 reserved** (audio, future), **pio1 = WS2812 LEDs**, **pio2 = IR** (capture SM + TX SM share pio2's 32-instruction program space: 10 + 9 = 19 used).
- **No interrupts for IR**: capture uses an endless DMA ring polled from the main loop; TX uses a one-shot DMA polled for completion.
- IR pins: **TX = GPIO20** (`PIN_IR_TX`), **RX = GPIO24** (`PIN_IR_RX`, TSOP-style demodulating receiver, idle high, mark = low).
- C11. New IR modules use `ir_` prefix, bsp-style doc comments, and must depend only on `platform/` + Pico SDK (harvest contract — spec §5).
- Timing arrays: **even index = mark, odd index = space**, durations in µs, first entry always a mark.
- Firmware target name `wiliir`; build dir `C:/buildfiles/wiliir`; host tests dir `C:/buildfiles/wiliir-tests`.
- Commit after every task (repo already has git history — spec is the root commit).

## File Structure (this plan)

```
src/
  main.c                     boots board+LVGL; grows a live-decode loop and self-test
  boards/freewili2.h         copy from wilibsp
  platform/  display/  input/  leds/   verbatim copies from wilibsp/bsp
  gfx/color.* palette.*      verbatim copies from subghz (used by later plans' trace UI)
  ui/lvgl_port.{c,h}         verbatim copy from subghz
  lv_conf.h                  verbatim copy from subghz
  ir/
    ir_types.h               ir_protocol_t, ir_message_t, protocol names   (pure)
    ir_protocols.{c,h}       ir_match_us tolerance helper, protocol name table (pure)
    ir_decode.{c,h}          per-protocol decoders + dispatcher            (pure)
    ir_encode.{c,h}          per-protocol encoders + dispatcher            (pure)
    ir_frame.{c,h}           burst framer: raw duration stream -> frames   (pure)
    ir_tx_pack.{c,h}         µs durations -> PIO FIFO words                (pure)
    ir_capture.{c,h} + ir_capture.pio   GPIO24 PIO edge capture + DMA ring (hw)
    ir_tx.{c,h} + ir_tx.pio             GPIO20 PIO carrier modulator + DMA (hw)
tests/                       host CTest tree (test_util.h pattern from subghz)
tools/                       build/flash/rtt/test .ps1 (adapted subghz copies)
```

---

### Task 1: Repo scaffold — vendored copies, CMake, tools, hello screen

**Files:**
- Create: `.gitignore`, `CMakeLists.txt`, `src/main.c`
- Copy in: `src/platform/*`, `src/boards/freewili2.h`, `src/display/*`, `src/input/*`, `src/leds/*`, `src/gfx/*`, `src/ui/lvgl_port.{c,h}`, `src/lv_conf.h`, `lib/lvgl/`, `third_party/segger_rtt/`, `pico_sdk_import.cmake`, `tools/*.ps1`
- Modify: `src/platform/board.h` (add IR pin defines)

**Interfaces:**
- Consumes: wilibsp BSP drivers, subghz LVGL port + tooling (paths below).
- Produces: `board_init()`, `psram_init()`, `st7796_init()`, `lvgl_port_init()`, `lvgl_port_run()`, `DIAG(...)`, `PIN_IR_TX`/`PIN_IR_RX` in `platform/board.h` — everything later tasks build on. Firmware target `wiliir` builds via `tools/build.ps1`.

- [ ] **Step 1: Copy vendor files** (Git Bash):

```bash
cd "C:/~prj/Dropbox/vibeProjects/WiliIR"
SRC_BSP="C:/~prj/Dropbox/vibeProjects/wilibsp/bsp"
SRC_SUB="C:/~prj/Dropbox/vibeProjects/subghz"
mkdir -p src/{platform,display,input,leds,boards,ui,gfx,ir} third_party lib tools tests docs
cp $SRC_BSP/platform/{board.c,board.h,diag.h,ioexp.c,ioexp.h,psram.c,psram.h,psram_layout.h,spi_bus.c,spi_bus.h} src/platform/
cp $SRC_BSP/boards/freewili2.h src/boards/
cp $SRC_BSP/display/{st7796.c,st7796.h,font5x7.c,font5x7.h} src/display/
cp $SRC_BSP/input/{ft6336.c,ft6336.h,ft6336_map.c,ft6336_map.h} src/input/
cp $SRC_BSP/leds/{led_color.c,led_color.h,ws2812_driver.c,ws2812_driver.h,ws2812.pio} src/leds/
cp -r $SRC_BSP/third_party/segger_rtt third_party/
cp -r $SRC_SUB/lib/lvgl lib/
cp $SRC_SUB/src/lv_conf.h src/
cp $SRC_SUB/src/ui/{lvgl_port.c,lvgl_port.h} src/ui/
cp $SRC_SUB/src/gfx/{color.c,color.h,palette.c,palette.h} src/gfx/
cp $SRC_SUB/pico_sdk_import.cmake .
cp $SRC_SUB/tools/{build.ps1,flash.ps1,rtt.ps1,test.ps1} tools/
```

If any copied file `#include`s something not in the list above (check with a build in Step 6), copy that dependency from the same source repo too — same relative path under `src/`.

- [ ] **Step 2: Rename tooling from subghz to wiliir**

```bash
cd "C:/~prj/Dropbox/vibeProjects/WiliIR"
sed -i 's/subghz/wiliir/g' tools/build.ps1 tools/flash.ps1 tools/rtt.ps1 tools/test.ps1
grep -n "wiliir" tools/*.ps1 | head
```

Expected: build dir becomes `C:/buildfiles/wiliir`, artifact `wiliir.uf2`/`wiliir.elf`, test dir `C:/buildfiles/wiliir-tests`. Skim each script after the sed — the replacement is textual; nothing else in those scripts contains "subghz" except paths/names.

- [ ] **Step 3: Add IR pins to `src/platform/board.h`** — insert after the `PIN_LED_DATA` define:

```c
// IR (spec: docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md)
#define PIN_IR_TX      20   // IR transmitter LED (PIO carrier-modulated, pio2)
#define PIN_IR_RX      24   // IR receiver, TSOP-style demodulated envelope: idle HIGH, mark = LOW
```

- [ ] **Step 4: Write `.gitignore`**

```gitignore
build/
build-tests/
*.uf2
*.elf
```

- [ ] **Step 5: Write `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.13)

# FreeWili2 board header (PICO_RP2350A=0 -> RP2350B / 48 GPIO, 16MB flash).
# Do NOT pass -DPICO_BOARD on the command line — that overrides this.
set(PICO_BOARD freewili2 CACHE STRING "Board type")
list(APPEND PICO_BOARD_HEADER_DIRS "${CMAKE_CURRENT_LIST_DIR}/src/boards")

include(pico_sdk_import.cmake)
project(wiliir C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# --- LVGL v9.3 ---
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_LIST_DIR}/src/lv_conf.h" CACHE FILEPATH "LVGL config" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "Build LVGL examples" FORCE)
set(CONFIG_LV_BUILD_DEMOS    OFF CACHE BOOL "Build LVGL demos"    FORCE)
add_subdirectory(lib/lvgl)

add_executable(wiliir
    src/main.c
    src/platform/board.c
    src/platform/ioexp.c
    src/platform/psram.c
    src/platform/spi_bus.c
    src/display/st7796.c
    src/display/font5x7.c
    src/gfx/color.c
    src/gfx/palette.c
    src/input/ft6336.c
    src/input/ft6336_map.c
    src/leds/led_color.c
    src/leds/ws2812_driver.c
    src/ui/lvgl_port.c
    third_party/segger_rtt/SEGGER_RTT.c
    third_party/segger_rtt/SEGGER_RTT_printf.c
)
target_include_directories(wiliir PRIVATE src third_party/segger_rtt)
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/leds/ws2812.pio)
# 4KB RTT up-buffer so boot diagnostics survive until tools/rtt.ps1 attaches.
target_compile_definitions(wiliir PRIVATE BUFFER_SIZE_UP=4096)
target_link_libraries(wiliir
    pico_stdlib hardware_clocks hardware_pll hardware_gpio hardware_spi
    hardware_dma hardware_i2c hardware_irq hardware_pio lvgl
)
pico_enable_stdio_usb(wiliir 0)
pico_enable_stdio_uart(wiliir 0)
pico_set_binary_type(wiliir copy_to_ram)
pico_add_extra_outputs(wiliir)
```

- [ ] **Step 6: Write `src/main.c` (hello screen)**

```c
// src/main.c — WiliIR: boots board + LVGL, shows a hello label.
// Grows the live-decode loop (Task 7) and the loopback self-test (Task 9).
#include "platform/board.h"
#include "platform/diag.h"
#include "platform/psram.h"
#include "display/st7796.h"
#include "ui/lvgl_port.h"
#include "lvgl.h"
#include "pico/stdlib.h"

int main(void) {
    board_init();
    size_t psram_bytes = psram_init();
    DIAG("psram: %u KiB, selftest %s\n", (unsigned)(psram_bytes / 1024u),
         (psram_bytes && psram_selftest(64u * 1024u)) ? "PASS" : "FAIL");
    st7796_init();
    lv_init();
    lvgl_port_init();
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text(label, "WiliIR - hello");
    lv_obj_center(label);
    board_backlight_set(1);
    DIAG("wiliir: hello up\n");
    while (true) {
        lvgl_port_run();
        sleep_ms(2);
    }
}
```

If `board_backlight_set` does not exist in the copied `platform/board.h`, grep `src/platform/board.h` and `src/display/st7796.h` for the backlight helper the BSP actually exports (it drives `PIN_LCD_BL`) and call that instead.

- [ ] **Step 7: Build**

Run: `powershell -File tools/build.ps1`
Expected: `Build OK -> C:/buildfiles/wiliir/wiliir.uf2`. Fix any missing-include fallout by copying the missing file from the owning repo (Step 1 note).

- [ ] **Step 8: (hardware, if a board is attached) Flash + verify**

Run: `powershell -File tools/flash.ps1` then `powershell -File tools/rtt.ps1`
Expected: RTT prints the psram line and `wiliir: hello up`; LCD shows the label.
No board? Note it and move on — Task 9 is the hardware gate.

- [ ] **Step 9: Commit**

```bash
git add -A && git commit -m "feat: scaffold WiliIR — BSP copies, LVGL, tools, hello screen"
```

---

### Task 2: Host test harness + IR types + NEC/NECext decode & encode

**Files:**
- Create: `src/ir/ir_types.h`, `src/ir/ir_protocols.h`, `src/ir/ir_protocols.c`, `src/ir/ir_decode.h`, `src/ir/ir_decode.c`, `src/ir/ir_encode.h`, `src/ir/ir_encode.c`
- Create: `tests/CMakeLists.txt`, `tests/test_util.h`, `tests/ir_synth.h`, `tests/test_ir_nec.c`

**Interfaces:**
- Consumes: nothing from firmware — pure C11, no Pico SDK includes.
- Produces (used by every later task):
  - `ir_protocol_t` enum, `ir_message_t {ir_protocol_t protocol; uint32_t address; uint32_t command; bool repeat;}`, `const char *ir_protocol_name(ir_protocol_t)` (Flipper `.ir` names), `IR_MAX_TIMINGS` (512)
  - `bool ir_match_us(uint32_t actual, uint32_t expected)` — tolerance = expected*30% + 60 µs
  - `bool ir_decode_nec(const uint32_t *t, uint32_t n, ir_message_t *out)`
  - `uint32_t ir_encode(const ir_message_t *msg, uint32_t *t, uint32_t max)` — returns timing count, 0 on error/overflow

- [ ] **Step 1: Write `tests/test_util.h`** — copy verbatim from `C:/~prj/Dropbox/vibeProjects/subghz/tests/test_util.h` (ASSERT_EQ / ASSERT_TRUE / TEST_RETURN macros, g_failures counter).

- [ ] **Step 2: Write `src/ir/ir_types.h`**

```c
// src/ir/ir_types.h — core IR value types (pure logic, host-testable).
// Timing arrays: alternating mark/space durations in us; index 0 is a mark.
#ifndef IR_TYPES_H
#define IR_TYPES_H
#include <stdint.h>
#include <stdbool.h>

#define IR_MAX_TIMINGS 512u

typedef enum {
    IR_PROTO_UNKNOWN = 0,
    IR_PROTO_NEC,        // 8-bit addr + 8-bit cmd, both complement-checked
    IR_PROTO_NECEXT,     // 16-bit addr + 16-bit cmd, no complement check
    IR_PROTO_SAMSUNG32,
    IR_PROTO_RC5,        // includes RC5X (inverted S2 = command bit 6)
    IR_PROTO_RC6,
    IR_PROTO_SIRC,       // 12-bit: cmd7 + addr5
    IR_PROTO_SIRC15,     // cmd7 + addr8
    IR_PROTO_SIRC20,     // cmd7 + addr13
    IR_PROTO_KASEIKYO,   // 48-bit: address = bits[0..23], command = bits[24..47]
    IR_PROTO_RCA,        // addr4 + cmd8, complement-checked
    IR_PROTO_COUNT
} ir_protocol_t;

typedef struct {
    ir_protocol_t protocol;
    uint32_t address;
    uint32_t command;
    bool repeat;         // true for a NEC repeat frame
} ir_message_t;

// Flipper .ir file protocol name ("NEC", "NECext", "Samsung32", ...).
const char *ir_protocol_name(ir_protocol_t p);
#endif
```

- [ ] **Step 3: Write `src/ir/ir_protocols.h` + `.c`**

```c
// src/ir/ir_protocols.h — shared timing matcher + protocol name table.
#ifndef IR_PROTOCOLS_H
#define IR_PROTOCOLS_H
#include "ir_types.h"

// True when `actual` is within expected*30% + 60us of `expected`.
// Wide enough for consumer-remote jitter, tight enough to separate bit cells.
static inline bool ir_match_us(uint32_t actual, uint32_t expected) {
    uint32_t tol = expected * 3u / 10u + 60u;
    uint32_t d = actual > expected ? actual - expected : expected - actual;
    return d <= tol;
}
#endif
```

```c
// src/ir/ir_protocols.c
#include "ir_protocols.h"

const char *ir_protocol_name(ir_protocol_t p) {
    switch (p) {
    case IR_PROTO_NEC:       return "NEC";
    case IR_PROTO_NECEXT:    return "NECext";
    case IR_PROTO_SAMSUNG32: return "Samsung32";
    case IR_PROTO_RC5:       return "RC5";
    case IR_PROTO_RC6:       return "RC6";
    case IR_PROTO_SIRC:      return "SIRC";
    case IR_PROTO_SIRC15:    return "SIRC15";
    case IR_PROTO_SIRC20:    return "SIRC20";
    case IR_PROTO_KASEIKYO:  return "Kaseikyo";
    case IR_PROTO_RCA:       return "RCA";
    default:                 return "raw";
    }
}
```

- [ ] **Step 4: Write `tests/ir_synth.h`** — nominal-frame synthesizers used as decode fixtures (published reference timings; real-remote captures get added after Task 9 runs on hardware):

```c
// tests/ir_synth.h — build nominal protocol frames as mark/space us arrays.
#ifndef IR_SYNTH_H
#define IR_SYNTH_H
#include <stdint.h>

// NEC: 9000/4500 header, bits mark 560 + space 560(0)/1690(1) LSB-first,
// 32 data bits (addr, ~addr, cmd, ~cmd), 560 stop mark. Returns count (67).
static uint32_t synth_nec32(uint32_t v32, uint32_t *t) {
    uint32_t n = 0;
    t[n++] = 9000; t[n++] = 4500;
    for (int i = 0; i < 32; i++) {
        t[n++] = 560;
        t[n++] = (v32 >> i) & 1u ? 1690 : 560;
    }
    t[n++] = 560;
    return n;
}

// Apply +/-8% alternating jitter in place (decode must survive real slop).
static void jitter(uint32_t *t, uint32_t n) {
    for (uint32_t i = 0; i < n; i++)
        t[i] = (i & 1u) ? t[i] * 108u / 100u : t[i] * 92u / 100u;
}
#endif
```

- [ ] **Step 5: Write the failing test `tests/test_ir_nec.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_decode.h"
#include "ir_encode.h"

int main(void) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;

    // NEC addr 0x04 cmd 0x08 -> frame value LSB-first: 04 FB 08 F7
    uint32_t n = synth_nec32(0xF708FB04u, t);
    ASSERT_EQ(n, 67);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_NEC);
    ASSERT_EQ(m.address, 0x04);
    ASSERT_EQ(m.command, 0x08);
    ASSERT_TRUE(!m.repeat);

    // Same frame with 8% jitter still decodes.
    n = synth_nec32(0xF708FB04u, t); jitter(t, n);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_EQ(m.command, 0x08);

    // Broken complements -> NECext (16-bit addr, 16-bit cmd), never NEC.
    n = synth_nec32(0x00563412u, t);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_NECEXT);
    ASSERT_EQ(m.address, 0x3412);
    ASSERT_EQ(m.command, 0x0056);

    // NEC repeat frame: 9000 / 2250 / 560.
    uint32_t r[3] = {9000, 2250, 560};
    ASSERT_TRUE(ir_decode_nec(r, 3, &m));
    ASSERT_TRUE(m.repeat);

    // Garbage does not decode.
    uint32_t g[5] = {100, 100, 100, 100, 100};
    ASSERT_TRUE(!ir_decode_nec(g, 5, &m));

    // Encode -> decode round-trip, NEC and NECext.
    ir_message_t in = {IR_PROTO_NEC, 0x5A, 0xC3, false};
    n = ir_encode(&in, t, IR_MAX_TIMINGS);
    ASSERT_EQ(n, 67);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_NEC);
    ASSERT_EQ(m.address, 0x5A); ASSERT_EQ(m.command, 0xC3);

    ir_message_t inx = {IR_PROTO_NECEXT, 0xBEEF, 0x1234, false};
    n = ir_encode(&inx, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_NECEXT);
    ASSERT_EQ(m.address, 0xBEEF); ASSERT_EQ(m.command, 0x1234);

    // Repeat-frame encode round-trip.
    ir_message_t rin = {IR_PROTO_NEC, 0, 0, true};
    n = ir_encode(&rin, t, IR_MAX_TIMINGS);
    ASSERT_EQ(n, 3);
    ASSERT_TRUE(ir_decode_nec(t, n, &m));
    ASSERT_TRUE(m.repeat);

    TEST_RETURN();
}
```

- [ ] **Step 6: Write `tests/CMakeLists.txt`** (subghz pattern — plain host C, no SDK):

```cmake
cmake_minimum_required(VERSION 3.13)
project(wiliir_tests C)
set(CMAKE_C_STANDARD 11)
enable_testing()
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_executable(test_ir_nec test_ir_nec.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_nec PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_nec COMMAND test_ir_nec)
```

- [ ] **Step 7: Run tests to verify they fail**

Run: `powershell -File tools/test.ps1`
Expected: FAIL — compile error, `ir_decode.h` / functions not written yet.

- [ ] **Step 8: Write `src/ir/ir_decode.h`** (declares the full set now; Tasks 3–5 fill in bodies):

```c
// src/ir/ir_decode.h — protocol decoders over mark/space us timing arrays.
// Input convention: t[0] is a mark; entries alternate mark/space.
// Each decoder returns true and fills *out only on a strict-tolerance match.
#ifndef IR_DECODE_H
#define IR_DECODE_H
#include "ir_types.h"

bool ir_decode_nec(const uint32_t *t, uint32_t n, ir_message_t *out);       // NEC + NECext + repeat
bool ir_decode_samsung32(const uint32_t *t, uint32_t n, ir_message_t *out); // Task 3
bool ir_decode_sirc(const uint32_t *t, uint32_t n, ir_message_t *out);      // Task 3 (12/15/20)
bool ir_decode_rca(const uint32_t *t, uint32_t n, ir_message_t *out);       // Task 3
bool ir_decode_rc5(const uint32_t *t, uint32_t n, ir_message_t *out);       // Task 4
bool ir_decode_rc6(const uint32_t *t, uint32_t n, ir_message_t *out);       // Task 4
bool ir_decode_kaseikyo(const uint32_t *t, uint32_t n, ir_message_t *out);  // Task 5

// Dispatcher (Task 6): first strict match in a fixed order.
bool ir_decode(const uint32_t *t, uint32_t n, ir_message_t *out);
// All strict matches (ambiguity surfaced to the UI, spec section 8). Returns count.
uint32_t ir_decode_all(const uint32_t *t, uint32_t n, ir_message_t *out, uint32_t max);
#endif
```

- [ ] **Step 9: Write `src/ir/ir_decode.c`** — shared bit readers + NEC (Tasks 3–5 append to this file):

```c
// src/ir/ir_decode.c — pure-logic protocol decoders (no Pico SDK).
#include "ir_decode.h"
#include "ir_protocols.h"

// Pulse-distance bits: constant mark, space width selects the bit.
// Consumes exactly 2*n_bits entries starting at t[0] (a mark).
// Checks the wider space first: tolerance bands can overlap at the margin,
// and wide-first resolves the tie toward the more specific match.
static bool pd_bits(const uint32_t *t, uint32_t n, uint32_t n_bits,
                    uint32_t mark, uint32_t space0, uint32_t space1,
                    bool lsb_first, uint64_t *out) {
    if (n < 2u * n_bits) return false;
    uint64_t v = 0;
    for (uint32_t i = 0; i < n_bits; i++) {
        if (!ir_match_us(t[2*i], mark)) return false;
        uint32_t sp = t[2*i + 1];
        uint32_t bit;
        if (ir_match_us(sp, space1)) bit = 1;
        else if (ir_match_us(sp, space0)) bit = 0;
        else return false;
        if (bit) v |= 1ull << (lsb_first ? i : (n_bits - 1u - i));
    }
    *out = v;
    return true;
}

// Pulse-width bits: mark width selects the bit, constant separator space.
// Consumes 2*n_bits - 1 entries (no space after the final mark).
static bool pw_bits(const uint32_t *t, uint32_t n, uint32_t n_bits,
                    uint32_t mark0, uint32_t mark1, uint32_t space,
                    uint64_t *out) {
    if (n < 2u * n_bits - 1u) return false;
    uint64_t v = 0;
    for (uint32_t i = 0; i < n_bits; i++) {
        uint32_t m = t[2*i];
        if (ir_match_us(m, mark1)) v |= 1ull << i;          // wide-first (see pd_bits)
        else if (!ir_match_us(m, mark0)) return false;
        if (i + 1 < n_bits && !ir_match_us(t[2*i + 1], space)) return false;
    }
    *out = v;
    return true;
}

bool ir_decode_nec(const uint32_t *t, uint32_t n, ir_message_t *out) {
    // Repeat frame: 9000 mark, 2250 space, 560 stop mark.
    if (n == 3 && ir_match_us(t[0], 9000) && ir_match_us(t[1], 2250) &&
        ir_match_us(t[2], 560)) {
        out->protocol = IR_PROTO_NEC; out->address = 0; out->command = 0;
        out->repeat = true;
        return true;
    }
    if (n < 67) return false;
    if (!ir_match_us(t[0], 9000) || !ir_match_us(t[1], 4500)) return false;
    uint64_t v;
    if (!pd_bits(t + 2, n - 2, 32, 560, 560, 1690, true, &v)) return false;
    if (!ir_match_us(t[66], 560)) return false;             // stop mark
    uint8_t a = (uint8_t)v, na = (uint8_t)(v >> 8);
    uint8_t c = (uint8_t)(v >> 16), nc = (uint8_t)(v >> 24);
    out->repeat = false;
    if ((uint8_t)(a ^ na) == 0xFF && (uint8_t)(c ^ nc) == 0xFF) {
        out->protocol = IR_PROTO_NEC; out->address = a; out->command = c;
    } else {
        // Flipper NECext: 16-bit address + 16-bit command, no parity demands.
        out->protocol = IR_PROTO_NECEXT;
        out->address = (uint32_t)(v & 0xFFFFu);
        out->command = (uint32_t)((v >> 16) & 0xFFFFu);
    }
    return true;
}
```

`pw_bits` is unused until Task 3 — mark it `static __attribute__((unused)) bool pw_bits(...)` for now (MinGW GCC and arm-gcc both accept it) and remove the attribute in Task 3 when SIRC starts calling it. Do NOT write `(void)pw_bits;` at file scope — that is not valid C.

- [ ] **Step 10: Write `src/ir/ir_encode.h` + `.c`** — dispatcher + NEC encoder:

```c
// src/ir/ir_encode.h — protocol encoders -> mark/space us timing arrays.
#ifndef IR_ENCODE_H
#define IR_ENCODE_H
#include "ir_types.h"
// Renders one frame. Returns the timing count, or 0 on unsupported
// protocol / buffer overflow. Output follows the mark-first convention.
uint32_t ir_encode(const ir_message_t *msg, uint32_t *t, uint32_t max);
#endif
```

```c
// src/ir/ir_encode.c — pure-logic protocol encoders (no Pico SDK).
#include "ir_encode.h"

// Bounds-checked append; *n set to UINT32_MAX poisons the frame on overflow.
static void emit(uint32_t *t, uint32_t *n, uint32_t max, uint32_t dur) {
    if (*n >= max) { *n = UINT32_MAX; return; }
    t[(*n)++] = dur;
}

static uint32_t enc_pd(uint32_t *t, uint32_t max, uint32_t hdr_mark, uint32_t hdr_space,
                       uint32_t mark, uint32_t space0, uint32_t space1,
                       uint64_t v, uint32_t n_bits, uint32_t stop_mark) {
    uint32_t n = 0;
    emit(t, &n, max, hdr_mark); emit(t, &n, max, hdr_space);
    for (uint32_t i = 0; i < n_bits && n != UINT32_MAX; i++) {
        emit(t, &n, max, mark);
        emit(t, &n, max, ((v >> i) & 1u) ? space1 : space0);
    }
    if (n != UINT32_MAX) emit(t, &n, max, stop_mark);
    return n == UINT32_MAX ? 0 : n;
}

static uint32_t enc_nec(const ir_message_t *m, uint32_t *t, uint32_t max) {
    if (m->repeat) {
        if (max < 3) return 0;
        t[0] = 9000; t[1] = 2250; t[2] = 560;
        return 3;
    }
    uint64_t v;
    if (m->protocol == IR_PROTO_NEC) {
        uint8_t a = (uint8_t)m->address, c = (uint8_t)m->command;
        v = a | ((uint64_t)(uint8_t)~a << 8) | ((uint64_t)c << 16) |
            ((uint64_t)(uint8_t)~c << 24);
    } else { // NECext
        v = (m->address & 0xFFFFu) | ((uint64_t)(m->command & 0xFFFFu) << 16);
    }
    return enc_pd(t, max, 9000, 4500, 560, 560, 1690, v, 32, 560);
}

uint32_t ir_encode(const ir_message_t *msg, uint32_t *t, uint32_t max) {
    switch (msg->protocol) {
    case IR_PROTO_NEC:
    case IR_PROTO_NECEXT:    return enc_nec(msg, t, max);
    default:                 return 0;   // remaining protocols land in Tasks 3-5
    }
}
```

- [ ] **Step 11: Run tests to verify they pass**

Run: `powershell -File tools/test.ps1`
Expected: `100% tests passed` (1 test: `ir_nec`).

- [ ] **Step 12: Commit**

```bash
git add -A && git commit -m "feat: IR types + NEC/NECext decode+encode with host tests"
```

---

### Task 3: Samsung32, SIRC(12/15/20), RCA decode & encode

**Files:**
- Modify: `src/ir/ir_decode.c` (append decoders), `src/ir/ir_encode.c` (append encoders + extend dispatcher)
- Create: `tests/test_ir_pd.c`
- Modify: `tests/CMakeLists.txt` (register test)

**Interfaces:**
- Consumes: `pd_bits`/`pw_bits`/`enc_pd`/`emit` from Task 2 (same files).
- Produces: working `ir_decode_samsung32/sirc/rca`, `ir_encode` handling `IR_PROTO_SAMSUNG32`, `IR_PROTO_SIRC/15/20`, `IR_PROTO_RCA`.

Protocol reference (all timings µs):
- **Samsung32**: header 4500/4500; bits mark 550 + space 550(0)/1650(1), LSB-first; 32 data bits = addr8, addr8 again, cmd8, ~cmd8; stop mark 550. Count = 67. Validate the repeated address byte and the command complement.
- **SIRC**: header 2400/600; pulse-width bits LSB-first: mark 600(0)/1200(1), separator space 600; **no stop bit** — the frame simply ends after the last mark. Counts: SIRC12 = 25, SIRC15 = 31, SIRC20 = 41 entries. Fields LSB-first: cmd7 then addr5 / addr8 / addr13.
- **RCA**: header 4000/4000; bits mark 500 + space 1000(0)/2000(1), **MSB-first**; 24 data bits = addr4, cmd8, ~addr4, ~cmd8; stop mark 500. Count = 51. Validate both complements.

- [ ] **Step 1: Write the failing test `tests/test_ir_pd.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_decode.h"
#include "ir_encode.h"

// Round-trip helper: encode msg, decode with `dec`, compare all fields.
static void roundtrip(bool (*dec)(const uint32_t*, uint32_t, ir_message_t*),
                      ir_message_t in) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;
    uint32_t n = ir_encode(&in, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(dec(t, n, &m));
    ASSERT_EQ(m.protocol, in.protocol);
    ASSERT_EQ(m.address, in.address);
    ASSERT_EQ(m.command, in.command);
    jitter(t, n);
    ASSERT_TRUE(dec(t, n, &m));           // survives 8% jitter
    ASSERT_EQ(m.command, in.command);
}

int main(void) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;

    roundtrip(ir_decode_samsung32, (ir_message_t){IR_PROTO_SAMSUNG32, 0x07, 0x02, false});
    roundtrip(ir_decode_sirc,      (ir_message_t){IR_PROTO_SIRC,   0x01,   0x15, false});
    roundtrip(ir_decode_sirc,      (ir_message_t){IR_PROTO_SIRC15, 0x97,   0x15, false});
    roundtrip(ir_decode_sirc,      (ir_message_t){IR_PROTO_SIRC20, 0x1A37, 0x15, false});
    roundtrip(ir_decode_rca,       (ir_message_t){IR_PROTO_RCA,    0x0A,   0x55, false});

    // Samsung32 with a broken command complement must NOT decode.
    ir_message_t bad = {IR_PROTO_SAMSUNG32, 0x07, 0x02, false};
    uint32_t n = ir_encode(&bad, t, IR_MAX_TIMINGS);
    t[2 + 2*31 + 1] = t[2 + 2*31 + 1] > 1000 ? 550 : 1650;  // flip last data bit's space
    ASSERT_TRUE(!ir_decode_samsung32(t, n, &m));

    // SIRC variant is chosen by exact edge count: a 12-bit frame is SIRC, not SIRC15.
    ir_message_t s12 = {IR_PROTO_SIRC, 0x1F, 0x7F, false};
    n = ir_encode(&s12, t, IR_MAX_TIMINGS);
    ASSERT_EQ(n, 25);
    ASSERT_TRUE(ir_decode_sirc(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_SIRC);

    // NEC frame must not decode as Samsung32 (different header) or RCA.
    n = synth_nec32(0xF708FB04u, t);
    ASSERT_TRUE(!ir_decode_samsung32(t, n, &m));
    ASSERT_TRUE(!ir_decode_rca(t, n, &m));

    TEST_RETURN();
}
```

- [ ] **Step 2: Register in `tests/CMakeLists.txt`** (same source list as `test_ir_nec`):

```cmake
add_executable(test_ir_pd test_ir_pd.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_pd PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_pd COMMAND test_ir_pd)
```

- [ ] **Step 3: Run tests to verify the new one fails**

Run: `powershell -File tools/test.ps1`
Expected: `ir_nec` passes; `ir_pd` fails to link or asserts (decoders return false / encode returns 0).

- [ ] **Step 4: Append decoders to `src/ir/ir_decode.c`** (remove the `(void)pw_bits;` line from Task 2):

```c
bool ir_decode_samsung32(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 67) return false;
    if (!ir_match_us(t[0], 4500) || !ir_match_us(t[1], 4500)) return false;
    uint64_t v;
    if (!pd_bits(t + 2, n - 2, 32, 550, 550, 1650, true, &v)) return false;
    if (!ir_match_us(t[66], 550)) return false;             // stop mark
    uint8_t a1 = (uint8_t)v, a2 = (uint8_t)(v >> 8);
    uint8_t c = (uint8_t)(v >> 16), nc = (uint8_t)(v >> 24);
    if (a1 != a2 || (uint8_t)(c ^ nc) != 0xFF) return false;
    out->protocol = IR_PROTO_SAMSUNG32;
    out->address = a1; out->command = c; out->repeat = false;
    return true;
}

bool ir_decode_sirc(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 25) return false;
    if (!ir_match_us(t[0], 2400) || !ir_match_us(t[1], 600)) return false;
    // Variant by exact edge count: 2 header + 2*bits - 1.
    uint32_t bits;
    ir_protocol_t proto;
    if      (n == 25) { bits = 12; proto = IR_PROTO_SIRC;   }
    else if (n == 31) { bits = 15; proto = IR_PROTO_SIRC15; }
    else if (n == 41) { bits = 20; proto = IR_PROTO_SIRC20; }
    else return false;
    uint64_t v;
    if (!pw_bits(t + 2, n - 2, bits, 600, 1200, 600, &v)) return false;
    out->protocol = proto;
    out->command  = (uint32_t)(v & 0x7Fu);                  // cmd7 first, LSB-first
    out->address  = (uint32_t)(v >> 7);                     // addr5 / addr8 / addr13
    out->repeat   = false;
    return true;
}

bool ir_decode_rca(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 51) return false;
    if (!ir_match_us(t[0], 4000) || !ir_match_us(t[1], 4000)) return false;
    uint64_t v;
    if (!pd_bits(t + 2, n - 2, 24, 500, 1000, 2000, false, &v)) return false;  // MSB-first
    if (!ir_match_us(t[50], 500)) return false;             // stop mark
    uint32_t a  = (uint32_t)((v >> 20) & 0xFu);
    uint32_t c  = (uint32_t)((v >> 12) & 0xFFu);
    uint32_t na = (uint32_t)((v >> 8)  & 0xFu);
    uint32_t nc = (uint32_t)( v        & 0xFFu);
    if ((a ^ na) != 0xFu || (c ^ nc) != 0xFFu) return false;
    out->protocol = IR_PROTO_RCA;
    out->address = a; out->command = c; out->repeat = false;
    return true;
}
```

- [ ] **Step 5: Append encoders to `src/ir/ir_encode.c`** and extend the `ir_encode` switch:

```c
static uint32_t enc_samsung32(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint8_t a = (uint8_t)m->address, c = (uint8_t)m->command;
    uint64_t v = a | ((uint64_t)a << 8) | ((uint64_t)c << 16) |
                 ((uint64_t)(uint8_t)~c << 24);
    return enc_pd(t, max, 4500, 4500, 550, 550, 1650, v, 32, 550);
}

static uint32_t enc_sirc(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint32_t bits = m->protocol == IR_PROTO_SIRC ? 12 :
                    m->protocol == IR_PROTO_SIRC15 ? 15 : 20;
    uint64_t v = (m->command & 0x7Fu) | ((uint64_t)m->address << 7);
    uint32_t n = 0;
    emit(t, &n, max, 2400); emit(t, &n, max, 600);
    for (uint32_t i = 0; i < bits && n != UINT32_MAX; i++) {
        emit(t, &n, max, ((v >> i) & 1u) ? 1200 : 600);     // pulse-width mark
        if (i + 1 < bits) emit(t, &n, max, 600);            // separator space
    }
    return n == UINT32_MAX ? 0 : n;
}

static uint32_t enc_rca(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint32_t a = m->address & 0xFu, c = m->command & 0xFFu;
    uint64_t v = ((uint64_t)a << 20) | ((uint64_t)c << 12) |
                 ((uint64_t)(a ^ 0xFu) << 8) | (c ^ 0xFFu);
    // enc_pd emits LSB-first; RCA is MSB-first, so pre-reverse the 24 bits.
    uint64_t rv = 0;
    for (uint32_t i = 0; i < 24; i++) if ((v >> i) & 1u) rv |= 1ull << (23 - i);
    return enc_pd(t, max, 4000, 4000, 500, 1000, 2000, rv, 24, 500);
}
```

In `ir_encode`, add before `default:`:

```c
    case IR_PROTO_SAMSUNG32: return enc_samsung32(msg, t, max);
    case IR_PROTO_SIRC:
    case IR_PROTO_SIRC15:
    case IR_PROTO_SIRC20:    return enc_sirc(msg, t, max);
    case IR_PROTO_RCA:       return enc_rca(msg, t, max);
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `powershell -File tools/test.ps1`
Expected: `100% tests passed` (2 tests).

- [ ] **Step 7: Commit**

```bash
git add -A && git commit -m "feat: Samsung32, SIRC12/15/20, RCA decode+encode"
```

---

### Task 4: RC5 and RC6 (Manchester) decode & encode

**Files:**
- Modify: `src/ir/ir_decode.c`, `src/ir/ir_encode.c`
- Create: `tests/test_ir_manchester.c`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `ir_decode_rc5`, `ir_decode_rc6`, `ir_encode` handling `IR_PROTO_RC5`/`IR_PROTO_RC6`.
- Toggle-bit policy (both protocols): decode **ignores** the toggle bit's value; encode always emits toggle = 0. Round-trips are stable; per-keypress toggling is a future refinement (documented limitation, spec §4).

Protocol reference:
- **RC5**: no header. 14 bits, MSB-first: S1(always 1), S2, T(toggle), addr5, cmd6. Manchester with 889 µs half-bits: bit 1 = space→mark, bit 0 = mark→space. The frame's leading space half (S1 is a 1-bit) is invisible — captures start at the first mark — so decode prepends one implicit space half-bit; a trailing space half is eaten by the gap. RC5X: an inverted S2 supplies command bit 6 (`cmd |= (!S2) << 6`).
- **RC6 (mode 0)**: leader 2666 mark + 889 space; then Manchester with 444 µs half-bits, **opposite polarity to RC5**: bit 1 = mark→space, bit 0 = space→mark. Stream: start bit (1), 3 mode bits (000), toggle bit at **double width** (889 halves), then addr8 + cmd8 MSB-first. Total after leader: 44 half-bit units; the final unit may be an invisible trailing space (accept 43, pad to 44).

- [ ] **Step 1: Write the failing test `tests/test_ir_manchester.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_decode.h"
#include "ir_encode.h"

int main(void) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;

    // RC5 round-trip (cmd < 64 so S2 field bit is 1 / plain RC5).
    ir_message_t r5 = {IR_PROTO_RC5, 0x05, 0x35, false};
    uint32_t n = ir_encode(&r5, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(ir_decode_rc5(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_RC5);
    ASSERT_EQ(m.address, 0x05); ASSERT_EQ(m.command, 0x35);

    // RC5X: command bit 6 set travels via inverted S2.
    ir_message_t r5x = {IR_PROTO_RC5, 0x10, 0x7A, false};
    n = ir_encode(&r5x, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(ir_decode_rc5(t, n, &m));
    ASSERT_EQ(m.command, 0x7A);

    // RC5 with jitter.
    n = ir_encode(&r5, t, IR_MAX_TIMINGS); jitter(t, n);
    ASSERT_TRUE(ir_decode_rc5(t, n, &m));
    ASSERT_EQ(m.command, 0x35);

    // RC6 round-trip.
    ir_message_t r6 = {IR_PROTO_RC6, 0x07, 0x0D, false};
    n = ir_encode(&r6, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(ir_decode_rc6(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_RC6);
    ASSERT_EQ(m.address, 0x07); ASSERT_EQ(m.command, 0x0D);

    // RC6 with jitter.
    n = ir_encode(&r6, t, IR_MAX_TIMINGS); jitter(t, n);
    ASSERT_TRUE(ir_decode_rc6(t, n, &m));
    ASSERT_EQ(m.command, 0x0D);

    // Cross-rejection: an RC6 frame is not RC5, an NEC frame is neither.
    n = ir_encode(&r6, t, IR_MAX_TIMINGS);
    ASSERT_TRUE(!ir_decode_rc5(t, n, &m));
    n = synth_nec32(0xF708FB04u, t);
    ASSERT_TRUE(!ir_decode_rc5(t, n, &m));
    ASSERT_TRUE(!ir_decode_rc6(t, n, &m));

    TEST_RETURN();
}
```

- [ ] **Step 2: Register in `tests/CMakeLists.txt`** (same pattern as `test_ir_pd`, name `ir_manchester`).

- [ ] **Step 3: Run tests — new test fails** (`powershell -File tools/test.ps1`).

- [ ] **Step 4: Append RC5 to `src/ir/ir_decode.c`**

```c
bool ir_decode_rc5(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 10 || n > 28) return false;
    // Expand durations into 889us half-bit levels. Even index = mark.
    // Prepend the invisible leading space half (S1's first half).
    uint8_t hb[32]; uint32_t nh = 0;
    hb[nh++] = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t units;
        if (ir_match_us(t[i], 889)) units = 1;
        else if (ir_match_us(t[i], 1778)) units = 2;
        else return false;
        uint8_t lvl = (i & 1u) ? 0 : 1;
        for (uint32_t u = 0; u < units; u++) {
            if (nh >= 32) return false;
            hb[nh++] = lvl;
        }
    }
    if (nh == 27) hb[nh++] = 0;      // final 0-bit's space half eaten by the gap
    if (nh != 28) return false;
    uint32_t bits = 0;
    for (uint32_t b = 0; b < 14; b++) {
        uint8_t h0 = hb[2*b], h1 = hb[2*b + 1];
        if (h0 == 0 && h1 == 1)      bits = (bits << 1) | 1u;  // space->mark = 1
        else if (h0 == 1 && h1 == 0) bits = (bits << 1);
        else return false;
    }
    if (!(bits & (1u << 13))) return false;      // S1 must be 1
    uint32_t s2 = (bits >> 12) & 1u;
    out->protocol = IR_PROTO_RC5;
    out->address  = (bits >> 6) & 0x1Fu;
    out->command  = (bits & 0x3Fu) | ((s2 ^ 1u) << 6);   // RC5X extension bit
    out->repeat   = false;                               // toggle (bit 11) ignored
    return true;
}
```

- [ ] **Step 5: Append RC6 to `src/ir/ir_decode.c`**

```c
// Read one RC6 Manchester bit of `width` half-units from hb at *idx.
// Returns 1 / 0, or -1 on an invalid (non-uniform or same-level) cell.
static int rc6_take_bit(const uint8_t *hb, uint32_t nh, uint32_t *idx, uint32_t width) {
    if (*idx + 2u * width > nh) return -1;
    uint8_t h0 = hb[*idx], h1 = hb[*idx + width];
    for (uint32_t u = 1; u < width; u++)
        if (hb[*idx + u] != h0 || hb[*idx + width + u] != h1) return -1;
    *idx += 2u * width;
    if (h0 == 1 && h1 == 0) return 1;            // mark->space = 1 (RC6 polarity)
    if (h0 == 0 && h1 == 1) return 0;
    return -1;
}

bool ir_decode_rc6(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 20) return false;
    if (!ir_match_us(t[0], 2666) || !ir_match_us(t[1], 889)) return false;
    // Expand the rest into 444us half-bit units (1..3 units per duration).
    uint8_t hb[64]; uint32_t nh = 0;
    for (uint32_t i = 2; i < n; i++) {
        uint32_t units = 0;
        for (uint32_t u = 1; u <= 3; u++)
            if (ir_match_us(t[i], 444u * u)) { units = u; break; }
        if (!units) return false;
        uint8_t lvl = (i & 1u) ? 0 : 1;
        for (uint32_t u = 0; u < units; u++) {
            if (nh >= 64) return false;
            hb[nh++] = lvl;
        }
    }
    // start(2) + mode(6) + toggle(4) + data(32) = 44 units; trailing space
    // half of a final 0-bit is eaten by the gap.
    if (nh == 43) hb[nh++] = 0;
    if (nh != 44) return false;
    uint32_t idx = 0;
    if (rc6_take_bit(hb, nh, &idx, 1) != 1) return false;         // start bit = 1
    for (int i = 0; i < 3; i++)
        if (rc6_take_bit(hb, nh, &idx, 1) != 0) return false;     // mode 000
    if (rc6_take_bit(hb, nh, &idx, 2) < 0) return false;          // toggle, ignored
    uint32_t v = 0;
    for (int i = 0; i < 16; i++) {
        int b = rc6_take_bit(hb, nh, &idx, 1);
        if (b < 0) return false;
        v = (v << 1) | (uint32_t)b;                               // MSB-first
    }
    out->protocol = IR_PROTO_RC6;
    out->address  = (v >> 8) & 0xFFu;
    out->command  = v & 0xFFu;
    out->repeat   = false;
    return true;
}
```

- [ ] **Step 6: Append RC5/RC6 encoders to `src/ir/ir_encode.c`** and extend the switch:

```c
// Merge a half-bit level array into mark/space durations. Drops leading and
// trailing space runs (invisible over the air). Returns count or 0.
static uint32_t merge_halves(const uint8_t *hb, uint32_t nh, uint32_t half_us,
                             uint32_t *t, uint32_t *n, uint32_t max) {
    uint32_t i = 0;
    while (i < nh && hb[i] == 0) i++;
    while (i < nh) {
        uint8_t lvl = hb[i];
        uint32_t units = 0;
        while (i < nh && hb[i] == lvl) { units++; i++; }
        if (lvl == 0 && i >= nh) break;                  // trailing space
        emit(t, n, max, units * half_us);
    }
    return *n == UINT32_MAX ? 0 : *n;
}

static uint32_t enc_rc5(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint32_t s2 = ((m->command >> 6) & 1u) ^ 1u;         // RC5X extension
    uint32_t bits = (1u << 13) | (s2 << 12) |            // S1=1, S2, toggle=0
                    ((m->address & 0x1Fu) << 6) | (m->command & 0x3Fu);
    uint8_t hb[28];
    for (uint32_t b = 0; b < 14; b++) {
        uint32_t bit = (bits >> (13 - b)) & 1u;
        hb[2*b]     = bit ? 0 : 1;                       // 1 = space->mark
        hb[2*b + 1] = bit ? 1 : 0;
    }
    uint32_t n = 0;
    return merge_halves(hb, 28, 889, t, &n, max);
}

static uint32_t enc_rc6(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint8_t hb[44]; uint32_t p = 0;
    // start=1, mode=000, toggle=0 (double width), then addr8+cmd8 MSB-first.
    hb[p++] = 1; hb[p++] = 0;                            // start: mark->space = 1
    for (int i = 0; i < 3; i++) { hb[p++] = 0; hb[p++] = 1; }   // mode 0
    hb[p++] = 0; hb[p++] = 0; hb[p++] = 1; hb[p++] = 1;  // toggle 0, double width
    uint32_t v = ((m->address & 0xFFu) << 8) | (m->command & 0xFFu);
    for (int b = 15; b >= 0; b--) {
        uint32_t bit = (v >> b) & 1u;
        hb[p++] = bit ? 1 : 0;
        hb[p++] = bit ? 0 : 1;
    }
    uint32_t n = 0;
    emit(t, &n, max, 2666); emit(t, &n, max, 889);       // leader
    return merge_halves(hb, 44, 444, t, &n, max);
}
```

In the `ir_encode` switch add:

```c
    case IR_PROTO_RC5:       return enc_rc5(msg, t, max);
    case IR_PROTO_RC6:       return enc_rc6(msg, t, max);
```

Watch one subtlety: `enc_rc6`'s leader mark (2666) is followed by leader space (889), and the start bit begins with a **mark** — so `merge_halves` must not merge the leader space with a leading start-bit space. It can't: the start bit's first half is a mark (value 1), so `hb[0] = 1` and nothing is dropped. RC5 is the opposite: its first half-bit IS a space (S1's first half) and `merge_halves` correctly drops it.

- [ ] **Step 7: Run tests to verify they pass** (`powershell -File tools/test.ps1`) — 3 tests green.

- [ ] **Step 8: Commit**

```bash
git add -A && git commit -m "feat: RC5/RC5X and RC6 Manchester decode+encode"
```

---

### Task 5: Kaseikyo decode & encode

**Files:**
- Modify: `src/ir/ir_decode.c`, `src/ir/ir_encode.c`
- Create: `tests/test_ir_kaseikyo.c`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `ir_decode_kaseikyo`, `ir_encode` handling `IR_PROTO_KASEIKYO`.
- 48-bit mapping (spec §4): LSB-first frame value `v`; `address = v & 0xFFFFFF` (vendor16 + vendor-parity4 + genre4), `command = v >> 24` (remaining 24 bits). Vendor-level field validation is a future refinement — v1 just checks framing.

Protocol reference: T = 432 µs. Header 3456 (8T) / 1728 (4T); bits mark 432 + space 432(0)/1296(1), LSB-first, 48 data bits; stop mark 432. Count = 2 + 96 + 1 = 99.

- [ ] **Step 1: Write the failing test `tests/test_ir_kaseikyo.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_decode.h"
#include "ir_encode.h"

int main(void) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;

    // Panasonic vendor 0x2002 in the low 16 bits of the address field.
    ir_message_t in = {IR_PROTO_KASEIKYO, 0x2002, 0x30D, false};
    uint32_t n = ir_encode(&in, t, IR_MAX_TIMINGS);
    ASSERT_EQ(n, 99);
    ASSERT_TRUE(ir_decode_kaseikyo(t, n, &m));
    ASSERT_EQ(m.protocol, IR_PROTO_KASEIKYO);
    ASSERT_EQ(m.address, 0x2002);
    ASSERT_EQ(m.command, 0x30D);

    jitter(t, n);
    ASSERT_TRUE(ir_decode_kaseikyo(t, n, &m));
    ASSERT_EQ(m.command, 0x30D);

    // NEC must not decode as Kaseikyo (wrong header ratio + bit count).
    n = synth_nec32(0xF708FB04u, t);
    ASSERT_TRUE(!ir_decode_kaseikyo(t, n, &m));

    TEST_RETURN();
}
```

- [ ] **Step 2: Register in `tests/CMakeLists.txt`** (same pattern, name `ir_kaseikyo`).

- [ ] **Step 3: Run tests — new test fails.**

- [ ] **Step 4: Append to `src/ir/ir_decode.c`**

```c
bool ir_decode_kaseikyo(const uint32_t *t, uint32_t n, ir_message_t *out) {
    if (n < 99) return false;
    if (!ir_match_us(t[0], 3456) || !ir_match_us(t[1], 1728)) return false;
    uint64_t v;
    if (!pd_bits(t + 2, n - 2, 48, 432, 432, 1296, true, &v)) return false;
    if (!ir_match_us(t[98], 432)) return false;             // stop mark
    out->protocol = IR_PROTO_KASEIKYO;
    out->address  = (uint32_t)(v & 0xFFFFFFu);
    out->command  = (uint32_t)(v >> 24);
    out->repeat   = false;
    return true;
}
```

- [ ] **Step 5: Append to `src/ir/ir_encode.c`** and extend the switch:

```c
static uint32_t enc_kaseikyo(const ir_message_t *m, uint32_t *t, uint32_t max) {
    uint64_t v = (m->address & 0xFFFFFFu) | ((uint64_t)(m->command & 0xFFFFFFu) << 24);
    return enc_pd(t, max, 3456, 1728, 432, 432, 1296, v, 48, 432);
}
```

```c
    case IR_PROTO_KASEIKYO:  return enc_kaseikyo(msg, t, max);
```

- [ ] **Step 6: Run tests — all 4 pass.**

- [ ] **Step 7: Commit**

```bash
git add -A && git commit -m "feat: Kaseikyo 48-bit decode+encode"
```

---

### Task 6: Decode dispatcher + burst frame builder (pure logic)

**Files:**
- Modify: `src/ir/ir_decode.c` (dispatcher at end of file)
- Create: `src/ir/ir_frame.h`, `src/ir/ir_frame.c`, `tests/test_ir_dispatch.c`, `tests/test_ir_frame.c`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `bool ir_decode(const uint32_t *t, uint32_t n, ir_message_t *out)` — first match, fixed order
  - `uint32_t ir_decode_all(const uint32_t *t, uint32_t n, ir_message_t *out, uint32_t max)` — all matches (ambiguity list for the UI)
  - `ir_frame_t {uint32_t durs[IR_MAX_TIMINGS]; uint32_t count; bool overflow;}`
  - `ir_frame_builder_t` + `void ir_frame_builder_init(ir_frame_builder_t*)` + `bool ir_frame_feed(ir_frame_builder_t*, uint32_t dur_us, bool is_mark, ir_frame_t *out)` — feed one duration at a time; returns true when a completed frame is emitted into `*out`
  - Constants: `IR_NOISE_US 100u` (marks shorter than this are glitches), `IR_GAP_US 10000u` (a space this long ends a frame), `IR_SAT_US 0x40000000u` (PIO counter saturation = idle line)

- [ ] **Step 1: Write the failing test `tests/test_ir_dispatch.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_decode.h"
#include "ir_encode.h"

int main(void) {
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m, all[4];

    // Every protocol dispatches to itself through ir_decode().
    ir_message_t cases[] = {
        {IR_PROTO_NEC, 0x04, 0x08, false},
        {IR_PROTO_NECEXT, 0xBEEF, 0x1234, false},
        {IR_PROTO_SAMSUNG32, 0x07, 0x02, false},
        {IR_PROTO_SIRC, 0x01, 0x15, false},
        {IR_PROTO_SIRC15, 0x97, 0x15, false},
        {IR_PROTO_SIRC20, 0x1A37, 0x15, false},
        {IR_PROTO_RCA, 0x0A, 0x55, false},
        {IR_PROTO_RC5, 0x05, 0x35, false},
        {IR_PROTO_RC6, 0x07, 0x0D, false},
        {IR_PROTO_KASEIKYO, 0x2002, 0x30D, false},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint32_t n = ir_encode(&cases[i], t, IR_MAX_TIMINGS);
        ASSERT_TRUE(n > 0);
        ASSERT_TRUE(ir_decode(t, n, &m));
        ASSERT_EQ(m.protocol, cases[i].protocol);
        ASSERT_EQ(m.address, cases[i].address);
        ASSERT_EQ(m.command, cases[i].command);
    }

    // Garbage: no decode.
    uint32_t g[7] = {300, 300, 300, 300, 300, 300, 300};
    ASSERT_TRUE(!ir_decode(g, 7, &m));
    ASSERT_EQ(ir_decode_all(g, 7, all, 4), 0);

    // ir_decode_all returns at least the dispatcher's answer.
    uint32_t n = ir_encode(&cases[0], t, IR_MAX_TIMINGS);
    uint32_t k = ir_decode_all(t, n, all, 4);
    ASSERT_TRUE(k >= 1);
    ASSERT_EQ(all[0].protocol, IR_PROTO_NEC);

    TEST_RETURN();
}
```

- [ ] **Step 2: Write the failing test `tests/test_ir_frame.c`**

```c
#include "test_util.h"
#include "ir_synth.h"
#include "ir_frame.h"
#include "ir_decode.h"

int main(void) {
    ir_frame_builder_t fb;
    ir_frame_t f;
    uint32_t t[IR_MAX_TIMINGS];
    ir_message_t m;

    // A synthesized NEC frame fed as (mark, space) durations, terminated by a
    // long idle space, comes back out as one frame that decodes.
    uint32_t n = synth_nec32(0xF708FB04u, t);
    ir_frame_builder_init(&fb);
    bool emitted = false;
    for (uint32_t i = 0; i < n; i++)
        emitted |= ir_frame_feed(&fb, t[i], (i & 1u) == 0, &f);
    ASSERT_TRUE(!emitted);                        // no gap seen yet
    ASSERT_TRUE(ir_frame_feed(&fb, 50000, false, &f));   // idle gap ends it
    ASSERT_EQ(f.count, n);
    ASSERT_TRUE(!f.overflow);
    ASSERT_TRUE(ir_decode(f.durs, f.count, &m));
    ASSERT_EQ(m.command, 0x08);

    // Leading idle + noise glitches before the frame are discarded.
    ir_frame_builder_init(&fb);
    ASSERT_TRUE(!ir_frame_feed(&fb, 0, true, &f));       // zero-length mark
    ASSERT_TRUE(!ir_frame_feed(&fb, 2000000, false, &f)); // long idle
    ASSERT_TRUE(!ir_frame_feed(&fb, 40, true, &f));      // sub-noise glitch mark
    ASSERT_TRUE(!ir_frame_feed(&fb, 500000, false, &f)); // more idle
    for (uint32_t i = 0; i < n; i++) ir_frame_feed(&fb, t[i], (i & 1u) == 0, &f);
    ASSERT_TRUE(ir_frame_feed(&fb, IR_SAT_US, false, &f));
    ASSERT_EQ(f.count, n);

    // Two frames in one stream come out as two frames.
    ir_frame_builder_init(&fb);
    uint32_t frames = 0;
    for (int rep = 0; rep < 2; rep++) {
        for (uint32_t i = 0; i < n; i++)
            if (ir_frame_feed(&fb, t[i], (i & 1u) == 0, &f)) frames++;
        if (ir_frame_feed(&fb, 60000, false, &f)) frames++;
    }
    ASSERT_EQ(frames, 2);

    // Overflow: a stream longer than IR_MAX_TIMINGS sets the flag, keeps count capped.
    ir_frame_builder_init(&fb);
    for (uint32_t i = 0; i < IR_MAX_TIMINGS + 40; i++)
        ir_frame_feed(&fb, 500, (i & 1u) == 0, &f);
    ASSERT_TRUE(ir_frame_feed(&fb, 60000, false, &f));
    ASSERT_TRUE(f.overflow);
    ASSERT_EQ(f.count, IR_MAX_TIMINGS);

    TEST_RETURN();
}
```

- [ ] **Step 3: Register both tests in `tests/CMakeLists.txt`** — `test_ir_dispatch` links the usual trio; `test_ir_frame` links `${SRC}/ir/ir_frame.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c`.

- [ ] **Step 4: Run tests — both new tests fail.**

- [ ] **Step 5: Append the dispatcher to `src/ir/ir_decode.c`**

```c
// Fixed order: most-constrained first. NECext is the catch-all for any
// NEC-timed 32-bit frame, so NEC (which contains it) runs first.
static bool (*const k_decoders[])(const uint32_t *, uint32_t, ir_message_t *) = {
    ir_decode_nec, ir_decode_samsung32, ir_decode_kaseikyo,
    ir_decode_rc6, ir_decode_rc5, ir_decode_sirc, ir_decode_rca,
};
#define K_NUM_DECODERS (sizeof k_decoders / sizeof k_decoders[0])

bool ir_decode(const uint32_t *t, uint32_t n, ir_message_t *out) {
    for (unsigned i = 0; i < K_NUM_DECODERS; i++)
        if (k_decoders[i](t, n, out)) return true;
    return false;
}

uint32_t ir_decode_all(const uint32_t *t, uint32_t n, ir_message_t *out, uint32_t max) {
    uint32_t k = 0;
    for (unsigned i = 0; i < K_NUM_DECODERS && k < max; i++)
        if (k_decoders[i](t, n, &out[k])) k++;
    return k;
}
```

- [ ] **Step 6: Write `src/ir/ir_frame.h` + `.c`**

```c
// src/ir/ir_frame.h — split a raw mark/space duration stream into IR frames.
// Pure logic (no Pico SDK): the capture driver feeds durations one at a time;
// a space >= IR_GAP_US (or PIO counter saturation) terminates the frame.
#ifndef IR_FRAME_H
#define IR_FRAME_H
#include "ir_types.h"

#define IR_NOISE_US 100u          // marks shorter than this are glitches
#define IR_GAP_US   10000u        // a space this long ends a frame
#define IR_SAT_US   0x40000000u   // capture counter saturation = idle line

typedef struct {
    uint32_t durs[IR_MAX_TIMINGS];
    uint32_t count;
    bool overflow;                // frame was longer than IR_MAX_TIMINGS
} ir_frame_t;

typedef struct {
    ir_frame_t cur;
    bool in_frame;
} ir_frame_builder_t;

void ir_frame_builder_init(ir_frame_builder_t *fb);
// Feed one duration. is_mark = the line was active (TSOP low) for dur_us.
// Returns true when a completed frame was copied into *out.
bool ir_frame_feed(ir_frame_builder_t *fb, uint32_t dur_us, bool is_mark,
                   ir_frame_t *out);
#endif
```

```c
// src/ir/ir_frame.c
#include "ir_frame.h"

void ir_frame_builder_init(ir_frame_builder_t *fb) {
    fb->cur.count = 0;
    fb->cur.overflow = false;
    fb->in_frame = false;
}

static void push(ir_frame_builder_t *fb, uint32_t dur) {
    if (fb->cur.count < IR_MAX_TIMINGS) fb->cur.durs[fb->cur.count++] = dur;
    else fb->cur.overflow = true;
}

bool ir_frame_feed(ir_frame_builder_t *fb, uint32_t dur_us, bool is_mark,
                   ir_frame_t *out) {
    if (!fb->in_frame) {
        // Waiting for a frame to start: a plausible mark opens it.
        if (is_mark && dur_us >= IR_NOISE_US && dur_us < IR_SAT_US) {
            fb->cur.count = 0;
            fb->cur.overflow = false;
            push(fb, dur_us);
            fb->in_frame = true;
        }
        return false;
    }
    if (is_mark) {
        push(fb, dur_us);
        return false;
    }
    // Space: gap or saturation terminates the frame (trailing space dropped).
    if (dur_us >= IR_GAP_US || dur_us >= IR_SAT_US) {
        fb->in_frame = false;
        if (fb->cur.count < 3) return false;      // too short to be a signal
        *out = fb->cur;
        return true;
    }
    push(fb, dur_us);
    return false;
}
```

- [ ] **Step 7: Run tests — all 6 pass.**

- [ ] **Step 8: Commit**

```bash
git add -A && git commit -m "feat: decode dispatcher + burst frame builder"
```

---

### Task 7: IR capture driver (PIO+DMA on GPIO24) + live decode over RTT

**Files:**
- Create: `src/ir/ir_capture.pio`, `src/ir/ir_capture.h`, `src/ir/ir_capture.c`
- Modify: `CMakeLists.txt` (add ir sources + PIO header), `src/main.c` (live-decode loop)

**Interfaces:**
- Consumes: `PIN_IR_RX` (board.h), `ir_frame_*` (Task 6), `ir_decode_all` (Task 6), `DIAG`.
- Produces: `void ir_capture_init(void)`, `void ir_capture_start(void)`, `void ir_capture_stop(void)`, `bool ir_capture_poll(ir_frame_t *out)` — Task 9 and Plan 3's Learn screen sit on these four calls.

This driver is `wilibsp/bsp/radio/gdo_capture.{c,pio}` adapted for IR: same
edge-timer PIO program, same endless-DMA ring, polled, no IRQs. Differences:
pin is GPIO24 (below 32, so **no** `pio_set_gpio_base` / `PICO_PIO_USE_GPIO_BASE`
needed), and the drain feeds the Task 6 frame builder with **TSOP polarity**
(idle high → low durations are marks). The PIO program always starts by timing
the LOW phase, so drained words alternate low, high, low, high…

- [ ] **Step 1: Write `src/ir/ir_capture.pio`** — copy `wilibsp/bsp/radio/gdo_capture.pio` verbatim, then rename the program and init function (`gdo_capture` → `ir_capture` on the `.program` line and in the `% c-sdk` block; the instructions and the clkdiv-125 comment stay — 250 MHz / 125 / 2-cycle loop = ~1 µs ticks, exactly what we want).

- [ ] **Step 2: Write `src/ir/ir_capture.h`**

```c
// src/ir/ir_capture.h — IR receiver edge capture (PIO2 + endless DMA ring).
// TSOP-style demodulated input on PIN_IR_RX: idle HIGH, mark = LOW.
// Free-running once started; poll from the main loop, no interrupts.
#ifndef IR_CAPTURE_H
#define IR_CAPTURE_H
#include "ir_frame.h"

void ir_capture_init(void);            // claim PIO SM + DMA (call once)
void ir_capture_start(void);           // arm PIO + DMA ring
void ir_capture_stop(void);            // halt (e.g. while transmitting)
// Drain new edge durations into the frame builder. Returns true when a
// complete frame (burst ended by a >=IR_GAP_US gap) is ready in *out.
bool ir_capture_poll(ir_frame_t *out);
#endif
```

- [ ] **Step 3: Write `src/ir/ir_capture.c`**

```c
// src/ir/ir_capture.c — gdo_capture (subghz/wilibsp) adapted for the IR pin.
#include "ir/ir_capture.h"
#include "platform/board.h"
#include "platform/diag.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "ir_capture.pio.h"

#define IR_RING_LEN 4096u
_Static_assert((1u << 14) == IR_RING_LEN * sizeof(uint32_t),
    "DMA ring size_bits (14) must match IR_RING_LEN*sizeof(uint32_t)");
static uint32_t s_ring[IR_RING_LEN] __attribute__((aligned(IR_RING_LEN * sizeof(uint32_t))));
static PIO  s_pio = pio2;              // pio2 = IR (pio0 audio, pio1 LEDs)
static uint s_sm, s_offset;
static int  s_dma = -1;
static uint32_t s_tail;
static bool s_next_is_low;             // PIO pushes low-duration first
static ir_frame_builder_t s_fb;

void ir_capture_init(void) {
    s_offset = pio_add_program(s_pio, &ir_capture_program);
    s_sm = pio_claim_unused_sm(s_pio, true);
    ir_capture_program_init(s_pio, s_sm, s_offset, PIN_IR_RX);

    s_dma = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(s_dma);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(s_pio, s_sm, false));
    channel_config_set_ring(&c, true, 14);   // wrap every 16384 B = 4096 words
    dma_channel_configure(s_dma, &c, s_ring, &s_pio->rxf[s_sm], 0xFFFFFFFFu, false);
    DIAG("ir_capture: init pio2 sm=%u dma=%d pin=%d\n", (unsigned)s_sm, s_dma, PIN_IR_RX);
}

void ir_capture_start(void) {
    s_tail = 0;
    s_next_is_low = true;
    ir_frame_builder_init(&s_fb);
    pio_sm_clear_fifos(s_pio, s_sm);
    pio_sm_restart(s_pio, s_sm);
    dma_channel_set_write_addr(s_dma, s_ring, false);
    // 0xFFFFFFFF trans_count = RP2350 ENDLESS mode; progress comes from
    // write_addr (transfer_count does not decrement in this mode).
    dma_channel_set_trans_count(s_dma, 0xFFFFFFFFu, false);
    dma_channel_start(s_dma);
    pio_sm_set_enabled(s_pio, s_sm, true);
}

void ir_capture_stop(void) {
    pio_sm_set_enabled(s_pio, s_sm, false);
    dma_channel_abort(s_dma);
}

static uint32_t dma_head(void) {
    uint32_t off = dma_channel_hw_addr(s_dma)->write_addr - (uint32_t)(uintptr_t)s_ring;
    return (off / sizeof(uint32_t)) & (IR_RING_LEN - 1u);
}

bool ir_capture_poll(ir_frame_t *out) {
    uint32_t head = dma_head();
    bool drained = false;
    while (s_tail != head) {
        drained = true;
        uint32_t dur = s_ring[s_tail];
        s_tail = (s_tail + 1u) & (IR_RING_LEN - 1u);
        // TSOP: low = mark. The PIO alternates low/high starting low.
        bool is_mark = s_next_is_low;
        s_next_is_low = !s_next_is_low;
        if (ir_frame_feed(&s_fb, dur, is_mark, out)) {
            s_last_edge_us = time_us_64();
            return true;
        }
    }
    if (drained) {
        s_last_edge_us = time_us_64();
        return false;
    }
    // No new edges. The PIO only pushes a duration when a level ENDS, so after
    // a frame's final mark the terminating space word never arrives until the
    // NEXT transmission starts. Force-close an open frame after 15 ms of idle.
    if (s_fb.in_frame && time_us_64() - s_last_edge_us > 15000u) {
        s_last_edge_us = time_us_64();
        return ir_frame_feed(&s_fb, IR_GAP_US, false, out);
    }
    return false;
}
```

Add the state and include this needs: `#include "hardware/timer.h"` at the top, `static uint64_t s_last_edge_us;` next to `s_fb`, and `s_last_edge_us = time_us_64();` inside `ir_capture_start()`.

One wrinkle the force-close leaves behind: the ring will eventually deliver the real (huge or saturated) space duration when the next mark arrives. The frame builder is `!in_frame` by then, and a space never opens a frame, so the stale word is ignored — no correction needed. The `s_next_is_low` parity is derived from word order, not wall time, so it stays correct too.

- [ ] **Step 4: Wire into `CMakeLists.txt`** — add to the `add_executable(wiliir ...)` list:

```cmake
    src/ir/ir_protocols.c
    src/ir/ir_decode.c
    src/ir/ir_encode.c
    src/ir/ir_frame.c
    src/ir/ir_capture.c
```

and after the ws2812 line:

```cmake
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/ir/ir_capture.pio)
```

Also extend the include path: the pure-logic ir files include each other unqualified (`"ir_frame.h"`) so they compile identically on host and target — the firmware needs `src/ir` on the path too:

```cmake
target_include_directories(wiliir PRIVATE src src/ir third_party/segger_rtt)
```

- [ ] **Step 5: Add the live-decode loop to `src/main.c`** — includes and loop body:

```c
#include "ir/ir_capture.h"
#include "ir/ir_decode.h"
```

After `lvgl_port_init()` / label setup, before the loop:

```c
    ir_capture_init();
    ir_capture_start();
    DIAG("wiliir: live IR decode running\n");
```

Replace the `while (true)` body:

```c
    ir_frame_t frame;
    ir_message_t all[4];
    while (true) {
        lvgl_port_run();
        if (ir_capture_poll(&frame)) {
            uint32_t k = ir_decode_all(frame.durs, frame.count, all, 4);
            DIAG("ir: frame %lu edges%s", (unsigned long)frame.count,
                 frame.overflow ? " (overflow)" : "");
            for (uint32_t i = 0; i < k; i++)
                DIAG(" | %s A:0x%lX C:0x%lX%s", ir_protocol_name(all[i].protocol),
                     (unsigned long)all[i].address, (unsigned long)all[i].command,
                     all[i].repeat ? " rpt" : "");
            if (!k) DIAG(" | RAW first=%lu,%lu,%lu",
                         (unsigned long)frame.durs[0], (unsigned long)frame.durs[1],
                         (unsigned long)frame.durs[2]);
            DIAG("\n");
        }
        sleep_ms(2);
    }
```

(Also add `#include "ir/ir_types.h"` if the compiler asks; `ir_decode.h` pulls it in.)

- [ ] **Step 6: Build + host tests**

Run: `powershell -File tools/build.ps1` → `Build OK`; `powershell -File tools/test.ps1` → all green (no regressions).

- [ ] **Step 7: (hardware) Point a real remote at the board**

Flash + RTT (`tools/flash.ps1`, `tools/rtt.ps1`), press buttons on any TV remote.
Expected: `ir: frame 67 edges | NEC A:0x… C:0x…` lines (or RAW lines for exotic remotes). **This is the moment the TSOP assumption (idle high / mark low, ~1 µs tick sanity) gets verified — spec §11.** If frames arrive inverted (decodes never match but edge counts look right), the receiver is active-high: flip the `is_mark` sense in `ir_capture_poll` and record the finding in `docs/`.

Also: capture one real NEC remote's frame durations from the RTT log into `tests/ir_synth.h` as a constant array + a golden decode assertion in `test_ir_nec.c` (real-fixture upgrade, spec §9).

- [ ] **Step 8: Commit**

```bash
git add -A && git commit -m "feat: IR PIO+DMA capture on GPIO24 with live RTT decode"
```

---

### Task 8: IR transmit — pack logic + PIO carrier modulator

**Files:**
- Create: `src/ir/ir_tx_pack.h`, `src/ir/ir_tx_pack.c`, `src/ir/ir_tx.pio`, `src/ir/ir_tx.h`, `src/ir/ir_tx.c`, `tests/test_ir_tx_pack.c`
- Modify: `tests/CMakeLists.txt`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `PIN_IR_TX`, timing arrays from `ir_encode`/`ir_frame_t`.
- Produces:
  - `uint32_t ir_tx_pack(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz, uint32_t *words, uint32_t max)` (pure) — FIFO word = `(is_mark << 31) | (carrier_periods - 1)`
  - `void ir_tx_init(uint32_t carrier_hz)`, `void ir_tx_set_carrier(uint32_t hz)`, `bool ir_tx_send(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz)`, `bool ir_tx_busy(void)`, `void ir_tx_stop(void)`
- Design: the PIO SM runs at **12 ticks per carrier period** (`clkdiv = clk_sys / (12 * carrier_hz)`), so carrier frequency is set purely by clock divider — 36/38/40/56 kHz all reachable. Marks are 4 ticks high / 8 low per period (**33% duty**, typical for IR LED drive current). A FIFO underrun stalls on `out` with the pin low — safe idle. Assumes the TX LED driver is active-high; if the LED is stuck on at boot on real hardware, invert with `gpio_set_outover(PIN_IR_TX, GPIO_OVERRIDE_INVERT)` after `ir_tx_init` and record it in `docs/`.

- [ ] **Step 1: Write the failing test `tests/test_ir_tx_pack.c`**

```c
#include "test_util.h"
#include "ir_tx_pack.h"

int main(void) {
    uint32_t w[16];

    // 1000us mark + 500us space at 38 kHz: 38 periods and 19 periods.
    uint32_t durs[2] = {1000, 500};
    ASSERT_EQ(ir_tx_pack(durs, 2, 38000, w, 16), 2);
    ASSERT_EQ(w[0], (1u << 31) | (38u - 1u));   // even index = mark
    ASSERT_EQ(w[1], (19u - 1u));                // odd index = space

    // Sub-period duration clamps to 1 carrier period, never 0.
    uint32_t tiny[1] = {3};
    ASSERT_EQ(ir_tx_pack(tiny, 1, 38000, w, 16), 1);
    ASSERT_EQ(w[0], (1u << 31) | 0u);

    // Rounding: 563us at 38kHz = 21.394 periods -> 21.
    uint32_t nec_mark[1] = {563};
    ASSERT_EQ(ir_tx_pack(nec_mark, 1, 38000, w, 16), 1);
    ASSERT_EQ(w[0], (1u << 31) | (21u - 1u));

    // Overflow of the output buffer and empty input both return 0.
    uint32_t four[4] = {100, 100, 100, 100};
    ASSERT_EQ(ir_tx_pack(four, 4, 38000, w, 2), 0);
    ASSERT_EQ(ir_tx_pack(four, 0, 38000, w, 16), 0);

    TEST_RETURN();
}
```

Register in `tests/CMakeLists.txt`:

```cmake
add_executable(test_ir_tx_pack test_ir_tx_pack.c ${SRC}/ir/ir_tx_pack.c)
target_include_directories(test_ir_tx_pack PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_tx_pack COMMAND test_ir_tx_pack)
```

- [ ] **Step 2: Run tests — new test fails.**

- [ ] **Step 3: Write `src/ir/ir_tx_pack.h` + `.c`** (pure logic):

```c
// src/ir/ir_tx_pack.h — us durations -> IR TX PIO FIFO words (pure logic).
// Word: bit31 = 1 mark / 0 space; bits[30:0] = carrier periods - 1.
#ifndef IR_TX_PACK_H
#define IR_TX_PACK_H
#include <stdint.h>
// Returns the word count (== n), or 0 on empty input / n > max.
uint32_t ir_tx_pack(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz,
                    uint32_t *words, uint32_t max);
#endif
```

```c
// src/ir/ir_tx_pack.c
#include "ir_tx_pack.h"

uint32_t ir_tx_pack(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz,
                    uint32_t *words, uint32_t max) {
    if (!n || n > max) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t p = ((uint64_t)durs_us[i] * carrier_hz + 500000u) / 1000000u;
        if (p == 0) p = 1;
        if (p > 0x7FFFFFFFu) return 0;
        uint32_t mark = (i & 1u) ? 0u : 1u;   // even index = mark
        words[i] = (mark << 31) | (uint32_t)(p - 1u);
    }
    return n;
}
```

- [ ] **Step 4: Run tests — all pass** (`powershell -File tools/test.ps1`).

- [ ] **Step 5: Write `src/ir/ir_tx.pio`**

```
; src/ir/ir_tx.pio — carrier-gated mark/space player.
; One FIFO word per segment: bits[30:0] = carrier periods - 1, bit[31] = mark.
; SM runs at 12 ticks per carrier period (clkdiv = clk_sys / (12 * carrier_hz)).
; Marks: 4 ticks high / 8 low per period (33% duty). Spaces: 12 ticks low.
; FIFO underrun stalls on `out` with the pin low — safe idle between frames.
.program ir_tx
.wrap_target
next_word:
    out x, 31              ; carrier periods - 1
    out y, 1               ; mark flag
    jmp !y space_loop
mark_loop:
    set pins, 1 [3]        ; 4 ticks high
    set pins, 0 [6]        ; 7 ticks low
    jmp x-- mark_loop      ; 1 tick  -> 12 ticks per carrier period
    jmp next_word
space_loop:
    set pins, 0 [10]       ; 11 ticks low
    jmp x-- space_loop     ; 1 tick  -> 12 ticks per period
.wrap

% c-sdk {
static inline void ir_tx_program_init(PIO pio, uint sm, uint offset, uint pin) {
    pio_sm_config c = ir_tx_program_get_default_config(offset);
    sm_config_set_set_pins(&c, pin, 1);
    sm_config_set_out_shift(&c, true, true, 32);   // shift right + autopull:
    // out x,31 takes bits[30:0], out y,1 takes bit[31] — matches ir_tx_pack.
    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);
    pio_sm_init(pio, sm, offset, &c);
}
%}
```

(9 instructions; ir_capture uses 10 — both fit pio2's 32-slot program memory. The ~3-tick `out/out/jmp` overhead per word is < 0.3 carrier period of jitter, well inside decoder tolerance.)

- [ ] **Step 6: Write `src/ir/ir_tx.h` + `.c`**

```c
// src/ir/ir_tx.h — IR transmitter (PIO2 carrier modulator + one-shot DMA).
// Plays mark/space us timing arrays on PIN_IR_TX at a selectable carrier.
#ifndef IR_TX_H
#define IR_TX_H
#include <stdint.h>
#include <stdbool.h>

void ir_tx_init(uint32_t carrier_hz);       // claim SM + DMA (call once)
void ir_tx_set_carrier(uint32_t hz);        // 36000/38000/40000/56000 typical
// Starts an async send (packs into an internal buffer, one-shot DMA).
// False if a send is in flight, n == 0, or n > 512.
bool ir_tx_send(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz);
// True while DMA or the PIO FIFO still holds words. NOTE: goes false while
// the final word is still playing — allow a frame-length settle before
// re-arming capture (the loopback test waits for the RX gap instead).
bool ir_tx_busy(void);
void ir_tx_stop(void);                      // abort + force pin low
#endif
```

```c
// src/ir/ir_tx.c
#include "ir/ir_tx.h"
#include "ir/ir_tx_pack.h"
#include "platform/board.h"
#include "platform/diag.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "ir_tx.pio.h"

#define IR_TX_MAX_WORDS 512u
static PIO  s_pio = pio2;                   // shares pio2 with ir_capture
static uint s_sm, s_offset;
static int  s_dma = -1;
static uint32_t s_words[IR_TX_MAX_WORDS];

void ir_tx_init(uint32_t carrier_hz) {
    s_offset = pio_add_program(s_pio, &ir_tx_program);
    s_sm = pio_claim_unused_sm(s_pio, true);
    ir_tx_program_init(s_pio, s_sm, s_offset, PIN_IR_TX);
    ir_tx_set_carrier(carrier_hz);
    s_dma = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(s_dma);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, pio_get_dreq(s_pio, s_sm, true));
    dma_channel_configure(s_dma, &c, &s_pio->txf[s_sm], s_words, 0, false);
    pio_sm_set_enabled(s_pio, s_sm, true);  // idles stalled on `out`, pin low
    DIAG("ir_tx: init pio2 sm=%u dma=%d pin=%d\n", (unsigned)s_sm, s_dma, PIN_IR_TX);
}

void ir_tx_set_carrier(uint32_t carrier_hz) {
    float div = (float)clock_get_hz(clk_sys) / (12.0f * (float)carrier_hz);
    pio_sm_set_clkdiv(s_pio, s_sm, div);
}

bool ir_tx_busy(void) {
    return dma_channel_is_busy(s_dma) || !pio_sm_is_tx_fifo_empty(s_pio, s_sm);
}

bool ir_tx_send(const uint32_t *durs_us, uint32_t n, uint32_t carrier_hz) {
    if (ir_tx_busy()) return false;
    uint32_t nw = ir_tx_pack(durs_us, n, carrier_hz, s_words, IR_TX_MAX_WORDS);
    if (!nw) return false;
    ir_tx_set_carrier(carrier_hz);
    dma_channel_set_read_addr(s_dma, s_words, false);
    dma_channel_set_trans_count(s_dma, nw, true);   // trigger
    return true;
}

void ir_tx_stop(void) {
    dma_channel_abort(s_dma);
    pio_sm_clear_fifos(s_pio, s_sm);
    pio_sm_exec(s_pio, s_sm, pio_encode_set(pio_pins, 0));
}
```

- [ ] **Step 7: Wire into `CMakeLists.txt`** — add `src/ir/ir_tx_pack.c` and `src/ir/ir_tx.c` to the executable, plus:

```cmake
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/ir/ir_tx.pio)
```

- [ ] **Step 8: Build + host tests** — `tools/build.ps1` → `Build OK`; `tools/test.ps1` → all green.

- [ ] **Step 9: Commit**

```bash
git add -A && git commit -m "feat: IR TX — PIO carrier modulator with one-shot DMA + pack logic"
```

---

### Task 9: On-hardware loopback self-test (the milestone gate)

**Files:**
- Modify: `src/main.c` (add `ir_selftest()`, called once at boot)

**Interfaces:**
- Consumes: everything — `ir_encode`, `ir_tx_send`, `ir_capture_poll`, `ir_decode`.
- Produces: PASS/FAIL evidence over RTT that the whole engine round-trips on real hardware. **This task requires the physical board.** The TSOP on GPIO24 sees the TX LED on GPIO20 directly (same board), so no extra equipment is needed.

- [ ] **Step 1: Add the self-test to `src/main.c`** (before `main`, plus includes for `ir/ir_tx.h` and `ir/ir_encode.h`):

```c
// One encode -> TX -> capture -> decode round-trip per protocol, at boot.
// The on-board TSOP sees the on-board TX LED; a saturating receiver this
// close may stretch marks — decoder tolerance (30%+60us) absorbs it.
#define IR_SELFTEST 1
#if IR_SELFTEST
static void ir_selftest(void) {
    static const ir_message_t cases[] = {
        {IR_PROTO_NEC,       0x04,   0x08,  false},
        {IR_PROTO_NECEXT,    0xBEEF, 0x1234, false},
        {IR_PROTO_SAMSUNG32, 0x07,   0x02,  false},
        {IR_PROTO_SIRC,      0x01,   0x15,  false},
        {IR_PROTO_SIRC15,    0x97,   0x15,  false},
        {IR_PROTO_SIRC20,    0x1A37, 0x15,  false},
        {IR_PROTO_RCA,       0x0A,   0x55,  false},
        {IR_PROTO_RC5,       0x05,   0x35,  false},
        {IR_PROTO_RC6,       0x07,   0x0D,  false},
        {IR_PROTO_KASEIKYO,  0x2002, 0x30D, false},
    };
    uint32_t durs[IR_MAX_TIMINGS];
    ir_frame_t frame;
    ir_message_t got;
    unsigned pass = 0, total = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        total++;
        uint32_t n = ir_encode(&cases[i], durs, IR_MAX_TIMINGS);
        if (!n) { DIAG("selftest %s: ENCODE FAIL\n", ir_protocol_name(cases[i].protocol)); continue; }
        ir_capture_start();                       // fresh builder per case
        sleep_ms(5);
        ir_tx_send(durs, n, 38000);
        // Wait for the captured frame (frame gap fires ~IR_GAP_US after TX ends).
        bool got_frame = false;
        absolute_time_t deadline = make_timeout_time_ms(500);
        while (!time_reached(deadline)) {
            if (ir_capture_poll(&frame)) { got_frame = true; break; }
            sleep_ms(1);
        }
        ir_capture_stop();
        if (!got_frame) { DIAG("selftest %s: NO FRAME\n", ir_protocol_name(cases[i].protocol)); continue; }
        if (!ir_decode(frame.durs, frame.count, &got)) {
            DIAG("selftest %s: NO DECODE (%lu edges, first %lu,%lu,%lu)\n",
                 ir_protocol_name(cases[i].protocol), (unsigned long)frame.count,
                 (unsigned long)frame.durs[0], (unsigned long)frame.durs[1],
                 (unsigned long)frame.durs[2]);
            continue;
        }
        bool ok = got.protocol == cases[i].protocol &&
                  got.address == cases[i].address &&
                  got.command == cases[i].command;
        DIAG("selftest %s: %s (got %s A:0x%lX C:0x%lX)\n",
             ir_protocol_name(cases[i].protocol), ok ? "PASS" : "FAIL",
             ir_protocol_name(got.protocol),
             (unsigned long)got.address, (unsigned long)got.command);
        if (ok) pass++;
    }
    DIAG("selftest: %u/%u protocols round-tripped\n", pass, total);
}
#endif
```

In `main`, after `ir_capture_init()` add `ir_tx_init(38000);`, then:

```c
#if IR_SELFTEST
    ir_selftest();
#endif
    ir_capture_start();
```

(The existing `ir_capture_start()` before the loop moves here, after the self-test.)

- [ ] **Step 2: Build** — `tools/build.ps1` → `Build OK`.

- [ ] **Step 3: Flash + run on hardware**

Run: `powershell -File tools/flash.ps1` then `powershell -File tools/rtt.ps1`
Expected: ten `selftest <proto>: PASS` lines and `selftest: 10/10 protocols round-tripped`.

Triage guide if not 10/10:
- **NO FRAME everywhere** → TX polarity (see Task 8 `gpio_set_outover` note) or TSOP polarity (Task 7 Step 7 note); check the LED with a phone camera (IR shows as purple glow).
- **NO DECODE with plausible edge counts** → receiver is stretching/shrinking marks at point-blank range (AGC saturation). Log the durations, compare to nominal, consider a one-sided mark-bias correction in `ir_capture_poll` (subtract a fixed stretch from marks, add to spaces) — make it a named constant with a comment citing the measured values.
- **Only Manchester protocols fail** → half-bit tolerance too tight for the stretch; same bias fix.

Record whatever hardware truth is learned in `docs/hardware-notes.md` (create it): receiver part behavior, polarity, measured stretch, TX drive polarity. Plans 2–3 build on these facts.

- [ ] **Step 4: Capture real-remote fixtures** — with the live-decode loop still running, press 2–3 buttons on any real remotes available (TV, soundbar, AC). Copy one full RAW duration line per remote from RTT into `tests/ir_synth.h` as `static const uint32_t fixture_<name>[]` arrays and add golden decode assertions to the matching protocol test. Re-run `tools/test.ps1` — green.

- [ ] **Step 5: Commit**

```bash
git add -A && git commit -m "feat: on-hardware IR loopback self-test + real-remote fixtures"
```

---

### Task 10: Docs + harvest notes

**Files:**
- Create: `README.md`, `docs/harvest.md`, `CLAUDE.md`
- Modify: `docs/hardware-notes.md` (finalize Task 9 findings)

**Interfaces:** none — documentation only, but it is the deliverable the wilibsp side goal depends on.

- [ ] **Step 1: Write `README.md`** covering: what WiliIR is (one paragraph, spec §1 feature list with Plans 2–3 marked "planned"), the hardware table (copy the spec §3 table), build/flash/test commands (the four `tools/*.ps1` invocations with expected outputs), the live-decode + self-test behavior on boot, and a Responsible-use note mirroring subghz's (transmit only at devices you own).

- [ ] **Step 2: Write `docs/harvest.md`** — the BSP extraction contract (spec §5 side goal):

Map each module to its future wilibsp home and state its dependency surface:

| WiliIR file | wilibsp target | Depends on |
|---|---|---|
| `src/ir/ir_types.h`, `ir_protocols.*`, `ir_decode.*`, `ir_encode.*`, `ir_frame.*`, `ir_tx_pack.*` | `bsp/ir/` (pure logic + host tests come along) | nothing (C11 stdlib) |
| `src/ir/ir_capture.{c,h,pio}` | `bsp/ir/` | `platform/board.h` (PIN_IR_RX), `platform/diag.h`, pio2 + 1 DMA ch |
| `src/ir/ir_tx.{c,h,pio}` | `bsp/ir/` | `platform/board.h` (PIN_IR_TX), `platform/diag.h`, pio2 + 1 DMA ch |

Also record: the `PIN_IR_TX`/`PIN_IR_RX` defines to add to wilibsp's `board.h`, the pio2/no-IRQ policy, the tests to carry into `wilibsp/tests/`, and a 10-line usage snippet (init → start → poll → decode; encode → send) for the catalog row. Note the demo app for the harvest would be Task 7's live-decode loop.

- [ ] **Step 3: Write `CLAUDE.md`** — thin pointer: repo purpose (one line), "read `docs/superpowers/specs/2026-07-05-wiliir-ir-toolset-design.md` for the design, `docs/harvest.md` for the BSP contract", command table (build/flash/rtt/test), and the three hardware invariants (pio2 = IR, polled/no-IRQ, RTT-only diagnostics).

- [ ] **Step 4: Commit**

```bash
git add -A && git commit -m "docs: README, BSP harvest contract, agent orientation"
```

---

## Plan 1 exit criteria

- `tools/test.ps1`: 7 host test binaries, 100% pass, including at least one real-remote golden fixture.
- `tools/build.ps1`: clean build of `wiliir.uf2`.
- On hardware: boot self-test prints `selftest: 10/10 protocols round-tripped`; pressing real remote buttons prints live decodes.
- `docs/hardware-notes.md` records the verified receiver/transmitter behavior (spec §11 unknowns retired).
- Plans 2 (USB thumb drive + Flipper `.ir` database) and 3 (LVGL screens + universal remote) get written next, informed by these findings.
