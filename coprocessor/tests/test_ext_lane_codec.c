#include <assert.h>
#include <stdio.h>
#include "ext_lane_codec.h"

/* Independent physical mapping, not a round trip using the same macro. */
#if defined(BOARD_M1)
static const unsigned pin[4] = {4,5,6,7};
#else
static const unsigned pin[4] = {0,1,6,7};
#endif
int main(void) {
    for (unsigned mask = 1; mask <= 7; ++mask) {
        unsigned pos[4], n = 0, physical = 0;
        for (unsigned i = 0; i < 4; ++i) if ((mask | 8u) & (1u << i)) {
            pos[n++] = pin[i]; physical |= 1u << pin[i];
        }
        assert(n == EXT_LANE_WIDTH(mask));
        assert(EXT_LANE_MAP(mask,15u) == physical);
        unsigned symbols = (8+n-1)/n;
        assert(symbols == EXT_LANE_SYMBOLS(mask));
        for (unsigned v = 0; v < 256; ++v) {
            uint32_t fifo = ext_lane_pack[mask-1][v], rx = 0;
            for (unsigned i = 0; i < symbols; ++i) {
                unsigned expect = 0;
                for (unsigned k = 0; k < n; ++k)
                    expect |= ((v >> (i*n+k)) & 1u) << pos[k];
                assert((fifo & 255u) == expect);
                // All holes read HIGH, including the opposite channel.
                rx = (rx >> 8) | ((uint32_t)(expect | (255u ^ physical)) << 24);
                fifo >>= 8;
            }
            assert(!fifo);
            assert(ext_lane_unpack(mask,n,rx) == v);
            if (n == 3) assert(ext_lane_unpack(mask,n,rx | (1u << (24+pos[2]))) > 255);
        }
    }
    puts("7 masks x 256 bytes, physical positions, ignored holes, padding: PASS");
}
