# Frank graphics stage 4a

Local VGA128/VGA256, 320x240x8 only. The pointer is raw local VRAM;
`pitch=320`, `psram=0`. VGA256 can double-buffer if the process can save
both original 76800-byte VRAM ranges. VGA128 returns NULL from double().
Unsupported modes and EXT HOST return NULL from open(), without changing
video state. No new resident framebuffer. Backups belong to the process
and are allocated only on demand. Closing or exit restores the overwritten
VRAM ranges, VGA register geometry, palette and video BDA fields.

Compile `gfx_smoke.c` with fkcc or the same relocatable ARM build used for
other Frank tests. Run FKGFX.ELF in a VGA text session. First screen uses
raw byte writes and primitives. Press a key to show page 1 on VGA256;
press again to return. Expect `Frank gfx OK (double=1)` on VGA256,
`double=0` on VGA128, and return code 42. Run `FKGFX.ELF a` to exercise
implicit cleanup on return. The original text screen should survive.

`gfx_host_test.c`: build with an empty pico.h, a pico/time.h declaring
uint32_t time_us_32(void), and a font8x16.h declaring font_8x16[4096].
`cc -DPICO_RP2350=1 -I<stubs> -Wall -Wextra -Werror gfx_host_test.c`
The host test mocks BIOS/VRAM/timing, not the scanout driver.
