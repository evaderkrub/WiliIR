cmake_minimum_required(VERSION 3.13)

# The board is selected here, before the Pico SDK import. Do not override it
# on the command line: FreeWili 2 uses the RP2350B (48 GPIO) configuration.
set(PICO_BOARD freewili2 CACHE STRING "Board type")
list(APPEND PICO_BOARD_HEADER_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/wilibsp/bsp/boards")

include(pico_sdk_import.cmake)
project(wiliir C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_FLAGS_RELEASE "-Os -DNDEBUG" CACHE STRING "" FORCE)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
pico_sdk_init()

option(FW2_AGENTIO "Build the FW2 remote-control/capture harness" ON)

# WiliIR is an external FW2 app: use only the BSP library, not the BSP root
# (which would also register its example apps).
# WiliIR uses the BSP's IR stack but retains its proven USB mass-storage
# implementation.  The BSP's optional C++ PIO-USB wrapper is not selected by
# this app; provide its header-only dependency so it does not pull in a second
# TinyUSB HCD implementation.
add_library(tinyusb_pico_pio_usb INTERFACE)
target_include_directories(tinyusb_pico_pio_usb INTERFACE
    "${CMAKE_CURRENT_LIST_DIR}/wilibsp/bsp/third_party/Pico-PIO-USB/src")
add_subdirectory(wilibsp/bsp)

set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_LIST_DIR}/src/lv_conf.h" CACHE FILEPATH "LVGL config" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "Build LVGL examples" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "Build LVGL demos" FORCE)
add_subdirectory(lib/lvgl)

add_executable(wiliir
    src/main.c
    src/display/font5x7.c
    src/gfx/color.c
    src/platform/psram_layout.c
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
    src/db/db_index.c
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
    third_party/fatfs/ffunicode.c)

target_include_directories(wiliir PRIVATE src src/ir src/db src/usb third_party/fatfs)
target_link_libraries(wiliir PRIVATE freewili2_bsp lvgl)
# WiliIR exceeds the DISPLAY SRAM app-loader ceiling. Keep its executable in
# PSRAM; fw2_psram_app supplies the required SRAM bootstrap.
fw2_psram_app(wiliir
    POWER_ZONES SENSORS DISPLAY USB_HUB RGB_LEDS
    VERSION 001
    DESCRIPTION "Universal infrared remote, learner, and code library"
    REPOSITORY "https://github.com/freewili/WiliIR")
