/* Host test: cc -std=c11 -Wall -Wextra -Werror tools/vbe_indexed_test.c -o vbe-test && ./vbe-test */
#include <assert.h>
#include <stdio.h>
#include "../src/vbe_indexed.h"

static uint8_t vram[256u * 1024u];
int main(void)
{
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
    puts("VBE 100h scanout address PASS");
    return 0;
}
