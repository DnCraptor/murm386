/*
 * Native GEOSCAPE: the original game's resource formats.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t gs_fb[GS_W * GS_H];
int16_t gs_sin[2881], gs_cos[2881];

void *gs_load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        n = ftell(f);
    uint8_t *p = NULL;
    if (n > 0 && fseek(f, 0, SEEK_SET) == 0) {
        p = malloc((size_t)n + 1);
        if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
            free(p);
            p = NULL;
        }
    }
    fclose(f);
    if (!p)
        return NULL;
    p[n] = 0;
    if (size)
        *size = (size_t)n;
    return p;
}

bool gs_read_file(const char *path, long offset, void *dst, size_t size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    bool ok = fseek(f, offset, SEEK_SET) == 0 && fread(dst, 1, size, f) == size;
    fclose(f);
    return ok;
}

/* GEODATA/PALETTES.DAT: 5 palettes of 256 RGB triplets (6-bit) + 6 bytes. */
bool gs_load_palette(int index, uint8_t *rgb6)
{
    return gs_read_file("GEODATA/PALETTES.DAT", (long)index * 774, rgb6, 768);
}

/* GEODATA/BACKPALS.DAT: 8 sets of 16 colours for 224..239, the windows'
 * picture in one tint or another. */
bool gs_load_backpal(int index, uint8_t *rgb6)
{
    return gs_read_file("GEODATA/BACKPALS.DAT", (long)index * 48, rgb6 + 224 * 3, 48);
}

/* *.SCR: a raw 320x200 picture. */
bool gs_load_scr(const char *path, uint8_t *dst)
{
    return gs_read_file(path, 0, dst, GS_W * GS_H);
}

/* GEODATA/SINE.DAT, COS.DAT: 2881 int16, Q10, index = angle in 1/8 degree. */
bool gs_load_trig(void)
{
    return gs_read_file("GEODATA/SINE.DAT", 0, gs_sin, sizeof(gs_sin)) &&
           gs_read_file("GEODATA/COS.DAT", 0, gs_cos, sizeof(gs_cos));
}

/*
 * BIGLETS.DAT (16x16) and SMALLSET.DAT (8x9): glyphs from '!' on, a byte a
 * pixel, 0 transparent, else added to the text's colour (1 the face, 4 and 5
 * the outline). Their advances are the original's (below); without its
 * data a small glyph advances by its width - 1 (the outlines overlap), a
 * space by 5, a big one by its width. The Russian
 * release keeps its Cyrillic letters on the Latin codes of the same keys
 * (JCUKEN on QWERTY), so text is drawn byte for byte.
 */
bool gs_load_font(gs_font *font, const char *path, int w, int h, int space, int adv)
{
    size_t size = 0;
    font->data = gs_load_file(path, &size);
    font->w = w;
    font->h = h;
    font->space = space;
    font->adv = adv;
    font->count = font->data ? (int)(size / (size_t)(w * h)) : 0;
    font->advance = font->kern = NULL;
    return font->data != NULL;
}

static int glyph_width(const gs_font *font, int index)
{
    const uint8_t *g = font->data + index * font->w * font->h;
    int width = 0;
    for (int y = 0; y < font->h; ++y)
        for (int x = font->w - 1; x >= width; --x)
            if (g[y * font->w + x]) {
                width = x + 1;
                break;
            }
    return width;
}

/*
 * The original's text (0x38680) draws a code at a time: 0xE1 as 0x9E, codes
 * below the space not drawn, a line feed back to the line's start 8 rows
 * down (small) or 16 (big). The small font (0x38b60) advances by its table
 * (0x67c30); the big one (0x38bc0) is kerned: 4 bands of the glyph, each
 * with its left (how far it lets the one before come over) and right
 * (where it ends), the glyph moved on by the most any band of the one
 * before reaches past its own band's left, never back. A text's width
 * (0x38c9e, 0x38e30 and the layout's 0x38877) is the small font's
 * advances, the big font's moves and the last glyph's furthest right.
 */
static int code_of(const char *s)
{
    const int c = (uint8_t)*s;
    return c == 0xe1 ? 0x9e : c;
}

static int kern_step(const gs_font *font, int c, uint8_t right[4])
{
    const uint8_t *k = font->kern + (c - 0x20) * 8;
    int d = 0;
    for (int b = 0; b < 4; ++b)
        if (right[b] - k[b] > d)
            d = right[b] - k[b];
    int end = 0;
    for (int b = 0; b < 4; ++b) {
        right[b] = k[4 + b];
        if (right[b] > end)
            end = right[b];
    }
    return d << 8 | end;
}

