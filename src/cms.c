/*
 * murm386 - Creative Music System / Game Blaster: two Philips SAA1099.
 *
 * Ports, from the base (220h or 240h):
 *   +0 data and +1 register of the first chip, +2 and +3 of the second;
 *   +6, +7 a latch that is read back at +A and +B, and +4 reads 7Fh: this is
 *   how programs look for the card.
 * A chip has six tone channels, two noise generators (for channels 0-2 and
 * 3-5) and two envelope generators (on channels 2 and 5, clocked by channels
 * 1 and 4 or by a write to the register port).
 *
 * Written from the SAA1099 data sheet; the card's clock is 7.15909 MHz.
 *
 * SPDX-License-Identifier: MIT
 */
#include "cms.h"
#include <string.h>

#ifndef SOUND_FREQUENCY
#define SOUND_FREQUENCY 44100
#endif

#define CMS_CLOCK   7159090u
/* Counters run in 1/16 of a sample: a toggle is due every CMS_ONE. */
#define CMS_ONE     ((uint32_t)SOUND_FREQUENCY << 4)
/* Toggles a second of a tone, times 16, for octave 0 and divider 1. */
#define CMS_TONE    ((CMS_CLOCK << 4) / 256u)
/* 15 (amplitude) * 16 (envelope) * 6 = 1440 for one channel at full level. */
#define CMS_GAIN    6

typedef struct {
    uint32_t step;          /* tone: toggles a sample, in 1/16 */
    uint32_t count;
    uint8_t left, right;    /* amplitude, 0..15 */
    uint8_t level;          /* the square wave, 0 or 1 */
    uint8_t number, octave;
} cms_tone;

typedef struct {
    uint32_t step, count;
    uint32_t shift;         /* its bit 0 is the output */
    uint8_t rate;           /* 0..2 fixed, 3: the tone of channel 0 or 3 */
} cms_noise;

typedef struct {
    uint8_t reg;            /* as written; latched at the end of a shape */
    uint8_t pending, has_pending;
    uint8_t step;           /* 0..63 through the shape */
    uint8_t left, right;    /* 0..16 */
    uint8_t stopped;
} cms_envelope;

typedef struct {
    cms_tone tone[6];
    cms_noise noise[2];
    cms_envelope envelope[2];
    uint8_t selected;
    uint8_t tone_on, noise_on;      /* registers 14h and 15h */
    uint8_t sound_on;               /* register 1Ch, bit 0 */
} cms_chip;

static cms_chip chips[2];
static uint8_t cms_latch;

static const uint32_t noise_steps[3] = {
    (CMS_CLOCK << 4) / 256u, (CMS_CLOCK << 4) / 512u, (CMS_CLOCK << 4) / 1024u
};

/* The eight shapes, 16 levels in each half; a shape of two halves repeats
 * from its start or stays at its last level. */
static uint8_t envelope_level(unsigned shape, unsigned step)
{
    const unsigned at = step & 15, second = (step >> 4) & 1;
    switch (shape) {
    case 0: return 0;                               /* zero */
    case 1: return 16;                              /* maximum */
    case 2: case 3: return (uint8_t)(15 - at);      /* decay */
    case 4: case 5: return (uint8_t)(second ? 15 - at : at);    /* triangle */
    default: return (uint8_t)at;                    /* 6, 7: attack */
    }
}

static void envelope_set(cms_envelope *e)
{
    const unsigned shape = (e->reg >> 1) & 7;
    unsigned level = envelope_level(shape, e->step);
    if (e->reg & 0x10) level &= 14;                 /* 3-bit resolution */
    if (e->stopped) level = 0;                      /* a single shape ends silent */
    e->left = (uint8_t)level;
    e->right = (uint8_t)((e->reg & 1) ? (level > 15 ? 0 : 15 - level) : level);
}

static void envelope_clock(cms_envelope *e)
{
    if (!(e->reg & 0x80)) return;
    const unsigned shape = (e->reg >> 1) & 7;
    const unsigned length = (shape == 4 || shape == 5) ? 32 : 16;
    if (!e->stopped) {
        e->step = (uint8_t)(e->step + ((e->reg & 0x10) ? 2 : 1));
        if (e->step >= length) {
            /* a new shape is taken at the end of the running one */
            if (e->has_pending) {
                e->reg = e->pending;
                e->has_pending = 0;
                e->step = 0;
            } else if (shape == 3 || shape == 5 || shape == 7 || shape < 2) {
                e->step = 0;
            } else {
                e->stopped = 1;
            }
        }
    }
    envelope_set(e);
}

static void tone_step(cms_tone *t)
{
    t->step = (CMS_TONE << t->octave) / (511u - t->number);
}

