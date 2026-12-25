/* Host regression test:
 * cc -std=c11 -O2 -Wall -Wextra -Werror coprocessor/tests/test_text_attr.c -o test_text_attr
 */
#include "../../drivers/vga/vga_text_attr.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    /* Distinct bytes, so both foreground and background must be correct. */
    uint16_t table[128];
    for (unsigned i = 0; i < 128; ++i)
        table[i] = (0x40u + (i & 15u)) | ((0x40u + (i >> 4)) << 8);

    unsigned cases = 0;
    const uint32_t times[] = {0, (1u << 19)-1, 1u << 19,
                            (1u << 20)-1, 1u << 20, UINT32_MAX};
    for (unsigned ac = 0; ac < 256; ++ac) {
        for (unsigned t = 0; t < sizeof(times)/sizeof(times[0]); ++t) {
            unsigned state = vga_text_attr_state(ac, times[t]);
            bool enabled = (ac & 8u) != 0;
            bool off = enabled && (times[t] & (1u << 19));
            for (unsigned a = 0; a < 256; ++a) {
                uint8_t effective = vga_text_effective_attr(a, state);
                uint16_t pair = vga_text_color_pair(table, effective);
                unsigned bg = (a >> 4) & (enabled ? 7u : 15u);
                assert(effective == (a & (enabled ? 127u : 255u)));
                assert(vga_text_glyph_hidden(a, state) == (off && (a & 128u)));
                assert((pair & 255u) == 0x40u + (a & 15u));
                assert((pair >> 8) == 0x40u + bg);
                ++cases;
            }
        }
    }
    /* Mode 07h: the underline in the line of CR14h only, for foreground 1 on
     * background 0 whatever the intensity and blink bits; four levels. */
    for (unsigned a = 0; a < 256; ++a) {
        for (unsigned line = 0; line < 32; ++line)
            for (unsigned cr14 = 0; cr14 < 256; ++cr14, ++cases)
                assert(vga_text_underlined(a, vga_text_underline_key(cr14, line)) ==
                       (line == (cr14 & 31u) && (a & 7u) == 1 && !(a & 0x70u)));
        const unsigned mono = vga_text_mono_attr(a);
        const unsigned in[2] = {a & 15u, a >> 4}, out[2] = {mono & 15u, mono >> 4};
        for (unsigned i = 0; i < 2; ++i)
            assert(out[i] == (in[i] == 0 ? 0u : in[i] < 8 ? 7u : in[i] == 8 ? 8u : 15u));
    }
    for (unsigned ac = 0; ac < 256; ++ac)
        assert(vga_text_is_mono(ac) == ((ac & 2u) != 0));
    printf("%u text attribute cases passed\n", cases);
    return 0;
}
