#pragma once
#include "vga.h"
#include "compat/frank/frank_gfx.h"

/* VBE 100h packed 8bpp: a display row is independent of the A000 bank.
 * DISPI pitch is in bytes; X/Y offsets are in pixels/rows. Do not use
 * vbe_start_addr (rounded down to a dword) or the legacy CRTC offset.
 * A malformed DISPI configuration must never read outside physical VRAM. */
static inline __attribute__((always_inline)) const uint8_t *
vbe_indexed100_row(const VGAState *s, unsigned line)
{
    if (!s || !s->vga_ram || s->vga_ram_size <= 0 || line >= 400u ||
        !(s->vbe_regs[VBE_DISPI_INDEX_ENABLE] & VBE_DISPI_ENABLED) ||
        s->vbe_regs[VBE_DISPI_INDEX_XRES] != 640u ||
        s->vbe_regs[VBE_DISPI_INDEX_YRES] != 400u ||
        s->vbe_regs[VBE_DISPI_INDEX_BPP] != 8u)
        return 0;
    const unsigned pitch = s->vbe_line_offset;
    const unsigned x = s->vbe_regs[VBE_DISPI_INDEX_X_OFFSET];
    const unsigned y = s->vbe_regs[VBE_DISPI_INDEX_Y_OFFSET] + line;
    const unsigned cap = (unsigned)s->vga_ram_size;
    if (pitch < 640u || x > pitch - 640u || cap < 640u)
        return 0;
    const uint64_t offset = (uint64_t)y * pitch + x;
    if (offset > cap - 640u) return 0;
    return s->vga_ram + (unsigned)offset;
}

/* VBE 101h, 640x480x8, in 512 KiB of VRAM, half of which is SRAM: 300 KiB of
 * picture, the rest off-screen. The layout is that of the native indexed scanout
 * (compat/frank/scanout.h): guest rows 168..239 and 408 up live in PSRAM,
 * where core 1 copies each half's band into the SRAM rows 168..239 shortly
 * before it is shown. All other rows stay at their linear VRAM address.
 * PSRAM holds the two bands back to back, then the off-screen tail. */
#define VBE_BANDED101_BANKS 8u
#define VBE_BANDED101_BYTES (VBE_BANDED101_BANKS * 65536u)
#define VBE_BANDED101_BAND0 (FRANK_GFX_BAND_START * 640u)
#define VBE_BANDED101_HALF  (FRANK_GFX_HALF_ROWS * 640u)
#define VBE_BANDED101_BAND1 (VBE_BANDED101_HALF + VBE_BANDED101_BAND0)
#define VBE_BANDED101_PSRAM (FRANK_GFX_BAND_BYTES + VBE_BANDED101_BYTES - VBE_BANDED101_BAND1)
_Static_assert(VBE_BANDED101_BAND1 == FRANK_GFX_INDEXED_SRAM &&
               VBE_BANDED101_BAND1 <= 256u * 1024u &&
               VBE_BANDED101_PSRAM % 1024u == 0, "VBE 101h band layout");

/* Storage of the linear display address off. *len is cut at the end of the
 * contiguous region. NULL past the last bank. */
static inline __attribute__((always_inline)) uint8_t *
vbe_banded101_span(uint8_t *vram, uint8_t *psram, uint32_t off, uint32_t *len)
{
    uint8_t *base = vram + off;
    uint32_t end = VBE_BANDED101_BAND0;
    if (off >= VBE_BANDED101_BAND1) {
        end = VBE_BANDED101_BYTES;
        if (off >= end) return 0;
        base = psram + FRANK_GFX_BAND_BYTES + (off - VBE_BANDED101_BAND1);
    } else if (off >= VBE_BANDED101_HALF) {
        end = VBE_BANDED101_BAND1;
    } else if (off >= VBE_BANDED101_BAND0) {
        end = VBE_BANDED101_HALF;
        base = psram + (off - VBE_BANDED101_BAND0);
    }
    if (*len > end - off) *len = end - off;
    return base;
}