void cms_reset(void)
{
    memset(chips, 0, sizeof(chips));
    for (unsigned c = 0; c < 2; ++c) {
        for (unsigned i = 0; i < 6; ++i) tone_step(&chips[c].tone[i]);
        for (unsigned i = 0; i < 2; ++i) {
            chips[c].noise[i].shift = 1;
            chips[c].noise[i].step = noise_steps[0];
        }
    }
    cms_latch = 0;
}

static void chip_write(cms_chip *chip, uint8_t value)
{
    const unsigned reg = chip->selected;
    switch (reg) {
    case 0x00 ... 0x05:
        chip->tone[reg].left = value & 15;
        chip->tone[reg].right = value >> 4;
        break;
    case 0x08 ... 0x0d:
        chip->tone[reg & 7].number = value;
        tone_step(&chip->tone[reg & 7]);
        break;
    case 0x10 ... 0x12: {
        cms_tone *t = &chip->tone[(reg & 3) * 2];
        t[0].octave = value & 7;
        t[1].octave = (value >> 4) & 7;
        tone_step(&t[0]);
        tone_step(&t[1]);
        break;
    }
    case 0x14: chip->tone_on = value & 0x3f; break;
    case 0x15: chip->noise_on = value & 0x3f; break;
    case 0x16:
        chip->noise[0].rate = value & 3;
        chip->noise[1].rate = (value >> 4) & 3;
        break;
    case 0x18: case 0x19: {
        cms_envelope *e = &chip->envelope[reg & 1];
        if ((e->reg & 0x80) && (value & 0x80) && !e->stopped) {
            e->pending = value;
            e->has_pending = 1;
        } else {
            e->reg = value;
            e->has_pending = 0;
            e->step = 0;
            e->stopped = 0;
            envelope_set(e);
        }
        break;
    }
    case 0x1c:
        chip->sound_on = value & 1;
        if (value & 2) {            /* reset: all generators to their start */
            for (unsigned i = 0; i < 6; ++i) {
                chip->tone[i].count = 0;
                chip->tone[i].level = 0;
            }
            chip->noise[0].count = chip->noise[1].count = 0;
        }
        break;
    }
}

void cms_write(unsigned port, uint8_t value)
{
    switch (port & 15) {
    case 0: chip_write(&chips[0], value); break;
    case 2: chip_write(&chips[1], value); break;
    case 1: case 3: {
        cms_chip *chip = &chips[(port >> 1) & 1];
        chip->selected = value & 31;
        /* an envelope with the external clock steps on this write */
        if (chip->selected == 0x18 || chip->selected == 0x19) {
            cms_envelope *e = &chip->envelope[chip->selected & 1];
            if (e->reg & 0x20) envelope_clock(e);
        }
        break;
    }
    case 6: case 7: cms_latch = value; break;
    }
}

int cms_read(unsigned port)
{
    switch (port & 15) {
    case 1: return chips[0].selected;
    case 3: return chips[1].selected;
    case 4: return 0x7f;
    case 10: case 11: return cms_latch;
    }
    return -1;
}

void cms_sample(int *left, int *right)
{
    int l = 0, r = 0;
    for (unsigned c = 0; c < 2; ++c) {
        cms_chip *chip = &chips[c];
        if (!chip->sound_on) continue;
        for (unsigned n = 0; n < 2; ++n) {
            cms_noise *g = &chip->noise[n];
            /* rate 3: one step for a period of channel 0 or 3 */
            const uint32_t step = g->rate < 3 ? noise_steps[g->rate] : chip->tone[n * 3].step >> 1;
            g->count += step;
            while (g->count >= CMS_ONE) {
                g->count -= CMS_ONE;
                const uint32_t s = g->shift;
                g->shift = (s << 1) | ((((s >> 14) ^ (s >> 6)) & 1) ^ 1);
            }
        }
        for (unsigned i = 0; i < 6; ++i) {
            cms_tone *t = &chip->tone[i];
            t->count += t->step;
            while (t->count >= CMS_ONE) {
                t->count -= CMS_ONE;
                t->level ^= 1;
                /* channels 1 and 4 clock the envelopes */
                if (i == 1 || i == 4) {
                    cms_envelope *e = &chip->envelope[i >> 2];
                    if (!(e->reg & 0x20)) envelope_clock(e);
                }
            }
            const unsigned bit = 1u << i;
            const unsigned tone = chip->tone_on & bit, noise = chip->noise_on & bit;
            if (!tone && !noise) continue;
            if (tone && !t->level) continue;
            if (noise && !(chip->noise[i / 3].shift & 1)) continue;
            int a = t->left * 16, b = t->right * 16;
            if (i == 2 || i == 5) {
                const cms_envelope *e = &chip->envelope[i / 3];
                if (e->reg & 0x80) {
                    a = (t->left & 14) * e->left;
                    b = (t->right & 14) * e->right;
                }
            }
            l += a;
            r += b;
        }
    }
    *left += l * CMS_GAIN;
    *right += r * CMS_GAIN;
}
