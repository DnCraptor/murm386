# PicoMite APP video and mouse (P1.22)

The original SDK MODE geometry, LSB-first packed pixels, RGB555 and
palette defaults are preserved. The existing VGA/EXT lease owns scanout.
MODE 2 is expanded to 320x240x8 on publication; MODE 4 is translated to
local BGR555 or EXT RGB565. The other packed modes reuse VGA planes.
MODE 5 uses direct local VRAM, or the existing EXT staging. No new SRAM
framebuffer or DMA channel. All conversion buffers and backups are owned
PSRAM allocations. MODE 3 and MODE 4 staging can need 450 KiB; the
existing 512 KiB service reserve is shared with other service allocations.
Unsupported geometry/memory/lease failures return an error. After a valid
mode-change request that fails to allocate, the old lease is closed.

`video_wait()` publishes changes and waits up to 50 ms for a frame (not
including publication time). Cooperative polling also publishes changed
rows; this is not a guarantee of tear-free scanout. `mouse()` returns
absolute clamped coordinates, button bits and cumulative wheel count.
Presence is inferred from activity, as with the upstream FRANK APP binding;
a connected but stationary mouse need not report presence initially.
The fallback screen extent is 640x480 before video_mode. Native DOS
mouse/keyboard processing and the legacy Frank ELF pixel layout are unchanged.

## Hardware UAT

Build and run `PMVIDEO.APP` (source: `pmapp_video_smoke.c`). On a VGA256
QSPI PSRAM firmware, Space advances through MODE 1,2,3,4,5. The first
screen is a monochrome asymmetric checkerboard; MODE 2/3 show RGB121
bars (palette index 1 changed to orange); MODE 4 shows RGB555 bars with
red in the high bits, MODE 5 RGB332 bars. All have an asymmetric top
stripe. Move the mouse: an inverted cross follows it; M centres it.
ESC exits with 42, Ctrl+C with 43; opening failures return 11..15,
geometry failures 21..25, palette failures 32..33. Confirm text/VRAM
restoration after exit and repeat the run. Test separately on EXT HOST
where supported. The provided test is freestanding, not the upstream CRT.

## Host regression

Build `pmapp_gfx_test.c` with the real `src/compat/frank/gfx.c`, `-lm`,
`-DPICO_RP2350=1`, and minimal Pico/time and font declaration stubs as
used by the other graphics host tests. Repeat with `-DMURM_EXT_HOST`.
The test mocks only scanout, clock, memory and unused font decoding.
Use `-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -no-pie`.
Expected: `PicoMite APP graphics: OK` for both backends. It tests all five
modes, layout, palette range, publication, allocation failures, cleanup
and preservation of the original Frank MSB-first pixel semantics.
Repeat the existing `pmapp_fdos_test.c` regression to exercise service
binding, mouse coordinate/wheel bounds, leave cleanup and repeated runs.
