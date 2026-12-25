/* Native test, independent of the Pico SDK:
 * cc -std=c11 -O2 -Idrivers/hdmi-hstx coprocessor/svga_scanout.c \
 *    coprocessor/tests/test_svga_scanout.c -o test_svga_scanout
 */
#include "../svga_scanout.h"
#include "../svga_vram.h"
#include "../svga_rpc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t sram[SVGA_VRAM_SRAM_BYTES], tail[SVGA_VRAM_TAIL_BYTES];
static struct {
    uint32_t before;
    hstx_video_packet_t packet;
    uint32_t after;
} buf;
#define P (buf.packet.payload)

static void reset_packet(void) {
    memset(&buf, 0, sizeof buf);
    buf.before = buf.after = 0x12345678u;
}
static void check_packet(void) {
    assert(buf.before == 0x12345678u && buf.after == 0x12345678u);
    for (unsigned i = 0; i < HSTX_PACKET_HEADER_WORDS; ++i) assert(!buf.packet.commands[i]);
}
static void colors(bool analog) {
    svga_scanout_color(0, 0, 0, 0, false, analog);
    svga_scanout_color(1, 63, 0, 0, false, analog);
    svga_scanout_color(2, 0, 63, 0, false, analog);
    svga_scanout_color(3, 0, 0, 63, false, analog);
    svga_scanout_color(15, 255, 255, 255, true, analog);
    svga_scanout_color(255, 255, 255, 255, true, analog);
}
static void indexed(void) {
    colors(false);
    for (unsigned x = 0; x < 640; ++x) sram[1280 + x] = 1 + x % 3;
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 0));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(2, &buf.packet, false, true);
    const uint32_t rgb[] = {0, 31, 31 << 5, 31 << 10};
    for (unsigned x = 0; x < 640; ++x) assert(P.pixels[x] == rgb[1 + x % 3]);
    check_packet();
    assert(svga_scanout_indexed(sram, NULL, 320, 200, 336, 32));
    svga_scanout_latch();
    sram[32] = 1; sram[33] = 3;
    reset_packet(); svga_scanout_render(40, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && P.pixels[1] == 31 && P.pixels[2] == (31 << 10));
    reset_packet(); svga_scanout_render(41, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && P.pixels[1] == 31);
    reset_packet(); svga_scanout_render(39, &buf.packet, false, true);
    assert(!P.pairs[0]);
    // Scanline crosses the physical split but remains inside logical VRAM.
    sram[SVGA_VRAM_SRAM_BYTES - 1] = 1; tail[0] = 2;
    for (unsigned present = 0; present < 2; ++present) {
        assert(svga_scanout_indexed(sram, present ? tail : NULL, 640, 1, 640,
                                    SVGA_VRAM_SRAM_BYTES - 1));
        svga_scanout_latch();
        reset_packet(); svga_scanout_render(239, &buf.packet, false, true);
        assert(P.pixels[0] == 31 && P.pixels[1] == (present ? (31 << 5) : 0x7fff));
        check_packet();
    }
    colors(true);
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 0));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(2, &buf.packet, true, true);
    const uint32_t pwm[] = {0, 0x30303030u, 0x0c0c0c0cu, 0x03030303u};
    for (unsigned x = 0; x < 640; ++x) assert(P.vga[x] == pwm[1 + x % 3]);
    check_packet();
    assert(!svga_scanout_indexed(sram, tail, 800, 601, 800, 0));
    assert(!svga_scanout_indexed(sram, tail, 800, 600, 799, 0));
    assert(!svga_scanout_indexed(sram, tail, 640, 480, 639, 0));
    assert(!svga_scanout_indexed(sram, tail, 640, 1, 640, SVGA_VRAM_BYTES - 639));
    assert(!svga_scanout_indexed(sram, tail, 640, 480, UINT32_MAX, 0));
}
static void text(void) {
    memset(sram, 0, sizeof sram);
    colors(false);
    // Cell 0xffff then cell 0: display wraps at 256 KiB, not into SVGA.
    sram[0x3fffc] = 65; sram[0x3fffd] = 0x21;
    sram[0] = 66; sram[1] = 0x81;
    sram[2 + 65 * 128] = 0x81;
    sram[2 + 66 * 128] = 0xff;
    assert(svga_scanout_text(sram, 80, 25, 16, 31, 80, 0xffff, 0, 0,
                                 true, 0, 0, 1, 2, true));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(40, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && P.pixels[1] == (31 << 5) && P.pixels[7] == 31);
    assert(P.pixels[8] == 31 && P.pixels[15] == 31);
    reset_packet(); svga_scanout_render(40, &buf.packet, false, false);
    assert(P.pixels[8] == 0 && P.pixels[15] == 0);
    reset_packet(); svga_scanout_render(41, &buf.packet, false, true);
    for (unsigned x = 0; x < 8; ++x) assert(P.pixels[x] == 31);
    check_packet();
    colors(true);
    assert(svga_scanout_text(sram, 40, 25, 16, 31, 40, 0xffff, 0, 0,
                                 true, -1, -1, 0, 0, false));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(40, &buf.packet, true, true);
    assert(P.vga[0] == 0x30303030u && P.vga[1] == P.vga[0]);
    assert(P.vga[2] == 0x0c0c0c0cu && P.vga[3] == P.vga[2]);
    check_packet();
    memset(P.vga, 0xff, sizeof P.vga);
    svga_scanout_render(0, &buf.packet, true, true);
    for (unsigned x = 0; x < 640; ++x) assert(P.vga[x] == 0);
    // Mode 07h: line 15 of attribute 01h (and 81h while it shows), no other.
    colors(false);
    sram[4] = 66; sram[5] = 0x01; sram[8] = 66; sram[9] = 0x81;
    sram[12] = 66; sram[13] = 0x11;
    assert(svga_scanout_text(sram, 80, 25, 16, 15, 80, 0, 0, 0,
                                 true, -1, -1, 0, 0, false));
    svga_scanout_latch();
    for (unsigned blink = 0; blink < 2; ++blink)
        for (unsigned line = 14; line < 16; ++line) {
            reset_packet(); svga_scanout_render(40 + line, &buf.packet, false, blink);
            for (unsigned x = 0; x < 8; ++x) {
                assert((P.pixels[8 + x] == 31) == (line == 15));
                assert((P.pixels[16 + x] == 31) == (line == 15 && blink));
                assert(P.pixels[24 + x] == P.pixels[24]);
            }
        }
    assert(!svga_scanout_text(sram, 80, 25, 0, 31, 80, 0, 0, 0, false, 0, 0, 0, 0, false));
}
/* OSD uses the ordinary text renderer with a different physical start,
 * font slot 0, full background intensity and no guest cursor/blink. */
