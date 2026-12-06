/* Run with a native C compiler, no Pico SDK required. */
#include "svga_vram.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static uint8_t main_storage[SVGA_VRAM_SRAM_BYTES + 16];
static uint8_t tail_storage[SVGA_VRAM_TAIL_BYTES + 16];

static void test(bool tail) {
    memset(main_storage, 0x5a, sizeof main_storage);
    memset(tail_storage, 0xa5, sizeof tail_storage);
    svga_vram_init(main_storage, tail ? tail_storage : NULL);
    assert(svga_vram_has_tail() == tail);
    svga_vram_fill(0, 0, SVGA_VRAM_BYTES);
    assert(svga_vram_read32(0) == 0);
    assert(svga_vram_read32(SVGA_VRAM_SRAM_BYTES) == (tail ? 0u : UINT32_MAX));
    svga_vram_write32(SVGA_VRAM_SRAM_BYTES - 2, 0x12345678u);
    assert(svga_vram_read32(SVGA_VRAM_SRAM_BYTES - 2) == (tail ? 0x12345678u : 0xffff5678u));
    svga_vram_write16(SVGA_VRAM_SRAM_BYTES - 1, 0x4321u);
    assert(svga_vram_read16(SVGA_VRAM_SRAM_BYTES - 1) == (tail ? 0x4321u : 0xff21u));
    svga_vram_write8(SVGA_VRAM_BYTES - 1, 0x9c);
    assert(svga_vram_read8(SVGA_VRAM_BYTES - 1) == (tail ? 0x9c : 0xff));
    svga_vram_write32(SVGA_VRAM_BYTES - 2, 0x98765432u);
    assert(svga_vram_read32(SVGA_VRAM_BYTES - 2) == (tail ? 0xffff5432u : UINT32_MAX));
    svga_vram_write32(UINT32_MAX, 0);
    assert(svga_vram_read32(UINT32_MAX) == UINT32_MAX);
    uint8_t src[16], dst[16];
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = i;
    svga_vram_write(SVGA_VRAM_SRAM_BYTES - 8, src, sizeof src);
    svga_vram_read(SVGA_VRAM_SRAM_BYTES - 8, dst, sizeof dst);
    assert(!memcmp(src, dst, 8));
    if (tail) assert(!memcmp(src, dst, sizeof src));
    else for (unsigned i = 8; i < sizeof dst; ++i) assert(dst[i] == 0xff);
    svga_vram_fill(SVGA_VRAM_SRAM_BYTES - 8, 0x42, 16);
    assert(svga_vram_read32(SVGA_VRAM_SRAM_BYTES - 4) == 0x42424242);
    assert(svga_vram_read32(SVGA_VRAM_SRAM_BYTES) == (tail ? 0x42424242u : UINT32_MAX));
    assert(svga_vram_span(0, SVGA_VRAM_SRAM_BYTES) == main_storage);
    assert(svga_vram_span(SVGA_VRAM_SRAM_BYTES, SVGA_VRAM_TAIL_BYTES) == (tail ? tail_storage : NULL));
    assert(!svga_vram_span(SVGA_VRAM_SRAM_BYTES - 1, 2));
    assert(!svga_vram_span(SVGA_VRAM_BYTES - 1, 2));
    assert(!svga_vram_span(0, 0));
    for (unsigned i = 0; i < 16; ++i) {
        assert(main_storage[SVGA_VRAM_SRAM_BYTES + i] == 0x5a);
        assert(tail_storage[SVGA_VRAM_TAIL_BYTES + i] == 0xa5);
    }
    if (!tail) for (unsigned i = 0; i < SVGA_VRAM_TAIL_BYTES; ++i) assert(tail_storage[i] == 0xa5);
}
static void test_alignment(bool tail) {
    _Alignas(4) uint8_t src[80], dst[80], expected[80];
    const uint32_t bases[] = {16, SVGA_VRAM_SRAM_BYTES - 32,
                             SVGA_VRAM_SRAM_BYTES + 16};
    svga_vram_init(main_storage, tail ? tail_storage : NULL);
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = (uint8_t)(i * 17u + 3u);
    for (unsigned b = 0; b < sizeof bases / sizeof bases[0]; ++b)
        for (unsigned a = 0; a < 4; ++a)
            for (unsigned d = 0; d < 4; ++d)
                for (unsigned n = 0; n <= 65; ++n) {
                    uint32_t off = bases[b] + a;
                    memset(dst, 0xa5, sizeof dst);
                    memset(expected, 0xa5, sizeof expected);
                    svga_vram_fill(off, 0x19, n);
                    svga_vram_write(off, src + d, n);
                    for (unsigned i = 0; i < n; ++i)
                        expected[d + i] = !tail && off + i >= SVGA_VRAM_SRAM_BYTES
                                          ? 0xff : src[d + i];
                    svga_vram_read(off, dst + d, n);
                    assert(!memcmp(dst, expected, sizeof dst));
                    svga_vram_fill(off, 0x1e, n);
                    for (unsigned i = 0; i < n; ++i)
                        expected[d + i] = !tail && off + i >= SVGA_VRAM_SRAM_BYTES
                                          ? 0xff : 0x1e;
                    svga_vram_read(off, dst + d, n);
                    assert(!memcmp(dst, expected, sizeof dst));
                }
}
int main(void) {
    test(false); test(true);
    test_alignment(false); test_alignment(true);
    puts("SVGA VRAM boundary tests OK (with/without PSRAM)");
    return 0;
}
