# WiliIR contributor instructions

Before making any change, read `wilibsp/AGENTS.md` completely through EOF.
If a tool truncates it, continue in chunks until EOF; it is the authoritative
FreeWili 2 firmware and app-contract guide.

Build this external app with its pinned `wilibsp` submodule. Do not override
`PICO_BOARD` on the CMake command line. Use RTT diagnostics rather than
USB/UART stdio, and keep the HOME recovery path serviced in the main loop.
