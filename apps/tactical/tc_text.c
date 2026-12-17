/*
 * Native TACTICAL: its texts, as the original's 0x35520.
 *
 * The strings: GEODATA/ENGLISH2.DAT (the 0-ended strings, 0x9428c). The
 * small font (GEODATA/SMALLSET.DAT, 8 x 9, its advances 0x73486) and the
 * big one (BIGLETS.DAT, 16 x 16): a big letter (0x35ab0) moves on by the
 * most its left edge (0x73527: 4 bands' left, then right, 8 bytes a code
 * from the space) overlaps the right of the one before, then drawn. A
 * pixel v of a letter is 3 v + the colour - 1; code E1h is 9Eh's. Centred
 * text (0x72734): its width (the advances, the last letter's right) round
 * the centre.
 *
 * The boxes: 0x13204, rings of colour c + 2, + 1, c, + 1, + 2 round the
 * picture behind (TAC00.SCR); 0x36100, 8 rings (0x73984) and a fill.
 */
#include "tc.h"

#include <stdlib.h>
#include <string.h>

static uint8_t *small, *big, *strings_data;
static size_t small_size, big_size, strings_size;
static uint8_t small_adv[256];
static uint8_t big_kern[224 * 8];
static const char *strs[256];
static int str_count;
uint8_t *tc_tac00; /* UFOGRAPH/TAC00.SCR: 0x8c280 */
static uint8_t boxes[3 * 9]; /* 0x73984 */

bool tc_text_load(void)
{
    small = tc_load("geodata/smallset.dat", &small_size);
    big = tc_load("geodata/biglets.dat", &big_size);
    strings_data = tc_load("geodata/english2.dat", &strings_size);
    size_t n = 0;
    tc_tac00 = tc_load("ufograph/tac00.scr", &n);
    if (!small || !big || !strings_data || !tc_tac00 || n < GS_W * GS_H ||
        !tc_org_read(0x73486L, small_adv, sizeof(small_adv)) ||
        !tc_org_read(0x73527L, big_kern, sizeof(big_kern)) ||
        !tc_org_read(0x73984L, boxes, sizeof(boxes)))
        return false;
    str_count = 0;
    for (size_t at = 0; at < strings_size && str_count < 256;) {
        strs[str_count++] = (const char *)strings_data + at;
        while (at < strings_size && strings_data[at])
            ++at;
        if (at >= strings_size)
            break;
        ++at;
    }
    strings_data[strings_size - 1] = 0;
    return true;
}

const char *tc_str(int i)
{
    return i >= 0 && i < str_count ? strs[i] : "";
}

static void put(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

static uint8_t code(uint8_t c) { return c == 0xe1 ? 0x9e : c; }

/* 0x35b70 / 0x35ab0: a big letter's move from the one before */
static int big_step(uint8_t c, uint8_t right[4])
{
    const uint8_t *k = big_kern + (c - 0x20) * 8;
    int a = 0;
    for (int i = 0; i < 4; ++i)
        if (right[i] - k[i] > a)
            a = right[i] - k[i];
    for (int i = 0; i < 4; ++i)
        right[i] = k[4 + i];
    return a;
}

int tc_text_width(const char *str, bool large)
{
    const uint8_t *s = (const uint8_t *)str;
    uint8_t right[4] = {0, 0, 0, 0};
    int w = 0, last = 0;
    for (; *s && *s != '\n'; ++s) {
        const uint8_t c = code(*s);
        if (c < 0x20)
            continue;
        if (large) {
            w += big_step(c, right);
            last = 0;
            for (int i = 0; i < 4; ++i)
                if (right[i] > last)
                    last = right[i];
        } else {
            w += small_adv[c];
        }
    }
    return w + last;
}

void tc_text(int x, int y, uint8_t color, const char *str, bool large)
{
    const uint8_t *s = (const uint8_t *)str;
    uint8_t right[4] = {0, 0, 0, 0};
    const int x0 = x;
    for (; *s; ++s) {
        const uint8_t c = code(*s);
        if (c == '\n') {
            x = x0;
            y += large ? 16 : 8;
            memset(right, 0, sizeof(right));
            continue;
        }
        if (c < 0x20)
            continue;
        const int sz = large ? 16 : 8, rows = large ? 16 : 9;
        if (large)
            x += big_step(c, right);
        if (c != 0x20) {
            const size_t at = (size_t)(c - 0x21) * sz * rows;
            const uint8_t *f = large ? big : small;
            const size_t fs = large ? big_size : small_size;
            if (at + (size_t)sz * rows <= fs)
                for (int r = 0; r < rows; ++r)
                    for (int k = 0; k < sz; ++k) {
                        const uint8_t v = f[at + r * sz + k];
                        if (v)
                            put(x + k, y + r, (uint8_t)(v * 3 + color - 1));
                    }
        }
        if (!large)
            x += small_adv[c];
    }
}

void tc_text_center(int cx, int y, uint8_t color, const char *s, bool large)
{
    tc_text(cx - tc_text_width(s, large) / 2, y, color, s, large);
}

/* 0x13204: rings round the picture behind */
void tc_box_back(int y, int x, int h, int w, int c)
{
    int col = c + 2;
    for (int r = 0; r < 5; ++r) {
        for (int i = r; i < w - r; ++i) {
            put(x + i, y + r, (uint8_t)col);
            put(x + i, y + h - 1 - r, (uint8_t)col);
        }
        for (int i = r; i < h - r; ++i) {
            put(x + r, y + i, (uint8_t)col);
            put(x + w - 1 - r, y + i, (uint8_t)col);
        }
        col += r < 2 ? -1 : 1;
    }
    for (int i = 5; i < h - 5; ++i)
        for (int k = 5; k < w - 5; ++k)
            if ((unsigned)(x + k) < GS_W && (unsigned)(y + i) < GS_H)
                gs_fb[(y + i) * GS_W + x + k] = tc_tac00[(y + i) * GS_W + x + k];
}

/* 0x36100: 8 rings of the style's colours, its fill within */
void tc_box(int y, int x, int h, int w, int style)
{
    const uint8_t *t = boxes + (style % 3) * 9;
    for (int r = 0; r < 8; ++r) {
        for (int i = r; i < w - r; ++i) {
            put(x + i, y + r, t[r]);
            put(x + i, y + h - 1 - r, t[r]);
        }
        for (int i = r; i < h - r; ++i) {
            put(x + r, y + i, t[r]);
            put(x + w - 1 - r, y + i, t[r]);
        }
    }
    for (int i = 8; i < h - 8; ++i)
        for (int k = 8; k < w - 8; ++k)
            put(x + k, y + i, t[8]);
}