static int advance(const gs_font *font, int c)
{
    if (font->advance)
        return font->advance[c];
    const int idx = c - 33;
    return (idx < 0 || idx >= font->count) ? font->space : glyph_width(font, idx) + font->adv;
}

int gs_text_width(const gs_font *font, const char *s)
{
    int w = 0, end = 0;
    uint8_t right[4] = {0, 0, 0, 0};
    for (; *s; ++s) {
        const int c = code_of(s);
        if (c < 0x20)
            continue;
        if (font->kern) {
            const int k = kern_step(font, c, right);
            w += k >> 8;
            end = k & 0xff;
        } else {
            w += advance(font, c);
        }
    }
    return w + end;
}

void gs_draw_text(const gs_font *font, int x, int y, uint8_t color, const char *s)
{
    const int x0 = x;
    uint8_t right[4] = {0, 0, 0, 0};
    for (; *s; ++s) {
        const int c = code_of(s);
        if (c == '\n') {
            x = x0;
            y += font->kern ? 16 : 8;
            memset(right, 0, sizeof(right));
            continue;
        }
        if (c < 0x20)
            continue;
        int step;
        if (font->kern) {
            x += kern_step(font, c, right) >> 8;
            step = 0;
        } else {
            step = advance(font, c);
        }
        const int idx = c - 33;
        if (idx >= 0 && idx < font->count) {
            const uint8_t *g = font->data + idx * font->w * font->h;
            for (int gy = 0; gy < font->h; ++gy) {
                const int py = y + gy;
                if ((unsigned)py >= GS_H)
                    continue;
                for (int gx = 0; gx < font->w; ++gx) {
                    const uint8_t v = g[gy * font->w + gx];
                    const int px = x + gx;
                    if (v && (unsigned)px < GS_W)
                        gs_fb[py * GS_W + px] = (uint8_t)(color + v);
                }
            }
        }
        x += step;
    }
}

/* the original's metrics, read once from its data (gs_font's advance, kern) */
void gs_font_metrics(void)
{
    static uint8_t small_advance[256], big_kern[(256 - 0x20) * 8];
    if (gs_org_read(0x67c30, small_advance, sizeof(small_advance)))
        gs_small.advance = small_advance;
    if (gs_org_read(0x67cd1, big_kern, sizeof(big_kern)))
        gs_big.kern = big_kern;
}

/* GEODATA/ENGLISH*.DAT: NUL-separated strings. */
bool gs_load_strings(gs_strings *t, const char *path)
{
    size_t size = 0;
    t->data = gs_load_file(path, &size);
    t->str = NULL;
    t->count = 0;
    if (!t->data)
        return false;
    int n = 1;
    for (size_t i = 0; i + 1 < size; ++i)
        if (!t->data[i])
            ++n;
    t->str = malloc(sizeof(*t->str) * (size_t)n);
    if (!t->str)
        return false;
    t->str[t->count++] = t->data;
    for (size_t i = 0; i + 1 < size; ++i)
        if (!t->data[i])
            t->str[t->count++] = t->data + i + 1;
    return true;
}

const char *gs_str(const gs_strings *t, int index)
{
    return index >= 0 && index < t->count ? t->str[index] : "";
}

/* integer square root */
int gs_isqrt(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (int)r;
}

/* arcsine on the game's own sine table: Q10 -> X-COM units, -720..720 */
int gs_asin(int s)
{
    const int neg = s < 0;
    if (neg)
        s = -s;
    if (s >= 1024)
        return neg ? -720 : 720;
    int lo = 0, hi = 720;
    while (lo < hi) {
        const int mid = (lo + hi) >> 1;
        if (gs_sin[mid] < s)
            lo = mid + 1;
        else
            hi = mid;
    }
    return neg ? -lo : lo;
}

/* atan2 on the sine/cosine tables: the angle whose direction is (x, y) */
int gs_atan2(int y, int x)
{
    if (!x && !y)
        return 0;
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    /* the first octant's angle a, tan(a) = min/max: largest a with
     * sin(a) * max <= cos(a) * min */
    const int64_t mn = ax < ay ? ax : ay, mx = ax < ay ? ay : ax;
    int lo = 0, hi = 360;
    while (lo < hi) {
        const int mid = (lo + hi + 1) >> 1;
        if ((int64_t)gs_sin[mid] * mx <= (int64_t)gs_cos[mid] * mn)
            lo = mid;
        else
            hi = mid - 1;
    }
    int a = ax >= ay ? lo : 720 - lo;
    if (x < 0)
        a = 1440 - a;
    if (y < 0)
        a = 2880 - a;
    return gs_wrap(a);
}
