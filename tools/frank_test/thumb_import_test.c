#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../../src/compat/frank/thumb_import.h"

static int32_t displacement(uint16_t a, uint16_t b)
{
    const uint32_t s = (a >> 10) & 1u;
    const uint32_t i1 = (~((b >> 13) ^ s)) & 1u;
    const uint32_t i2 = (~((b >> 11) ^ s)) & 1u;
    const uint32_t u = (s << 24) | (i1 << 23) | (i2 << 22) |
                       ((uint32_t)(a & 0x3ffu) << 12) | ((b & 0x7ffu) << 1);
    return (int32_t)(u | (s ? 0xfe000000u : 0u));
}
static void test(uint32_t site, uint32_t dest, int jump, int ok)
{
    uint16_t a = 0xf7ff, b = jump ? 0xbffe : 0xfffe;
    assert((frank_thumb_import_branch(&a, &b, site, dest, jump) == 0) == ok);
    if (ok) {
        assert((uint32_t)(site + 4u + displacement(a, b)) == dest);
        assert((b & 0xd000u) == (jump ? 0x9000u : 0xd000u));
    } else {
        assert(a == 0xf7ff && b == (jump ? 0xbffe : 0xfffe));
    }
}
int main(void)
{
    for (int jump = 0; jump < 2; ++jump) {
        test(0x11001000, 0x11002000, jump, 1);
        test(0x11002000, 0x11001000, jump, 1);
        test(0x11000002, 0x12000004, jump, 1);
        test(0x12000000, 0x11000004, jump, 1);
        test(0x11000000, 0x12000004, jump, 0);
        test(0x12000000, 0x11000000, jump, 0);
        test(0x11000001, 0x11002000, jump, 0);
        test(0x11000000, 0x11002002, jump, 0);
        /* Direct calls may target a halfword-aligned Thumb function. */
        uint16_t direct_a = 0xf7ff, direct_b = jump ? 0xbffe : 0xfffe;
        assert(frank_thumb_import_encode(&direct_a, &direct_b,
                                        0x11000000, 0x11002002, jump) == 0);
        assert(0x11000004u + displacement(direct_a, direct_b) == 0x11002002u);
        direct_a = 0xf7ff;
        direct_b = jump ? 0xbffe : 0xfffe;
        assert(frank_thumb_import_encode(&direct_a, &direct_b,
                                        0x11000000, 0x11002003, jump) != 0);
        assert(direct_a == 0xf7ff && direct_b == (jump ? 0xbffe : 0xfffe));
        uint16_t a = 0xf000, b = 0xf800;
        assert(frank_thumb_import_branch(&a, &b, 0x11000000, 0x11000100, jump) != 0);
    }
    puts("Frank Thumb import branches: OK");
    return 0;
}
