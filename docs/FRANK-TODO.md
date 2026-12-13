# FRANK Dev integration — TODO

## Verified on hardware

- ZOPA: GCC 2.95 `-O1` multi-file compilation, assembly, linking and execution; TinyCC multi-file compilation and execution; response-file comments and TEMP paths. Direct HDMI audio is synchronized; capture/OBS delay is outside this UAT.

## Deferred

- GCC 2.95 `-O2`: hangs in `game.c:draw_world()`. `-O0` and `-O1` pass; `-O1 -fexpensive-optimizations` and `-O1` with the four other O2 flags both hang. A 1 MiB CC1 stack did not resolve it. Upstream documents ZOPA with TinyCC only, not GCC 2.95. Do not change default optimization or allocator on this evidence. Resume with documented upstream GCC workloads (DOOM, Prince), comparison on original FRANK Dev and pass-level diagnostics if necessary.
- Ctrl+C: implement cooperative cancellation of native FRANK applications, including GCC waiting on console input. Preserve FDOS INT 23h semantics for ordinary DOS programs and unwind native runtime contexts safely. Upstream GCC signal handlers are stubs.

## Next

- Flat FRANK ELF to EZ converter (named imports, veneers, synthetic `__ez_frank_start_v1`, init/fini arrays) implemented; hardware UAT of converted GCC and TCC applications remains. Audit remaining original FRANK Dev applications and relocation coverage.
- FRANK EZ XIP converter and streaming named fixups implemented; hardware UAT remains. Test a small app first on paging firmware, then audit available SRAM (data/BSS/64 KiB stack/heap) before attempting larger apps. XIP does not add PSRAM or emulate unavailable graphics staging.
- PicoMite APP v1/v2: portable image probe, allocation plan and streaming relocation core implemented (`src/compat/frank/pmapp_image.h`); PicoMite service ABI, backend-driven process memory/cleanup, and RP2350 PSP/PSPLIM trampoline implemented; host mock lifecycle tested. Next bind to FDOS process ownership and console/time/poll/double services; audit BIOS bridge and MSP exception-stack requirements. No APP execution through FDOS yet.
- APP services: console/time/heap/files first, then video/input/audio and explicit unsupported I/O/network services. Preserve upstream PSP/PSPLIM expectations for apps switching stacks.
