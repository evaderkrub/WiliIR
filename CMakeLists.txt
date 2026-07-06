cmake_minimum_required(VERSION 3.13)

# FreeWili2 board header (PICO_RP2350A=0 -> RP2350B / 48 GPIO, 16MB flash).
# Do NOT pass -DPICO_BOARD on the command line — that overrides this.
set(PICO_BOARD freewili2 CACHE STRING "Board type")
list(APPEND PICO_BOARD_HEADER_DIRS "${CMAKE_CURRENT_LIST_DIR}/src/boards")

# Size (-Os), not speed (-O3): copy_to_ram puts .text/.rodata in RAM too, and
# Task 7's LVGL nav/browser UI (lists, buttons, montserrat_20) is tight against
# the RP2350's 512 KB SRAM. Re-measure this if RAM headroom changes.
set(CMAKE_C_FLAGS_RELEASE   "-Os -DNDEBUG" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG" CACHE STRING "" FORCE)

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
    src/ui/nav.c
    src/ui/ui_common.c
    src/ui/screen_home.c
    src/ui/screen_browser.c
    src/ui/screen_learn.c
    src/ui/screen_remote.c
    src/ui/screen_settings.c
    src/ui/ir_trace.c
    src/ui/name_input.c
    src/ui/remote_picker.c
    src/ir/ir_protocols.c
    src/ir/ir_decode.c
    src/ir/ir_encode.c
    src/ir/ir_frame.c
    src/ir/ir_capture.c
    src/ir/ir_tx_pack.c
    src/ir/ir_tx.c
    src/db/ir_file.c
    src/db/db_sort.c
    src/db/db_index.c
    src/db/ir_resolve.c
    src/db/ir_file_write.c
    src/app/settings.c
    src/app/ir_sender.c
    src/app/settings_store.c
    src/app/led_flash.c
    src/app/assign.c
    src/remote/remote_model.c
    src/remote/remote_store.c
    src/usb/usb_core.c
    src/usb/usb_hcd.c
    src/usb/usb_hub.c
    src/usb/usb_msc.c
    src/usb/usb_parse.c
    src/usb/msc_disk.c
    src/usb/usb_store.c
    third_party/fatfs/ff.c
    third_party/fatfs/ffunicode.c
    third_party/segger_rtt/SEGGER_RTT.c
    third_party/segger_rtt/SEGGER_RTT_printf.c
)
target_include_directories(wiliir PRIVATE src src/ir src/db src/usb third_party/fatfs third_party/segger_rtt)
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/leds/ws2812.pio)
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/ir/ir_capture.pio)
pico_generate_pio_header(wiliir ${CMAKE_CURRENT_LIST_DIR}/src/ir/ir_tx.pio)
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
