/* cc -std=c11 -Wall -Wextra -Werror tools/hstx_vga_800_test.c -o hstx-vga-test && ./hstx-vga-test */
#define M2P2_HSTX_AUDIO 1
#include "../drivers/hdmi-hstx/hstx_packet.h"
#include "../drivers/video_timing.h"
#include <assert.h>
#include <stdio.h>

#define ROW(p,w,h,fp,hs,bp,vf,vs,vb,pos,div) {w,h,fp,hs,bp,vf,vs,vb,pos,div}
static const hstx_timing_t rows[] = {MURM_TIMING_640_HSTX(ROW), MURM_TIMING_800_60_VGA(ROW), MURM_TIMING_720_VGA(ROW)};
static const unsigned cycles_per_pixel[] = {5u, 3u, 6u}, pixel_hz[] = {25200000u, 42000000u, 28000000u};

int main(void) {
    assert(HSTX_VGA_MAX_PIXELS == 800);
    for (unsigned i = 0; i < 3; ++i) {
        const hstx_timing_t *t = &rows[i];
        hstx_video_packet_t p;
        hstx_vga_packet_init(&p, t);
        const uint32_t *h = p.commands + HSTX_PACKET_HEADER_WORDS - HSTX_VGA_HEADER_WORDS;
        assert(h[6] == (HSTX_CMD_RAW | t->width));
        assert(t->width <= sizeof p.payload.vga / sizeof p.payload.vga[0]);
        for (unsigned vs = 0; vs < 2; ++vs) {
            uint32_t blank[HSTX_VGA_BLANK_WORDS + 1];
            for (unsigned j = 0; j <= HSTX_VGA_BLANK_WORDS; ++j) blank[j] = 0xdeadbeefu;
            hstx_vga_blank_init(blank, t, vs != 0);
            const unsigned n = hstx_vga_blank_words(t);
            assert(n <= HSTX_VGA_BLANK_WORDS && blank[n] == 0xdeadbeefu);
            unsigned pixels = 0;
            for (unsigned j = 0; j < n; j += 2) {
                assert((blank[j] & 0xf000u) == HSTX_CMD_RAW_REPEAT);
                pixels += blank[j] & 0xfffu;
            }
            assert(pixels == (unsigned)t->width + t->h_front + t->h_sync + t->h_back);
        }
        assert(504000000u / t->clock_div / cycles_per_pixel[i] == pixel_hz[i]);
        assert(!(t->height & 1u));
        /* Active-line parity must not alias the partner's current packet.
         * Vblank uses separate storage; frame wrap also uses blank lines. */
        unsigned partner = 2u;
        for (unsigned frame = 0; frame < 3; ++frame) {
            const unsigned total = hstx_active_start(t) + t->height;
            for (unsigned l = 0; l < total; ++l) {
                unsigned packet = l < hstx_active_start(t) ? 2u :
                                  ((l - hstx_active_start(t)) & 1u);
                assert(packet == 2u || packet != partner);
                partner = packet;
            }
        }
    }
    /* Audio-enabled standalone storage: 2 active + 2 spare + 2 blank. */
    assert(4u * (56u + HSTX_VGA_MAX_PIXELS) * 4u + 2u * HSTX_VGA_BLANK_WORDS * 4u == 16944u);
    /* Hercules over HDMI: the payload of 360 pairs, a data island in the sync. */
    static const hstx_timing_t hdmi = MURM_TIMING_720_HDMI(ROW);
    static hstx_video_packet_t p;
    assert(hdmi.width / 2 <= sizeof p.payload.pairs / sizeof p.payload.pairs[0]);
    hstx_packet_init(&p, &hdmi, true, false);
    hstx_packet_init(&p, &hdmi, false, true);
    puts("HSTX VGA 800 timing/packet PASS");
    return 0;
}
