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
 * the outline). The small font's outlines overlap: its glyphs advance by
 * their width - 1, a space by 5; the big font's by their width. The Russian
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

/* the sum of the advances, as the original centres text by it */
int gs_text_width(const gs_font *font, const char *s)
{
    int w = 0;
    for (; *s; ++s) {
        const int idx = (uint8_t)*s - 33;
        w += (idx < 0 || idx >= font->count) ? font->space : glyph_width(font, idx) + font->adv;
    }
    return w;
}

void gs_draw_text(const gs_font *font, int x, int y, uint8_t color, const char *s)
{
    for (; *s; ++s) {
        const int idx = (uint8_t)*s - 33;
        if (idx < 0 || idx >= font->count) {
            x += font->space;
            continue;
        }
        const uint8_t *g = font->data + idx * font->w * font->h;
        const int gw = glyph_width(font, idx);
        for (int gy = 0; gy < font->h; ++gy) {
            const int py = y + gy;
            if ((unsigned)py >= GS_H)
                continue;
            for (int gx = 0; gx < gw; ++gx) {
                const uint8_t v = g[gy * font->w + gx];
                const int px = x + gx;
                if (v && (unsigned)px < GS_W)
                    gs_fb[py * GS_W + px] = (uint8_t)(color + v);
            }
        }
        x += gw + font->adv;
    }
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
