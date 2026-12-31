# FRANK Dev integration — TODO

## Verified on hardware

- ZOPA: GCC 2.95 `-O1` multi-file compilation, assembly, linking and execution; TinyCC multi-file compilation and execution; response-file comments and TEMP paths. Direct HDMI audio is synchronized; capture/OBS delay is outside this UAT.

- P1.19 firmware build and P1.20 APP launch UAT passed (user report); P1.21 input and P1.22 video/mouse UAT passed (user report).
- P1.24 APP audio IRQ UAT: PMAUDIO.APP printed PASS and returned 42 in 2.692 s. The initial IRQ request loss in P1.23 was fixed by enabling the user IRQ before setting pending (Pico SDK 2.3.1 clears pending on enable). The test exercises callback counts without yield, lock/unlock, stop/restart and return with the stream running; audible channel quality and post-return silence are not confirmed by the screenshot alone.

- P1.26/P1.27: Native DOS API v26 with separate FRANK Dev and PicoMite blocks (slots 124/125), ABI packing fix applied and firmware built (user report). Direct use of the new native blocks still needs hardware UAT.
- External UAT, 2026-12-14, v1.38: FDC edit/run of C sources works; clock demo advances without a physical RTC; text jitter and 800x600 stripes gone. Minor stripes in a 640x480 mode disappeared after setting both memory clocks to 133 MHz (tester cited 126/126 MHz for original FRANK Dev). Exact 640x480 depth was not reported. GCC_INCLUDE BAT issue resolved by adding SET.

## Deferred

- GCC 2.95 `-O2`: hangs in `game.c:draw_world()`. `-O0` and `-O1` pass; `-O1 -fexpensive-optimizations` and `-O1` with the four other O2 flags both hang. A 1 MiB CC1 stack did not resolve it. Upstream documents ZOPA with TinyCC only, not GCC 2.95. Do not change default optimization or allocator on this evidence. Resume with documented upstream GCC workloads (DOOM, Prince), comparison on original FRANK Dev and pass-level diagnostics if necessary. `CC1.EXE` is upstream's own build, converted; `tools/cc1_build/build.sh` builds it from the sources, for diagnostics inside the compiler.
- Ctrl+C: implement cooperative cancellation of native FRANK applications, including GCC waiting on console input. Preserve FDOS INT 23h semantics for ordinary DOS programs and unwind native runtime contexts safely. Upstream GCC signal handlers are stubs.

## Next

- Flat FRANK ELF to EZ converter (named imports, veneers, synthetic `__ez_frank_start_v1`, init/fini arrays) implemented; hardware UAT of converted GCC and TCC applications remains. Audit remaining original FRANK Dev applications and relocation coverage.
- FRANK EZ XIP converter and streaming named fixups implemented; hardware UAT remains. Test a small app first on paging firmware, then audit available SRAM (data/BSS/64 KiB stack/heap) before attempting larger apps. XIP does not add PSRAM or emulate unavailable graphics staging.
- PicoMite APP v1/v2: portable image probe, allocation plan and streaming relocation core implemented (`src/compat/frank/pmapp_image.h`); PicoMite service ABI, backend-driven process memory/cleanup, and RP2350 PSP/PSPLIM trampoline implemented; host mock lifecycle tested. FDOS platform binding implemented for owned PSRAM/SRAM, console, cooked keys, cooperative break, RTC, double table and file/directory services; RP2350 sources added to CMake. Host simulated FDOS + runtime regression passes. Native EXEC dispatch for PICOIMG and Commander APP launch implemented, reusing the native child lifecycle and a dedicated 32 KiB MSP (separate from the APP PSP). Next: hardware UAT of the unmodified SDK hello.app/filetest.app/sramtest.app/sndtest.app (see `tools/frank_test/README-pmapp-sdk-uat.md`); PSP/BIOS bridge, exception handling and memory pressure remain to be validated.
- APP raw/held keyboard and digital gamepad services implemented. Hardware UAT passed (user report); NES bus does not detect pad presence and USB analog axes are not exposed by the current decoder.
- APP MODE 1..5, palette, cooperative publication and absolute mouse bound to the existing graphics/input contexts; hardware UAT passed (user report).
- APP audio: 44.1 kHz stereo callback (1024 frames), existing SB16 PCM lease, TSR0 schedules a lowest-priority core0 user IRQ so the mixer can preempt fill. Initial two fills complete before audio_start returns. No cooperative yield required for subsequent fills. Stop/leave disable the callback IRQ before image release; PMAUDIO.APP hardware UAT passed after P1.24. Long lock or late fill can underrun (silence, not repeated block); GPIO/bus/network remain unsupported. Preserve upstream PSP/PSPLIM expectations for apps switching stacks.

## External UAT follow-up (2026-12-14)

- FRANK Dev `examples/demos/piano.c`: tester reports unstable sound. The supplied 16-second recording shows the square-wave piano demo; this is the 32 kHz push PCM API (`fk_audio_free` / `fk_audio_write`), not the PicoMite callback API. A sustained A note has a stable 660 Hz harmonic in the recording from about 0.5 to 4.4 s. The recording alone cannot establish a FIFO underrun or timer fault. Instrument empty FIFO after initial priming, producer starvation and mixer timing before changing the audio implementation. Keep the APP IRQ path unchanged pending evidence.
- Win+F11 audio output switch to HDMI: restart did not revive the system; power cycle restored operation and sound (external tester). Investigate warm-reset/reconfiguration separately from PCM generation.
- Consolidate firmware, compiled tools, GCC include tree, examples and configuration into one versioned SD-card kit with installation instructions; avoid stale TCC/GCC binaries and document `SET GCC_INCLUDE=...`.
