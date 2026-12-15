#pragma once
#include "vga.h"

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
