/*
 * audio.c - PCM from the sound formats of audio.h.
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stdlib.h>
#include <string.h>
#include "audio.h"

enum { PCM = 1, MS_ADPCM = 2, ALAW = 6, ULAW = 7, IMA_ADPCM = 0x11, GSM610 = 0x31 };
#define GSM_BLOCK 65u           /* Microsoft's: two frames */
#define NONE      0xffffffffu

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)((unsigned)v >> 8); }
static int16_t clip(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

/* ---------------------------------------------------------------- ADPCM */

/* Both: n bytes of a block in, its PCM out, the bytes of that */
static uint32_t ms_adpcm(const winn_audio *a, const uint8_t *in, uint32_t n, uint8_t *out)
{
    static const int16_t adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614,
                                       768, 614, 512, 409, 307, 230, 230, 230 };
    const unsigned ch = a->channels;
    struct { int32_t c1, c2, delta, s1, s2; } s[2];
    if (n < 7u * ch)
        return 0;
    for (unsigned c = 0; c < ch; c++) {
        const unsigned p = in[c] < 32u ? in[c] : 0u;
        s[c].c1 = a->coef[2u * p];
        s[c].c2 = a->coef[2u * p + 1u];
        s[c].delta = (int16_t)get16(in + ch + 2u * c);
        s[c].s1 = (int16_t)get16(in + 3u * ch + 2u * c);
        s[c].s2 = (int16_t)get16(in + 5u * ch + 2u * c);
    }
    uint8_t *o = out;
    for (unsigned c = 0; c < ch; c++, o += 2)
        put16(o, s[c].s2);
    for (unsigned c = 0; c < ch; c++, o += 2)
        put16(o, s[c].s1);
    unsigned c = 0;
    for (uint32_t i = 14u * ch; i < 2u * n; i++) {
        const unsigned nibble = i & 1u ? in[i >> 1] & 15u : in[i >> 1] >> 4;
        const int32_t predicted = (int32_t)((uint32_t)(s[c].s1 * s[c].c1) +
                                            (uint32_t)(s[c].s2 * s[c].c2)) >> 8;
        const int32_t v = clip(predicted + ((int32_t)nibble - (nibble & 8u ? 16 : 0)) * s[c].delta);
        s[c].s2 = s[c].s1;
        s[c].s1 = v;
        s[c].delta = adapt[nibble] * s[c].delta >> 8;
        if (s[c].delta < 16)
            s[c].delta = 16;
        if (s[c].delta > 0x7fffffff / 768)      /* only a broken file's */
            s[c].delta = 0x7fffffff / 768;
        put16(o, v);
        o += 2;
        c = ch - 1u - c;
    }
    return (uint32_t)(o - out);
}

static uint32_t ima_adpcm(const winn_audio *a, const uint8_t *in, uint32_t n, uint8_t *out)
{
    static const int16_t steps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
        73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408,
        449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
        2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
        9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
        32767 };
    static const int8_t moves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    const unsigned ch = a->channels;
    if (n < 4u * ch)
        return 0;
    const uint32_t groups = (n - 4u * ch) / (4u * ch);      /* of 8 samples a channel */
    for (unsigned c = 0; c < ch; c++) {
        int32_t v = (int16_t)get16(in + 4u * c), at = in[4u * c + 2u];
        if (at > 88)
            at = 88;
        uint8_t *o = out + 2u * c;
        put16(o, v);
        for (uint32_t g = 0; g < groups; g++) {
            uint32_t bits = get32(in + 4u * ch + 4u * (g * ch + c));
            for (unsigned k = 0; k < 8u; k++, bits >>= 4) {
                const int32_t step = steps[at];
                int32_t d = step >> 3;
                if (bits & 4u) d += step;
                if (bits & 2u) d += step >> 1;
                if (bits & 1u) d += step >> 2;
                v = clip(bits & 8u ? v - d : v + d);
                at += moves[bits & 7u];
                at = at < 0 ? 0 : at > 88 ? 88 : at;
                o += 2u * ch;
                put16(o, v);
            }
        }
    }
    return (1u + groups * 8u) * 2u * ch;
}

/* ---------------------------------------------------------------- A-law, u-law */

static int alaw(unsigned v)
{
    v ^= 0x55u;
    const unsigned segment = v >> 4 & 7u;
    int m = (int)((v & 15u) << 4) + 8;
    if (segment)
        m = (m + 0x100) << (segment - 1u);
    return v & 0x80u ? m : -m;
}

static int ulaw(unsigned v)
{
    v = ~v;
    const int m = ((((int)(v & 15u) << 3) + 0x84) << (v >> 4 & 7u)) - 0x84;
    return v & 0x80u ? -m : m;
}

/* ---------------------------------------------------------------- GSM 6.10 */

/* The decoder of ETSI's recommendation 06.10 with its arithmetic: 16 bits,
 * saturated, products rounded. */
typedef struct {
    int16_t dp[120];            /* the residual before the subframe */
    int16_t lar[2][8];          /* this frame's and the last one's */
    int16_t v[9];
    int16_t post;
    uint8_t which, lag;
} gsm_state;

