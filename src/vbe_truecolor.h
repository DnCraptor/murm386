#ifndef MURM386_VBE_TRUECOLOR_H
#define MURM386_VBE_TRUECOLOR_H

#include "vga.h"

/* Guest VBE 10Dh/10Eh/10Fh: the A000 aperture bank is independent of scanout.
 * Work directly from the existing VRAM, respecting DISPI pitch and origin.
 * The 320x200 image is centred in the normal 640x480 timing, doubled 2x2.
 * Reject invalid rows rather than wrapping or reading past the framebuffer. */
static inline __attribute__((always_inline)) const uint8_t *
vbe_truecolor_row(const VGAState *s, unsigned line, unsigned *bpp)
{
    if (!s || !s->vga_ram || line >= 400u || s->vga_ram_size <= 0 ||
        !(s->vbe_regs[VBE_DISPI_INDEX_ENABLE] & VBE_DISPI_ENABLED) ||
        s->vbe_regs[VBE_DISPI_INDEX_XRES] != 320u ||
        s->vbe_regs[VBE_DISPI_INDEX_YRES] != 200u)
        return 0;
    const unsigned depth = s->vbe_regs[VBE_DISPI_INDEX_BPP];
    if (depth != 15u && depth != 16u && depth != 24u) return 0;
    const unsigned bytes = depth == 24u ? 3u : 2u;
    const unsigned row_bytes = 320u * bytes;
    const unsigned pitch = s->vbe_line_offset;
    const unsigned cap = (unsigned)s->vga_ram_size;
    const unsigned x = (unsigned)s->vbe_regs[VBE_DISPI_INDEX_X_OFFSET] * bytes;
    const unsigned y = (unsigned)s->vbe_regs[VBE_DISPI_INDEX_Y_OFFSET] + (line >> 1);
    if (pitch < row_bytes || x > pitch - row_bytes || cap < row_bytes ||
        x > cap - row_bytes || y > (cap - row_bytes - x) / pitch)
        return 0;
    *bpp = depth;
    return s->vga_ram + y * pitch + x;
}

/* VBE specifies R at the high end of 15/16-bit pixels, and B,G,R bytes for
 * 24-bit. HSTX and the existing FRANK scanout helpers use BGR555 (R low).
 * Byte reads also handle a 24-bit origin that is not halfword aligned. */
static inline __attribute__((always_inline)) unsigned
vbe_truecolor_next(const uint8_t **row, unsigned bpp)
{
    const uint8_t *p = *row;
    if (bpp == 24u) {
        *row = p + 3;
        return (p[2] >> 3) | ((unsigned)(p[1] >> 3) << 5) |
               ((unsigned)(p[0] >> 3) << 10);
    }
    const unsigned v = p[0] | ((unsigned)p[1] << 8);
    *row = p + 2;
    if (bpp == 16u)
        return (v >> 11) | ((v >> 1) & 0x3e0u) | ((v & 31u) << 10);
    return ((v >> 10) & 31u) | (v & 0x3e0u) | ((v & 31u) << 10);
}
#endif
