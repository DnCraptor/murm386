/*
 * video.c - the codecs of video.h.
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stdlib.h>
#include <string.h>
#include "video.h"

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

enum { NONE, RAW, RLE8, CRAM, CINEPAK };

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t big16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t big24(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }
static uint32_t big32(const uint8_t *p) { return big16(p) << 16 | big16(p + 2); }

/* ---------------------------------------------------------------- the cube */

/* Bayer's matrix, as what is added to a colour's five steps of 256 */
static const uint8_t bayer[4][4] = {
    { 8, 136, 40, 168 }, { 200, 72, 232, 104 }, { 56, 184, 24, 152 }, { 248, 120, 216, 88 },
};

static uint8_t cube(unsigned r, unsigned g, unsigned b, unsigned t)     /* 0..255 each */
{
    return (uint8_t)(((r * 5u + t) >> 8) * 36u + ((g * 5u + t) >> 8) * 6u + ((b * 5u + t) >> 8));
}

static uint8_t cube555(unsigned v, unsigned t)
{
    const unsigned r = (v >> 10) & 31u, g = (v >> 5) & 31u, b = v & 31u;
    return cube(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2, t);
}

void winn_video_colour(unsigned index, uint8_t rgb[3])
{
    rgb[0] = (uint8_t)(index / 36u % 6u * 51u);
    rgb[1] = (uint8_t)(index / 6u % 6u * 51u);
    rgb[2] = (uint8_t)(index % 6u * 51u);
}

/* ---------------------------------------------------------------- DIBs, RLE8 */

static void raw(winn_video *v, const uint8_t *in, uint32_t n)
{
    const int w = v->width;
    const uint32_t sp = (uint32_t)((w * v->bits + 31) / 32) * 4u;
    for (int y = 0; y < v->height && (uint32_t)(y + 1) * sp <= n; y++) {
        const uint8_t *s = in + (uint32_t)y * sp, *t = bayer[y & 3];
        uint8_t *d = v->pixels + (size_t)(v->down ? v->height - 1 - y : y) * (size_t)v->pitch;
        if (v->bits == 8) {
            memcpy(d, s, (size_t)w);
        } else if (v->bits == 16) {
            for (int x = 0; x < w; x++) d[x] = cube555(get16(s + 2 * x), t[x & 3]);
        } else {
            const int step = v->bits / 8;
            for (int x = 0; x < w; x++, s += step) d[x] = cube(s[2], s[1], s[0], t[x & 3]);
        }
    }
}

static void rle8(winn_video *v, const uint8_t *in, uint32_t n)
{
    int x = 0, y = 0;
    const int w = v->width, h = v->height;
    uint32_t i = 0;
    while (i + 1u < n && y < h) {
        unsigned count = in[i], c = in[i + 1];
        uint8_t *row = v->pixels + (size_t)y * (size_t)v->pitch;
        i += 2;
        if (count) {
            while (count-- && x < w) row[x++] = (uint8_t)c;
        } else if (c == 0) {
            x = 0; y++;
        } else if (c == 1) {
            break;
        } else if (c == 2) {
            if (i + 1u >= n) break;
            x += in[i]; y += in[i + 1];
            i += 2;
        } else {
            for (unsigned k = 0; k < c && i < n; k++, i++)
                if (x < w) row[x++] = in[i];
            i += c & 1u;
        }
    }
}

/* ---------------------------------------------------------------- Video 1 */

/* 4x4 blocks, bottom up, left to right; a block skipped keeps the frame's
 * before */
