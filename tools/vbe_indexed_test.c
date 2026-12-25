/* Host test: cc -std=c11 -Wall -Wextra -Werror tools/vbe_indexed_test.c -o vbe-test && ./vbe-test */
#include <assert.h>
#include <stdio.h>
#include "../src/vbe_indexed.h"

static uint8_t vram[256u * 1024u], psram[VBE_BANDED101_PSRAM];

/* 101h: every linear byte has its own cell, the rows shown from SRAM are
 * linear in VRAM, and the others are where the scanout prefetch reads them. */
static void banded101(void)
{
    uint32_t off, len;
    for (off = 0; off < VBE_BANDED101_BYTES; ++off) {
        len = 1;
        uint8_t *p = vbe_banded101_span(vram, psram, off, &len);
        assert(p && len == 1 && !*p);
        *p = 1;
    }
    len = 1;
    assert(!vbe_banded101_span(vram, psram, off, &len));
    for (off = 0; off < VBE_BANDED101_PSRAM; ++off)
        assert(psram[off]);
    for (off = 0; off < sizeof vram; ++off) /* the scanout's own band copy */
        assert(vram[off] == (off < VBE_BANDED101_BAND1 && !(off / 640u < 240u &&
                             frank_indexed_cached(off / 640u))));
    for (unsigned y = 0; y < 480; ++y) {
        const unsigned half = y / FRANK_GFX_HALF_ROWS;
        const uint8_t *row = !frank_indexed_cached(y) ? vram + y * 640u :
            psram + half * FRANK_GFX_BAND_BYTES +
            (y - half * FRANK_GFX_HALF_ROWS - FRANK_GFX_BAND_START) * 640u;
        len = 640;
        assert(vbe_banded101_span(vram, psram, y * 640u, &len) == row && len == 640);
    }
    for (off = 0; off < VBE_BANDED101_BYTES; off += len) { /* spans abut */
        len = UINT32_MAX;
        assert(vbe_banded101_span(vram, psram, off, &len) && len);
    }
    assert(off == VBE_BANDED101_BYTES);
}

int main(void)
{
    banded101();
    VGAState s = {0};
    s.vga_ram = vram;
    s.vga_ram_size = sizeof vram;
    s.vbe_regs[VBE_DISPI_INDEX_ENABLE] = VBE_DISPI_ENABLED;
    s.vbe_regs[VBE_DISPI_INDEX_XRES] = 640;
    s.vbe_regs[VBE_DISPI_INDEX_YRES] = 400;
    s.vbe_regs[VBE_DISPI_INDEX_BPP] = 8;
    s.vbe_line_offset = 640;
    for (unsigned y = 0; y < 400; ++y)
        assert(vbe_indexed100_row(&s, y) == vram + y * 640u);
    assert(!vbe_indexed100_row(&s, 400));
    s.vbe_line_offset = 648;
    s.vbe_regs[VBE_DISPI_INDEX_X_OFFSET] = 3;
    s.vbe_regs[VBE_DISPI_INDEX_Y_OFFSET] = 4;
    for (unsigned bank = 0; bank < 4; ++bank) {
        s.bank_offset = bank * 65536u;
        for (unsigned y = 0; y < 400; ++y) {
            const unsigned off = (y + 4u) * 648u + 3u;
            const uint8_t *expected = off <= sizeof vram - 640u ? vram + off : NULL;
            assert(vbe_indexed100_row(&s, y) == expected);
        }
    }
    s.vbe_regs[VBE_DISPI_INDEX_X_OFFSET] = 9;
    assert(!vbe_indexed100_row(&s, 0));
    s.vbe_regs[VBE_DISPI_INDEX_X_OFFSET] = 0;
    s.vbe_regs[VBE_DISPI_INDEX_Y_OFFSET] = 65535;
    s.vbe_line_offset = 65528;
    assert(!vbe_indexed100_row(&s, 399));
    s.vbe_regs[VBE_DISPI_INDEX_Y_OFFSET] = 0;
    s.vbe_line_offset = 639;
    assert(!vbe_indexed100_row(&s, 0));
    s.vbe_line_offset = 640;
    s.vga_ram_size = 639;
    assert(!vbe_indexed100_row(&s, 0));
    s.vga_ram_size = 640;
    assert(vbe_indexed100_row(&s, 0) == vram);
    assert(!vbe_indexed100_row(&s, 1));
    s.vbe_regs[VBE_DISPI_INDEX_ENABLE] = 0;
    assert(!vbe_indexed100_row(&s, 0));
    assert(!vbe_indexed100_row(NULL, 0));
    puts("VBE 100h scanout and 101h band address PASS");
    return 0;
}
