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
    printf("%u text attribute cases passed\n", cases);
    return 0;
}