static void cram(winn_video *v, const uint8_t *in, uint32_t n)
{
    const int bw = v->width / 4, bh = v->height / 4, wide = v->bits == 16;
    uint32_t i = 0, skip = 0;
    int total = bw * bh;
    for (int by = 0; by < bh; by++) {
        for (int bx = 0; bx < bw; bx++, total--) {
            if (skip) { skip--; continue; }
            if (i + 2u > n) return;
            const unsigned a = in[i], b = in[i + 1];
            i += 2;
            if (!a && !b && !total) return;
            if ((b & 0xfcu) == 0x84u) {
                skip = ((b - 0x84u) << 8) + a;
                if (skip) skip--;
                continue;
            }
            uint16_t colors[8];
            unsigned flags = b << 8 | a, kind;      /* 1: one colour, 2: two, 8: eight */
            if (wide) {
                if (b < 0x80u) {
                    if (i + 4u > n) return;
                    colors[0] = get16(in + i); colors[1] = get16(in + i + 2); i += 4;
                    kind = 2;
                    if (colors[0] & 0x8000u) {
                        if (i + 12u > n) return;
                        for (int k = 2; k < 8; k++, i += 2) colors[k] = get16(in + i);
                        kind = 8;
                    }
                } else {
                    colors[0] = (uint16_t)flags;
                    kind = 1;
                }
            } else {
                if (b < 0x80u) {
                    if (i + 2u > n) return;
                    colors[0] = in[i]; colors[1] = in[i + 1]; i += 2;
                    kind = 2;
                } else if (b >= 0x90u) {
                    if (i + 8u > n) return;
                    for (int k = 0; k < 8; k++) colors[k] = in[i + k];
                    i += 8;
                    kind = 8;
                } else {
                    colors[0] = (uint16_t)a;
                    kind = 1;
                }
            }
            for (int py = 0; py < 4; py++) {
                const int y = by * 4 + py;
                for (int px = 0; px < 4; px++, flags >>= 1) {
                    const unsigned c = kind == 1 ? colors[0] :
                                       kind == 2 ? colors[(flags & 1u) ^ 1u] :
                                       colors[((py & 2) << 1) + (px & 2) + ((flags & 1u) ^ 1u)];
                    const int x = bx * 4 + px;
                    if (wide)
                        v->wide[(size_t)y * (size_t)v->width + (size_t)x] = (uint16_t)(c & 0x7fffu);
                    else
                        v->pixels[(size_t)y * (size_t)v->pitch + (size_t)x] = (uint8_t)c;
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- Cinepak */

/* A frame's strips, one below the other, each of 4x4 blocks from two
 * codebooks of 2x2 pixels: V1's drawn twice as large, V4's four a block.
 * The books keep what a block gets, dithered already. */
typedef struct {
    uint32_t v1[256][4];        /* rows of four pixels */
    uint16_t v4[256][2];        /* of two */
} codebooks;

static unsigned byte(int v) { return v < 0 ? 0u : v > 255 ? 255u : (unsigned)v; }

static void cinepak_book(const winn_video *v, codebooks *c, unsigned id, const uint8_t *in,
                         const uint8_t *end)
{
    const unsigned size = id & 4u ? 4u : 6u;        /* Y of 2x2 pixels; U, V */
    uint32_t flags = 0;
    for (unsigned i = 0; i < 256u; i++, flags <<= 1) {
        if (id & 1u) {                              /* only some of the entries */
            if (!(i & 31u)) {
                if (end - in < 4) return;
                flags = big32(in);
                in += 4;
            }
            if (!(flags & 0x80000000u)) continue;
        }
        if ((unsigned)(end - in) < size) return;
        const int cu = size == 6u ? (int8_t)in[4] : 0, cv = size == 6u ? (int8_t)in[5] : 0;
        uint8_t *const v1 = (uint8_t *)c->v1[i], *const v4 = (uint8_t *)c->v4[i];
        for (unsigned k = 0; k < 4u; k++) {
            const unsigned y = k >> 1, x = k & 1u;
            const int l = in[k];
            const unsigned r = byte(l + 2 * cv), g = byte(l - cu / 2 - cv), b = byte(l + 2 * cu);
            const int own = v->bits == 8;           /* the movie's palette: an index */
            if (id & 2u) {
                for (unsigned q = 0; q < 4u; q++) {
                    const unsigned yy = 2u * y + (q >> 1), xx = 2u * x + (q & 1u);
                    v1[4u * yy + xx] = own ? (uint8_t)l : cube(r, g, b, bayer[yy][xx]);
                }
            } else {
                v4[k] = own ? (uint8_t)l : cube(r, g, b, bayer[y][x]);
            }
        }
        in += size;
    }
}

static void cinepak_blocks(winn_video *v, const codebooks *c, unsigned id, const uint8_t *in,
                           const uint8_t *end, int x1, int y1, int x2, int y2)
{
    uint32_t flags = 0;
    unsigned left = 0;
#define BIT(into) do { \
        if (!left) { \
            if (end - in < 4) return; \
            flags = big32(in); \
            in += 4; \
            left = 32; \
        } \
        into = flags >> 31; \
        flags <<= 1; \
        left--; \
    } while (0)
    for (int y = y1; y < y2; y += 4) {
        uint32_t *rows[4];                  /* from the top; none below the picture */
        for (int k = 0; k < 4; k++)
            rows[k] = y + k < v->height ?
                      (uint32_t *)(void *)(v->pixels + (size_t)(v->height - 1 - y - k) *
                                                       (size_t)v->pitch) : NULL;
        for (int x = x1; x < x2; x += 4) {
            unsigned coded = 1, four = 0;
            if (id & 1u) BIT(coded);
            if (!coded) continue;
            if (!(id & 2u)) BIT(four);
            if (end - in < (four ? 4 : 1)) return;
            if (four) {
                for (int k = 0; k < 4 && rows[k]; k++)
                    rows[k][x >> 2] = c->v4[in[k & 2]][k & 1] |
                                      (uint32_t)c->v4[in[(k & 2) + 1]][k & 1] << 16;
                in += 4;
            } else {
                for (int k = 0; k < 4 && rows[k]; k++)
                    rows[k][x >> 2] = c->v1[*in][k];
                in++;
            }
        }
    }
#undef BIT
}

static void cinepak(winn_video *v, const uint8_t *in, uint32_t n)
{
    if (n < 10u) return;
    const uint8_t *const end = in + n;
    const unsigned separate = in[0] & 1u;           /* each strip starts from its own books */
    unsigned strips = big16(in + 8);
    if (strips > WINN_VIDEO_STRIPS) strips = WINN_VIDEO_STRIPS;
    in += 10;
    int top = 0;
    for (unsigned s = 0; s < strips && end - in >= 12; s++) {
        uint32_t size = big24(in + 1);
        if (size < 12u) return;
        if (size > (uint32_t)(end - in)) size = (uint32_t)(end - in);
        int y1 = (int)big16(in + 4), x1 = (int)big16(in + 6);
        int y2 = (int)big16(in + 8), x2 = (int)big16(in + 10);
        if (!y1) {                                  /* below the one before */
            y1 = top;
            y2 += top;
        }
        top = y2;
        x1 &= ~3;
        if (x2 > v->pitch) x2 = v->pitch;
        if (y2 > v->height) y2 = v->height;
        codebooks *c = (codebooks *)v->books[s];
        if (!c && !(c = (codebooks *)(v->books[s] = calloc(1, sizeof(codebooks))))) return;
        if (s && !separate) memcpy(c, v->books[s - 1u], sizeof(*c));
        const uint8_t *p = in + 12, *const stop = in + size;
        while (stop - p >= 4) {
            const unsigned id = p[0];
            uint32_t len = big24(p + 1);
            if (len < 4u) break;
            if (len > (uint32_t)(stop - p)) len = (uint32_t)(stop - p);
            if ((id & 0xf8u) == 0x20u)
                cinepak_book(v, c, id, p + 4, p + len);
            else if (id >= 0x30u && id <= 0x32u)
                cinepak_blocks(v, c, id, p + 4, p + len, x1, y1, x2, y2);
            p += len;
        }
        in += size;
    }
}

/* ---------------------------------------------------------------- all */

int winn_video_format(winn_video *v, uint32_t comp, int width, int height, int bits)
{
    memset(v, 0, sizeof(*v));
    v->width = width;
    v->height = height < 0 ? -height : height;
    v->down = height < 0;
    v->bits = bits;
    v->pitch = (width + 3) & ~3;
    switch (comp) {
    case 0: case FOURCC('D', 'I', 'B', ' '): case FOURCC('R', 'G', 'B', ' '):
        if (bits == 8 || bits == 16 || bits == 24 || bits == 32) v->codec = RAW;
        break;
    case 1: case FOURCC('R', 'L', 'E', ' '): case FOURCC('m', 'r', 'l', 'e'):
    case FOURCC('M', 'R', 'L', 'E'): case FOURCC('R', 'L', 'E', '8'):
        if (bits == 8) v->codec = RLE8;
        break;
    case FOURCC('C', 'R', 'A', 'M'): case FOURCC('c', 'r', 'a', 'm'):
    case FOURCC('M', 'S', 'V', 'C'): case FOURCC('m', 's', 'v', 'c'):
    case FOURCC('W', 'H', 'A', 'M'): case FOURCC('w', 'h', 'a', 'm'):
        if (bits == 8 || bits == 16) v->codec = CRAM;
        break;
    case FOURCC('c', 'v', 'i', 'd'): case FOURCC('C', 'V', 'I', 'D'):
        v->codec = CINEPAK;
        break;
    }
    return v->codec != NONE;
}

int winn_video_start(winn_video *v)
{
    v->pixels = (uint8_t *)calloc((size_t)v->pitch * (size_t)v->height, 1);
    if (v->codec == CRAM && v->bits == 16)
        v->wide = (uint16_t *)calloc((size_t)v->width * (size_t)v->height, 2);
    return v->pixels && (v->wide || !(v->codec == CRAM && v->bits == 16));
}

void winn_video_frame(winn_video *v, const uint8_t *data, uint32_t n)
{
    switch (v->codec) {
    case RAW: raw(v, data, n); break;
    case RLE8: rle8(v, data, n); break;
    case CRAM: cram(v, data, n); break;
    case CINEPAK: cinepak(v, data, n); break;
    }
}

void winn_video_shown(winn_video *v)
{
    if (!v->wide) return;
    for (int y = 0; y < v->height; y++) {
        const uint16_t *s = v->wide + (size_t)y * (size_t)v->width;
        uint8_t *d = v->pixels + (size_t)y * (size_t)v->pitch;
        for (int x = 0; x < v->width; x++) d[x] = cube555(s[x], bayer[y & 3][x & 3]);
    }
}

void winn_video_free(winn_video *v)
{
    for (unsigned i = 0; i < WINN_VIDEO_STRIPS; i++) free(v->books[i]);
    free(v->pixels);
    free(v->wide);
    memset(v, 0, sizeof(*v));
}
