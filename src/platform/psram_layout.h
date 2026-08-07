// Named CPU-only PSRAM work regions for WiliIR.
#ifndef PSRAM_LAYOUT_H
#define PSRAM_LAYOUT_H

#include "platform/psram.h"
#include <stdbool.h>
#include <stdint.h>

// The linker places a PSRAM executable upward from PSRAM_BASE. Reserve this
// app's fixed work buffers at the opposite end of the 8 MiB PSRAM window.
#define PSRAM_LEARN_TRACE_OFF 0u
#define PSRAM_DB_LISTING_OFF  (128u * 1024u)
#define PSRAM_DB_LINE_OFF     (PSRAM_DB_LISTING_OFF + 16u * 1024u)
#define PSRAM_IRW_BUF_OFF     (PSRAM_DB_LINE_OFF + 8u * 1024u)
#define WILIIR_PSRAM_BYTES      (8u * 1024u * 1024u)
#define WILIIR_PSRAM_WORK_BYTES (160u * 1024u)
#define WILIIR_PSRAM_WORK_BASE \
    ((uintptr_t)PSRAM_BASE + WILIIR_PSRAM_BYTES - WILIIR_PSRAM_WORK_BYTES)

// False when linker-owned PSRAM has reached the fixed work region.
bool psram_layout_available(void);

#endif
