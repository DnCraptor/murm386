/*
 * The Game Blaster (src/cms.c) on the host: how programs find the card, the
 * pitch of a tone, the two sides, noise, an envelope.
 *   tools/cms_test/run.sh
 */
#include <stdio.h>
#include <stdlib.h>
#include "../../src/cms.h"

static int failed;
#define CHECK(what, ok) do { if (!(ok)) { printf("FAILED: %s\n", what); failed = 1; } } while (0)

static void reg(unsigned chip, unsigned number, unsigned value)
{
    cms_write(chip * 2 + 1, (uint8_t)number);
    cms_write(chip * 2, (uint8_t)value);
}

/* One second: rising edges of the left side, the peaks of both. */
static void second(unsigned *edges, int *left_peak, int *right_peak)
{
    int before = 0;
    *edges = 0; *left_peak = 0; *right_peak = 0;
    for (unsigned i = 0; i < SOUND_FREQUENCY; ++i) {
        int l = 0, r = 0;
        cms_sample(&l, &r);
        if (l > 0 && before == 0) ++*edges;
        before = l;
        if (l > *left_peak) *left_peak = l;
        if (r > *right_peak) *right_peak = r;
    }
}

int main(void)
{
    unsigned edges;
    int l, r;

    cms_reset();
    /* as Creative's driver looks for the card */
    cms_write(6, 0xC6);
    CHECK("latch at +A", cms_read(10) == 0xC6);
    cms_write(7, 0x39);
    CHECK("latch at +B", cms_read(11) == 0x39);
    CHECK("+4 reads 7Fh", cms_read(4) == 0x7F);
    CHECK("+5 is not the card's", cms_read(5) < 0);

    second(&edges, &l, &r);
    CHECK("silent after reset", l == 0 && r == 0);

    /* channel 0 of the first chip: octave 4, number 3, about 440 Hz */
    reg(0, 0x00, 0x4F);             /* left 15, right 4 */
    reg(0, 0x08, 3);
    reg(0, 0x10, 4);
    reg(0, 0x14, 0x01);
    second(&edges, &l, &r);
    CHECK("no sound before 1Ch", l == 0);
    reg(0, 0x1C, 1);
    second(&edges, &l, &r);
    /* 7159090 / 512 * 16 / (511 - 3) = 440.4 Hz */
    CHECK("pitch", edges >= 439 && edges <= 442);
    CHECK("left louder than right", l > r && r > 0 && l == 15 * 16 * 6 && r == 4 * 16 * 6);

    /* the same on the second chip, an octave higher */
    reg(0, 0x1C, 0);
    reg(1, 0x05, 0xFF);
    reg(1, 0x0D, 3);
    reg(1, 0x12, 0x50);
    reg(1, 0x14, 0x20);
    reg(1, 0x1C, 1);
    second(&edges, &l, &r);
    CHECK("second chip, channel 5", edges >= 878 && edges <= 884 && l == r);

    /* noise alone: neither silent nor a tone */
    reg(1, 0x14, 0);
    reg(1, 0x15, 0x20);
    reg(1, 0x16, 0x00);
    second(&edges, &l, &r);
    CHECK("noise", edges > 3000 && edges < 12000 && l > 0);

    /* envelope on channel 2: a repeated decay, clocked by channel 1 */
    reg(1, 0x1C, 0);
    reg(0, 0x14, 0x04);
    reg(0, 0x15, 0);
    reg(0, 0x02, 0xFF);
    reg(0, 0x0A, 3);
    reg(0, 0x11, 0x04);
    reg(0, 0x09, 0);
    reg(0, 0x10, 0x00);             /* channel 1 slow */
    reg(0, 0x18, 0x86);             /* on, decay, repeated */
    reg(0, 0x1C, 1);
    {
        int low = 1 << 30, high = 0;
        for (unsigned i = 0; i < SOUND_FREQUENCY; ++i) {
            int a = 0, b = 0;
            cms_sample(&a, &b);
            if (a > 0) { if (a < low) low = a; if (a > high) high = a; }
        }
        CHECK("envelope changes the level", high == 14 * 15 * 6 && low < high);
    }
    reg(0, 0x18, 0x84);             /* a single decay ends silent */
    second(&edges, &l, &r);
    second(&edges, &l, &r);
    CHECK("single decay ends", l == 0);

    puts(failed ? "cms_test: FAILED" : "cms_test: passed");
    return failed;
}