static int16_t add(int32_t a, int32_t b) { return clip(a + b); }
static int16_t mult_r(int32_t a, int32_t b) { return clip((a * b + 16384) >> 15); }

static unsigned gsm_bits(const uint8_t *in, unsigned *at, unsigned n)
{
    const unsigned v = (in[*at >> 3] | (*at >> 3 < GSM_BLOCK - 1u ? (unsigned)in[(*at >> 3) + 1u] << 8 : 0u)) >> (*at & 7u);
    *at += n;
    return v & ((1u << n) - 1u);
}

static void gsm_residual(gsm_state *g, const uint8_t *in, unsigned *at, int16_t *out)
{
    static const int16_t gain[4] = { 3277, 11469, 21299, 32767 };
    static const int16_t fac[8] = { 18431, 20479, 22527, 24575, 26623, 28671, 30719, 32767 };
    const unsigned lag = gsm_bits(in, at, 7), b = gsm_bits(in, at, 2), grid = gsm_bits(in, at, 2);
    const int xmax = (int)gsm_bits(in, at, 6);
    if (lag >= 40u && lag <= 120u)
        g->lag = (uint8_t)lag;
    int exponent = xmax > 15 ? (xmax >> 3) - 1 : 0, mantissa = xmax - exponent * 8;
    if (!mantissa) {
        exponent = -4;
        mantissa = 7;
    } else {
        for (; mantissa <= 7; exponent--)
            mantissa = mantissa * 2 + 1;
        mantissa -= 8;
    }
    const int shift = 6 - exponent, half = shift ? 1 << (shift - 1) : 0;
    int16_t pulse[40];
    memset(pulse, 0, sizeof(pulse));
    for (unsigned k = 0; k < 13u; k++) {
        const int32_t x = ((int32_t)gsm_bits(in, at, 3) * 2 - 7) * 4096;
        pulse[grid + 3u * k] = (int16_t)(add(mult_r(fac[mantissa], x), half) >> shift);
    }
    for (int k = 0; k < 40; k++) {
        const int from = k - g->lag;
        out[k] = add(pulse[k], mult_r(gain[b], from < 0 ? g->dp[120 + from] : out[from]));
    }
    memmove(g->dp, g->dp + 40, 80 * sizeof(g->dp[0]));
    memcpy(g->dp + 80, out, 40 * sizeof(g->dp[0]));
}

static void gsm_frame(gsm_state *g, const uint8_t *in, unsigned *at, uint8_t *pcm)
{
    static const uint8_t width[8] = { 6, 6, 5, 5, 4, 4, 3, 3 };
    static const int16_t b[8] = { 0, 0, 2048, -2560, 94, -1792, -341, -1144 };
    static const int16_t inva[8] = { 13107, 13107, 13107, 13107, 19223, 17476, 31454, 29708 };
    static const uint8_t ends[4] = { 13, 27, 40, 160 };
    int16_t *const now = g->lar[g->which], *const last = g->lar[g->which ^ 1u];
    g->which ^= 1u;
    for (unsigned k = 0; k < 8u; k++) {
        const int32_t code = (int32_t)gsm_bits(in, at, width[k]) - (1 << (width[k] - 1u));
        const int16_t t = mult_r(inva[k], clip(code * 1024 - b[k] * 2));
        now[k] = add(t, t);
    }
    int16_t d[160];
    for (unsigned j = 0; j < 4u; j++)
        gsm_residual(g, in, at, d + 40u * j);
    unsigned n = 0;
    for (unsigned part = 0; part < 4u; part++) {
        int16_t r[8];
        for (unsigned k = 0; k < 8u; k++) {
            int32_t lar = part == 0 ? add(add(last[k] >> 2, now[k] >> 2), last[k] >> 1) :
                          part == 1 ? add(last[k] >> 1, now[k] >> 1) :
                          part == 2 ? add(add(last[k] >> 2, now[k] >> 2), now[k] >> 1) : now[k];
            const int minus = lar < 0;
            if (minus)
                lar = lar == -32768 ? 32767 : -lar;
            lar = lar < 11059 ? lar * 2 : lar < 20070 ? lar + 11059 : add(lar >> 2, 26112);
            r[k] = (int16_t)(minus ? -lar : lar);
        }
        for (; n < ends[part]; n++) {
            int16_t s = d[n];
            for (unsigned k = 8; k--;) {
                s = add(s, -mult_r(r[k], g->v[k]));
                g->v[k + 1u] = add(g->v[k], mult_r(r[k], s));
            }
            g->v[0] = s;
            g->post = add(s, mult_r(g->post, 28180));
            put16(pcm + 2u * n, add(g->post, g->post) & ~7);
        }
    }
}

/* ---------------------------------------------------------------- all */

