/* Native test, independent of the Pico SDK:
 * cc -std=c11 -O2 -Idrivers/hdmi-hstx coprocessor/svga_scanout.c \
 *    coprocessor/tests/test_svga_scanout.c -o test_svga_scanout
 */
#include "../svga_scanout.h"
#include "../svga_vram.h"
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
    reset_packet(); svga_scanout_render(2, &buf.packet, false, true);
    const uint32_t rgb[] = {0, 31, 31 << 5, 31 << 10};
    for (unsigned x = 0; x < 640; ++x) assert(P.pixels[x] == rgb[1 + x % 3]);
    check_packet();
    assert(svga_scanout_indexed(sram, NULL, 320, 200, 336, 32));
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
        reset_packet(); svga_scanout_render(239, &buf.packet, false, true);
        assert(P.pixels[0] == 31 && P.pixels[1] == (present ? (31 << 5) : 0x7fff));
        check_packet();
    }
    colors(true);
    assert(svga_scanout_indexed(sram, NULL, 640, 480, 640, 0));
    reset_packet(); svga_scanout_render(2, &buf.packet, true, true);
    const uint32_t pwm[] = {0, 0x30303030u, 0x0c0c0c0cu, 0x03030303u};
    for (unsigned x = 0; x < 640; ++x) assert(P.vga[x] == pwm[1 + x % 3]);
    check_packet();
    assert(!svga_scanout_indexed(sram, tail, 800, 600, 800, 0));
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
    assert(svga_scanout_text(sram, 80, 25, 16, 80, 0xffff, 0, 0,
                                 true, 0, 0, 1, 2, true));
    reset_packet(); svga_scanout_render(40, &buf.packet, false, true);
    assert(P.pixels[0] == 31 && P.pixels[1] == (31 << 5) && P.pixels[7] == 31);
    assert(P.pixels[8] == 31 && P.pixels[15] == 31);
    reset_packet(); svga_scanout_render(40, &buf.packet, false, false);
    assert(P.pixels[8] == 0 && P.pixels[15] == 0);
    reset_packet(); svga_scanout_render(41, &buf.packet, false, true);
    for (unsigned x = 0; x < 8; ++x) assert(P.pixels[x] == 31);
    check_packet();
    colors(true);
    assert(svga_scanout_text(sram, 40, 25, 16, 40, 0xffff, 0, 0,
                                 true, -1, -1, 0, 0, false));
    reset_packet(); svga_scanout_render(40, &buf.packet, true, true);
    assert(P.vga[0] == 0x30303030u && P.vga[1] == P.vga[0]);
    assert(P.vga[2] == 0x0c0c0c0cu && P.vga[3] == P.vga[2]);
    check_packet();
    memset(P.vga, 0xff, sizeof P.vga);
    svga_scanout_render(0, &buf.packet, true, true);
    for (unsigned x = 0; x < 640; ++x) assert(P.vga[x] == 0);
    assert(!svga_scanout_text(sram, 80, 25, 0, 80, 0, 0, 0, false, 0, 0, 0, 0, false));
}
int main(void) { indexed(); text(); puts("SVGA scanout tests PASS"); return 0; }
