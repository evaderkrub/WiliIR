// src/platform/psram_layout.h — named PSRAM regions (APS6404L, 8 MB @ PSRAM_BASE).
// Single source of truth for who owns what in PSRAM. Byte offsets from
// PSRAM_BASE. Everything here is CPU-accessed only (FatFs parsing/formatting,
// trace rendering) — nothing DMA-fed lives in PSRAM.
#ifndef PSRAM_LAYOUT_H
#define PSRAM_LAYOUT_H
#include "platform/psram.h"

// 128 KB reserved: Learn's 460x80x2 trace framebuffer. The boot
// psram_selftest(64*1024) scribbles the first 64 KB before the UI exists.
#define PSRAM_LEARN_TRACE_OFF 0u

// 16 KB reserved: screen_browser's directory-listing scratch (db_listing_t
// is ~13 KB).
#define PSRAM_DB_LISTING_OFF (128u * 1024u)

// 8 KB: db_index's .ir parser line buffer.
#define PSRAM_DB_LINE_OFF (PSRAM_DB_LISTING_OFF + 16u * 1024u)

// 8 KB: ir_file_write's entry-format buffer.
#define PSRAM_IRW_BUF_OFF (PSRAM_DB_LINE_OFF + 8u * 1024u)

#endif