static void osd_text(void) {
    memset(sram, 0, sizeof sram);
    sram[2 + 65 * 128] = 0x80;
    sram[2 + 66 * 128 + 15 * 4] = 0x80;
    unsigned first = EXT_OSD_CELLS_OFFSET;
    unsigned last = first + EXT_OSD_CELLS_BYTES - EXT_OSD_CELL_BYTES;
    sram[first] = 65; sram[first + 1] = 0x21;
    sram[last] = 66; sram[last + 1] = 0x81;
    for (unsigned analog = 0; analog < 2; ++analog) {
        colors(analog != 0);
        svga_scanout_color(8, 255, 255, 255, true, analog != 0);
        assert(svga_scanout_text(sram, EXT_OSD_COLS, EXT_OSD_ROWS,
            EXT_OSD_CHAR_HEIGHT, EXT_OSD_CHAR_HEIGHT, EXT_OSD_COLS,
            EXT_OSD_CELLS_OFFSET / EXT_OSD_CELL_BYTES, 0, 0,
            false, -1, -1, 0, 0, false));
        svga_scanout_latch();
        assert(svga_scanout_overlay_kind() == SVGA_OVL_TEXT);
        reset_packet(); svga_scanout_render(40, &buf.packet, analog != 0, false);
        if (analog) {
            assert(P.vga[0] == 0x30303030u);
            for (unsigned x = 1; x < 8; ++x) assert(P.vga[x] == 0x0c0c0c0cu);
        } else {
            assert(P.pixels[0] == 31);
            for (unsigned x = 1; x < 8; ++x) assert(P.pixels[x] == (31 << 5));
        }
        check_packet();
        reset_packet(); svga_scanout_render(439, &buf.packet, analog != 0, false);
        if (analog) assert(P.vga[632] == 0x30303030u);
        else assert(P.pixels[632] == 31);
        for (unsigned x = 633; x < 640; ++x) {
            if (analog) assert(P.vga[x] == 0x3f3f3f3fu);
            else assert(P.pixels[x] == 0x7fffu);
        }
        check_packet();
    }
}
static void legacy(void) {
    memset(sram, 0, sizeof sram);
    // Every possible 4-plane index, then pan across a plane-word boundary.
    for (unsigned analog = 0; analog < 2; ++analog) {
        for (unsigned i = 0; i < 16; ++i)
            svga_scanout_color(i, i * 4u, 0, 0, false, analog);
        for (unsigned group = 0; group < 2; ++group)
            for (unsigned plane = 0; plane < 4; ++plane) {
                unsigned byte = 0;
                for (unsigned bit = 0; bit < 8; ++bit)
                    byte |= (((group * 8 + bit) >> plane) & 1u) << (7 - bit);
                sram[group * 4 + plane] = byte;
            }
        for (unsigned pan = 0; pan < 8; ++pan) {
            assert(svga_scanout_legacy(sram, SVGA_LEGACY_EGA, 640, 350, 80, 0, 1023, pan));
            svga_scanout_latch();
            reset_packet(); svga_scanout_render(65, &buf.packet, analog, true);
            for (unsigned x = 0; x < 16 - pan; ++x) {
                unsigned v = (x + pan) * 4u;
                v = (v << 2) | (v >> 4);
                unsigned level = (v * 13u + 6u) >> 8;
                unsigned pwm = ((level / 4u) * 0x01010101u +
                    (level % 4 == 1 ? 1u : level % 4 == 2 ? 0x10001u : level % 4 == 3 ? 0x10101u : 0u)) << 4;
                if (analog) assert(P.vga[x] == pwm);
                else assert(P.pixels[x] == v >> 3);
            }
            check_packet();
        }
    }
    colors(false);
    memset(sram, 0, sizeof sram);
    // Mode X wraps at 256 KiB and line compare resets the source row.
    sram[0x3ffff] = 1; sram[0] = 2; sram[1] = 3;
    assert(svga_scanout_legacy(sram, SVGA_LEGACY_MODEX, 320, 240, 80, 0xffff, 1, 3));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && P.pixels[1] == 31 && P.pixels[2] == 31 << 5);
    reset_packet(); svga_scanout_render(2, &buf.packet, false, true);
    assert(P.pixels[0] == 31 << 5 && P.pixels[2] == 31 << 10);
    check_packet();
    // CGA4 uses odd/even plane interleave and independent 8 KiB banks.
    memset(sram, 0, sizeof sram);
    sram[0] = 0x1b; sram[1] = 0xe4; sram[0x4000] = 0xff;
    assert(svga_scanout_legacy(sram, SVGA_LEGACY_CGA4, 320, 200, 80, 0, 1023, 0));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(40, &buf.packet, false, true);
    assert(P.pixels[0] == 0 && P.pixels[2] == 31 && P.pixels[4] == 31 << 5 && P.pixels[6] == 31 << 10);
    assert(P.pixels[8] == 31 << 10 && P.pixels[14] == 0);
    reset_packet(); svga_scanout_render(42, &buf.packet, false, true);
    assert(P.pixels[0] == 31 << 10);
    check_packet();
    // CGA2 uses plane zero, with odd line bank at plane word 0x2000.
    sram[0] = 0x81; sram[4] = 0x40; sram[0x8000] = 0x40;
    assert(svga_scanout_legacy(sram, SVGA_LEGACY_CGA2, 640, 200, 80, 0, 1023, 0));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(40, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && !P.pixels[1] && P.pixels[7] == 31 && P.pixels[9] == 31);
    reset_packet(); svga_scanout_render(42, &buf.packet, false, true);
    assert(!P.pixels[0] && P.pixels[1] == 31);
    check_packet();
    // Mono 640x480 has no CGA bank interleave.
    sram[80 * 4] = 0x20;
    assert(svga_scanout_legacy(sram, SVGA_LEGACY_MONO, 640, 480, 80, 0, 1023, 0));
    svga_scanout_latch();
    reset_packet(); svga_scanout_render(1, &buf.packet, false, true);
    assert(!P.pixels[0] && P.pixels[2] == 31);
    check_packet();
    assert(!svga_scanout_legacy(sram, SVGA_LEGACY_EGA, 800, 600, 100, 0, 1023, 0));
}
static void full_width_legacy(void) {
    // Every possible monochrome source byte, for both output formats and
    // both memory layouts. Verify all 640 pixels and DMA header canaries.
    for (unsigned analog = 0; analog < 2; ++analog) {
        colors(analog);
        uint32_t white = analog ? 0x30303030u : 31u;
        for (unsigned cga = 0; cga < 2; ++cga) {
            unsigned line = cga ? 42 : 1;
            unsigned base = cga ? 0x2000u : 80u;
            assert(svga_scanout_legacy(sram, cga ? SVGA_LEGACY_CGA2 : SVGA_LEGACY_MONO,
                                       640, cga ? 200 : 480, 80, 0, 1023, 0));
            svga_scanout_latch();
            for (unsigned value = 0; value < 256; ++value) {
                for (unsigned i = 0; i < 80; ++i) sram[(base + i) * 4u] = value + i;
                reset_packet(); svga_scanout_render(line, &buf.packet, analog, true);
                for (unsigned x = 0; x < 640; ++x) {
                    uint32_t want = ((value + x / 8u) & (0x80u >> (x & 7u))) ? white : 0;
                    assert((analog ? P.vga[x] : P.pixels[x]) == want);
                }
                check_packet();
            }
        }
        // Every source pixel of a nonuniform planar row, all pan values,
        // both widths, with the first plane word at the 256 KiB wrap.
        for (unsigned i = 0; i < 16; ++i)
            svga_scanout_color(i, i * 4u, 0, 0, false, analog);
        for (unsigned x = 0; x < 648; x += 8) {
            for (unsigned plane = 0; plane < 4; ++plane) {
                unsigned byte = 0;
                for (unsigned bit = 0; bit < 8; ++bit) {
                    unsigned index = ((x + bit) * 7u + (x >> 3)) & 15u;
                    byte |= ((index >> plane) & 1u) << (7 - bit);
                }
                sram[((0xffffu + x / 8u) & 0xffffu) * 4u + plane] = byte;
            }
        }
        for (unsigned width = 320; width <= 640; width += 320) {
            for (unsigned pan = 0; pan < 8; ++pan) {
                assert(svga_scanout_legacy(sram, SVGA_LEGACY_EGA, width, 350,
                                           width / 8u, 0xffff, 1023, pan));
                svga_scanout_latch();
                reset_packet(); svga_scanout_render(65, &buf.packet, analog, true);
                for (unsigned x = 0; x < 640; ++x) {
                    unsigned sx = x / (640u / width) + pan;
                    unsigned v = ((sx * 7u + (sx >> 3)) & 15u) * 4u;
                    v = (v << 2) | (v >> 4);
                    unsigned level = (v * 13u + 6u) >> 8;
                    unsigned pwm = ((level / 4u) * 0x01010101u +
                        (level % 4 == 1 ? 1u : level % 4 == 2 ? 0x10001u : level % 4 == 3 ? 0x10101u : 0u)) << 4;
                    assert((analog ? P.vga[x] : P.pixels[x]) == (analog ? pwm : v >> 3));
                }
                check_packet();
            }
        }
    }
}
static void svga800(void) {
    const uint32_t rgb[] = {0, 31, 31u << 5, 31u << 10};
    colors(false);
    assert(svga_scanout_indexed(sram, NULL, 800, 600, 800, 0));
    svga_scanout_latch();
    for (unsigned y = 0; y < 600; ++y)
        for (unsigned x = 0; x < 800; ++x) sram[y * 800u + x] = (x + y) & 3u;
    for (unsigned y = 0; y < 600; ++y) {
        reset_packet();
        P.vga[400] = 0x12345678u;
        svga_scanout_render(y, &buf.packet, false, true);
        for (unsigned x = 0; x < 800; ++x) assert(P.pixels[x] == rgb[(x + y) & 3u]);
        assert(P.vga[400] == 0x12345678u);
        check_packet();
    }
    // Last row crosses into optional tail when the display start is shifted.
    unsigned start = SVGA_VRAM_SRAM_BYTES - 599u * 800u - 400u;
    memset(sram + SVGA_VRAM_SRAM_BYTES - 400u, 1, 400);
    memset(tail, 2, 400);
    for (unsigned present = 0; present < 2; ++present) {
        assert(svga_scanout_indexed(sram, present ? tail : NULL, 800, 600, 800, start));
        svga_scanout_latch();
        reset_packet(); svga_scanout_render(599, &buf.packet, false, true);
        for (unsigned x = 0; x < 800; ++x)
            assert(P.pixels[x] == (x < 400 ? 31u : present ? 31u << 5 : 0x7fffu));
        check_packet();
    }
    // 800x600 planar: all 800 pixels of every row, including the last
    // group, and every possible color through the actual transpose path.
    for (unsigned i = 0; i < 16; ++i)
        svga_scanout_color(i, i * 4u, 0, 0, false, false);
    assert(svga_scanout_planar800(sram, NULL, 100, 0, 0));
    svga_scanout_latch();
    for (unsigned y = 0; y < 600; ++y)
        for (unsigned g = 0; g < 100; ++g)
            for (unsigned p = 0; p < 4; ++p) {
                unsigned byte = 0;
                for (unsigned b = 0; b < 8; ++b)
                    byte |= ((((g * 8u + b + y) & 15u) >> p) & 1u) << (7u - b);
                sram[(y * 100u + g) * 4u + p] = byte;
            }
    for (unsigned y = 0; y < 600; ++y) {
        reset_packet(); P.vga[400] = 0x12345678u;
        svga_scanout_render(y, &buf.packet, false, true);
        for (unsigned x = 0; x < 800; ++x) {
            unsigned v = ((x + y) & 15u) * 4u;
            assert(P.pixels[x] == ((v << 2) | (v >> 4)) >> 3);
        }
        assert(P.vga[400] == 0x12345678u);
        check_packet();
    }
    // Plane words at the SRAM/tail split and the full 512 KiB wrap.
    memset(sram + SVGA_VRAM_SRAM_BYTES - 4, 0, 4);
    sram[SVGA_VRAM_SRAM_BYTES - 4] = 255;
    memset(tail, 0, 4); tail[1] = 255;
    memset(tail + sizeof tail - 4, 0, 4); tail[2 + sizeof tail - 4] = 255;
    memset(sram, 0, 4); sram[3] = 255;
    for (unsigned present = 0; present < 2; ++present) {
        for (unsigned pan = 0; pan < 8; ++pan) {
            assert(svga_scanout_planar800(sram, present ? tail : NULL, 100,
                                         SVGA_VRAM_SRAM_BYTES / 4u - 1u, pan));
            svga_scanout_latch();
            reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
            for (unsigned x = 0; x < 16 - pan; ++x) {
                unsigned i = x + pan < 8 ? 1 : present ? 2 : 15;
                unsigned v = i * 4u;
                assert(P.pixels[x] == ((v << 2) | (v >> 4)) >> 3);
            }
            check_packet();
        }
        assert(svga_scanout_planar800(sram, present ? tail : NULL, 100,
                                     SVGA_VRAM_BYTES / 4u - 1u, 0));
        svga_scanout_latch();
        reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
        assert(P.pixels[0] == (present ? 8u : 30u));
        assert(P.pixels[8] == 16u);
        check_packet();
    }
    // Accidental use on analog output must produce only 640 black words.
    memset(P.vga, 0xff, sizeof P.vga);
    svga_scanout_render(0, &buf.packet, true, true);
    for (unsigned x = 0; x < 640; ++x) assert(!P.vga[x]);
    check_packet();
    assert(!svga_scanout_planar800(sram, tail, 99, 0, 0));
    assert(!svga_scanout_planar800(sram, tail, 100, SVGA_VRAM_BYTES / 4u, 0));
    assert(!svga_scanout_planar800(sram, tail, 100, 0, 8));
}
static void independent_snapshot(void) {
    colors(false);
    sram[0] = 1; sram[640] = 2;
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 0));
    svga_scanout_latch();
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 640));
    reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
    assert(P.pixels[0] == 31); // Old active geometry, new requested geometry.
    volatile uint32_t revision = 0x280;
    assert(!svga_scanout_latch_if(&revision, 0x100));
    reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
    assert(P.pixels[0] == 31); // Rejected snapshot must preserve active geometry.
    revision = 0x300;
    assert(svga_scanout_latch_if(&revision, 0x300));
    reset_packet(); svga_scanout_render(0, &buf.packet, false, true);
    assert(P.pixels[0] == (31 << 5));
    check_packet();
}
static void overlay_selection(void) {
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 0));
    svga_scanout_latch();
    assert(svga_scanout_overlay_kind() == SVGA_OVL_INDEXED);
    assert(svga_scanout_text(sram, 80, 25, 16, 31, 80, 0, 0, 0,
                              false, 0, 0, 0, 0, false));
    assert(svga_scanout_overlay_kind() == SVGA_OVL_INDEXED);
    svga_scanout_latch();
    assert(svga_scanout_overlay_kind() == SVGA_OVL_TEXT);
    const struct {
        svga_legacy_format_t fmt;
        unsigned w, h;
        svga_overlay_kind kind;
    } cases[] = {
        { SVGA_LEGACY_MODEX, 320, 240, SVGA_OVL_MODEX },
        { SVGA_LEGACY_EGA, 640, 350, SVGA_OVL_EGA },
        { SVGA_LEGACY_CGA4, 320, 200, SVGA_OVL_CGA4 },
        { SVGA_LEGACY_CGA2, 640, 200, SVGA_OVL_MONO },
        { SVGA_LEGACY_MONO, 640, 480, SVGA_OVL_MONO },
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        assert(svga_scanout_legacy(sram, cases[i].fmt, cases[i].w,
                   cases[i].h, 80, 0, 1023, 0));
        svga_scanout_latch();
        assert(svga_scanout_overlay_kind() == cases[i].kind);
    }
    assert(svga_scanout_planar800(sram, NULL, 100, 0, 0));
    svga_scanout_latch();
    assert(svga_scanout_overlay_kind() == SVGA_OVL_EGA);
}
int main(void) { indexed(); text(); osd_text(); legacy(); full_width_legacy(); svga800(); independent_snapshot(); overlay_selection(); puts("SVGA scanout tests PASS"); return 0; }
