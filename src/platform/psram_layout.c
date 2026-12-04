#include "platform/psram_layout.h"

extern char __psram_end__;

bool psram_layout_available(void)
{
    return (uintptr_t)&__psram_end__ <= WILIIR_PSRAM_WORK_BASE;
}
