# EXT coprocessor — stage 1

This is separate from the existing Frank Core 2 `slave/` project.

* M1P2: `-DBOARD=M1 -DHOST=ON -DSLAVE=OFF` (ordinary emulator plus role define; no EXT traffic yet).
* M2P2: `-DBOARD=M2 -DHOST=OFF -DSLAVE=ON -DCPU_SPEED=504` (standalone RGB565 scanout).
* Use separate CMake build directories. Both role options default to OFF.
* `-DFORCE_HDMI=ON` or `-DFORCE_VGA=ON` override the output probe. VGA wins.
* `-DSLAVE_PSRAM=OFF` explicitly exercises the missing-tail path.

No Dupont connections are required for this stage. Boot the SLAVE by itself.
It should show a 640x400 RGB565 color test within the 640x480 HSTX timing.
The red last row/column tests the end of the 500 KiB SRAM framebuffer.
A green square in the bottom-left means the PSRAM tail passed; yellow means
it was absent, disabled or failed. The LED lights after successful start;
it goes out on any HSTX restart. A boot failure blinks 1 (clock), 2 (VRAM),
or 3 (video setup) times per group.

The SDK 2.3.1 default linker script is retained with overrides. Inspect the
ELF map: `.svga_vram` must be NOLOAD at 0x20000000, size 0x7d000;
ordinary RAM must start at 0x2007d000 and end at 0x20080000. Scratch X/Y
remain 4 KiB each. Link failure on RAM overflow is intentional; do not
reduce the 500 KiB framebuffer to make the target link.

Guest VRAM offsets 0..0x7cfff map to SRAM. The last 12 KiB map to optional
PSRAM via the uncached alias, or behave as defective memory (discard writes,
return 0xff per byte). The generic VRAM API splits crossing requests; direct
DMA spans are granted only when a whole range has one real backing store.
No guest VGA registers or transport are implemented yet. In particular,
this test is not a VBE BIOS implementation and makes no changes to the
ordinary emulator's current 256 KiB VGA profile.

Native memory tests (run from repository root):

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/svga_vram.c coprocessor/tests/test_svga_vram.c -o /tmp/svga-vram-test
/tmp/svga-vram-test
```