int winn_audio_format(winn_audio *a, const uint8_t *f, unsigned n)
{
    memset(a, 0, sizeof(*a));
    a->have = NONE;
    if (n < 16u)
        return 0;
    a->tag = get16(f);
    a->channels = get16(f + 2);
    a->rate = get32(f + 4);
    a->block = get16(f + 12);
    const unsigned bits = get16(f + 14), ch = a->channels;
    if ((ch != 1u && ch != 2u) || a->rate < 4000u || a->rate > 48000u || !a->block)
        return 0;
    a->bits = 16;
    a->samples = 1;
    switch (a->tag) {
    case PCM:
        a->bits = (uint16_t)bits;
        if ((bits != 8u && bits != 16u) || a->block != ch * bits / 8u)
            return 0;
        break;
    case ALAW: case ULAW:
        if (bits != 8u || a->block != ch)
            return 0;
        break;
    case MS_ADPCM: {
        if (bits != 4u || a->block <= 7u * ch)
            return 0;
        a->samples = (a->block - 7u * ch) * 2u / ch + 2u;
        const unsigned count = n >= 22u ? get16(f + 20) : 0u;
        static const int16_t usual[14] = { 256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232 };
        memcpy(a->coef, usual, sizeof(usual));
        for (unsigned k = 0; k < 2u * count && k < 64u && 24u + 2u * k <= n; k++)
            a->coef[k] = (int16_t)get16(f + 22u + 2u * k);
        break;
    }
    case IMA_ADPCM:
        if (bits != 4u || a->block < 8u * ch || a->block % (4u * ch))
            return 0;
        a->samples = (a->block / (4u * ch) - 1u) * 8u + 1u;
        break;
    case GSM610:
        if (ch != 1u || a->block != GSM_BLOCK)
            return 0;
        a->samples = 320;
        break;
    default:
        return 0;
    }
    a->frame = ch * a->bits / 8u;
    return 1;
}

uint32_t winn_audio_size(const winn_audio *a, uint32_t bytes)
{
    const uint32_t whole = bytes / a->block, rest = bytes % a->block, ch = a->channels;
    uint32_t more = 0;                  /* samples of a last block that is short */
    if (a->tag == MS_ADPCM && rest >= 7u * ch)
        more = (rest - 7u * ch) * 2u / ch + 2u;
    if (a->tag == IMA_ADPCM && rest >= 4u * ch)
        more = (rest / (4u * ch) - 1u) * 8u + 1u;
    const uint64_t all = ((uint64_t)whole * a->samples + more) * a->frame;
    return all > 0x7fffffffu ? 0x7fffffffu - 0x7fffffffu % a->frame : (uint32_t)all;
}

uint32_t winn_audio_bytes(const winn_audio *a, uint32_t pcm)
{
    return pcm / a->frame / a->samples * a->block;
}

void winn_audio_forget(winn_audio *a) { a->have = NONE; }

void winn_audio_free(winn_audio *a)
{
    free(a->work);
    free(a->gsm);
    a->work = NULL;
    a->gsm = NULL;
    a->have = NONE;
}

int winn_audio_read(winn_audio *a, uint32_t bytes, uint32_t offset, void *to, unsigned n,
                    winn_audio_fetch fetch, void *context)
{
    if (a->tag == PCM)
        return fetch(context, offset, to, n);
    uint8_t *o = (uint8_t *)to;
    if (a->samples == 1u) {             /* a byte a sample: from the end, in place */
        const unsigned count = n / 2u;
        if (!fetch(context, offset / 2u, o, count))
            return 0;
        for (unsigned k = count; k--;)
            put16(o + 2u * k, a->tag == ALAW ? alaw(o[k]) : ulaw(o[k]));
        return 1;
    }
    const uint32_t size = a->samples * a->frame;
    if (!a->work && !(a->work = (uint8_t *)malloc(a->block + size)))
        return 0;
    if (a->tag == GSM610 && !a->gsm) {
        if (!(a->gsm = calloc(1, sizeof(gsm_state))))
            return 0;
        ((gsm_state *)a->gsm)->lag = 40;
    }
    uint8_t *const pcm = a->work + a->block;
    while (n) {
        const uint32_t block = offset / size, at = offset % size;
        if (block != a->have) {
            const uint32_t from = block * a->block;
            const uint32_t len = from >= bytes ? 0u : bytes - from < a->block ? bytes - from : a->block;
            const int next = block == a->have + 1u;     /* NONE: its start */
            a->have = NONE;
            if (!len || !fetch(context, from, a->work, len))
                return 0;
            if (a->tag == MS_ADPCM) {
                a->valid = ms_adpcm(a, a->work, len, pcm);
            } else if (a->tag == IMA_ADPCM) {
                a->valid = ima_adpcm(a, a->work, len, pcm);
            } else {
                gsm_state *const g = (gsm_state *)a->gsm;
                unsigned bit = 0;
                if (len < GSM_BLOCK)
                    return 0;
                if (!next) {
                    memset(g, 0, sizeof(*g));
                    g->lag = 40;
                }
                gsm_frame(g, a->work, &bit, pcm);
                gsm_frame(g, a->work, &bit, pcm + 320);
                a->valid = size;
            }
            a->have = block;
        }
        if (at >= a->valid)
            return 0;
        const unsigned take = a->valid - at < n ? a->valid - at : n;
        memcpy(o, pcm + at, take);
        o += take;
        offset += take;
        n -= take;
        if (n && a->valid < size)
            return 0;
    }
    return 1;
}
