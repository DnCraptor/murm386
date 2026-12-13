/* Unicode font lookup adapted from rh1tech/frank-dev src/video/vid.c
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "text_overlay.h"
#if PICO_RP2350 && !defined(MURM_EXT_SLAVE)
#include "frank_text.h"
#include <string.h>
#include "unicode_font.inc"

/* 0: incomplete, 1: code point, 2: replacement + retry this byte. */
int frank_utf_feed(FrankUtf8 *u,uint8_t b,uint32_t *cp)
{
    if(u->left) {
        if((b&0xc0)!=0x80){u->left=0;*cp=0xfffd;return 2;}
        u->value=(u->value<<6)|(b&63u);
        if(--u->left)return 0;
        uint32_t c=u->value;
        *cp=c<u->min || c>0x10ffff || (c>=0xd800 && c<=0xdfff)?0xfffd:c;
        return 1;
    }
    if(b<0x80){*cp=b;return 1;}
    if(b>=0xc2 && b<=0xdf){u->left=1;u->value=b&31u;u->min=0x80;return 0;}
    if(b>=0xe0 && b<=0xef){u->left=2;u->value=b&15u;u->min=0x800;return 0;}
    if(b>=0xf0 && b<=0xf4){u->left=3;u->value=b&7u;u->min=0x10000;return 0;}
    *cp=0xfffd;return 1;
}

/* A malformed continuation byte is not consumed; the next call retries
 * it, just as the console's incremental decoder does. */
uint32_t frank_text_next_utf8(const char **s)
{
    FrankUtf8 u={0};uint32_t cp;
    while(**s){
        int r=frank_utf_feed(&u,(uint8_t)**s,&cp);
        if(r!=2)++*s;
        if(r)return cp;
    }
    return u.left?0xfffdu:0;
}

static unsigned glyph_index(uint32_t cp)
{
    unsigned lo = 0, hi = sizeof unicode_map / sizeof unicode_map[0];
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (cp < unicode_map[mid].first) hi = mid;
        else if (cp > unicode_map[mid].last) lo = mid + 1;
        else return unicode_map[mid].glyph + cp - unicode_map[mid].first;
    }
    return 0; /* U+FFFD */
}

const uint8_t *frank_unicode_rows(uint32_t cp)
{
    return unicode_bits[glyph_index(cp)];
}

FrankOverlay frank_overlay;
static unsigned used, blocks;

/* One SRAM copy shared by VGA, PIO HDMI and both HSTX outputs.
 * Do not call XIP code or read flash font tables from this path. */
__attribute__((section(".time_critical.frank_overlay_bits"),noinline))
int frank_overlay_bits(unsigned cell, uint8_t ch, unsigned line, unsigned height)
{
    unsigned i = cell - __atomic_load_n(&frank_overlay.base, __ATOMIC_RELAXED);
    uint8_t *p = frank_tag_ptr(i);
    if (!p) return -1;
    unsigned tag = __atomic_load_n(p, __ATOMIC_ACQUIRE);
    if (!tag) return -1;
    const uint8_t *rows;
    if (tag >= 128) {
        if (ch != tag && ch != '?') return -1;
        rows = font_8x16 + tag * 16u;
    } else {
        if (frank_overlay.oem[tag-1] != ch) return -1;
        rows = frank_overlay.rows[tag-1];
    }
    if (height == 8)
        return rows[2*line] | rows[2*line+1];
    return rows[height == 16 ? line : line * 16u / height];
}

void frank_overlay_reset(void)
{
    memset(&frank_overlay.block, 0, sizeof frank_overlay.block);
    memset(&frank_overlay.tag, 0, sizeof frank_overlay.tag);
    blocks = 0;
    used = 0;
}

/* The ROM font is already resident for OSD. Only 80h..EFh match
 * CP866 reliably. In particular, Ё/ё at F0h/F1h need the new font. */
static unsigned tag_for(uint32_t cp, uint8_t oem)
{
    if (cp < 128) return 0;
    if (cp >= 0x410 && cp <= 0x43f) return cp - 0x410 + 0x80;
    if (cp >= 0x440 && cp <= 0x44f) return cp - 0x440 + 0xe0;
    if (oem >= 0xb0 && oem <= 0xdf) return oem;

    unsigned glyph = glyph_index(cp), i;
    FrankOverlay *m = &frank_overlay;
    for (i = 0; i < used; ++i)
        if (m->glyph[i] == glyph && m->oem[i] == oem) return i+1;
    if (used < FRANK_TEXT_SLOTS) ++used;
    else {
        /* A full cache may only recycle invisible entries. */
        uint32_t live[(FRANK_TEXT_SLOTS+31)/32] = {0};
        for (unsigned j = 0; j < blocks * 32u; ++j) {
            unsigned t = m->tag[j>>5][j&31] - 1u;
            if (t < FRANK_TEXT_SLOTS) live[t/32] |= 1u << (t%32);
        }
        for (i = 0; i < used; ++i)
            if (!(live[i/32] & (1u << (i%32)))) break;
        if (i == used) return 0;
    }
    memcpy(m->rows[i], unicode_bits[glyph], 16);
    m->glyph[i] = glyph;
    m->oem[i] = oem;
    return i+1;
}

/* Reserve space only for groups with Unicode output. All 80x25 cells
 * fit, and tall pages can use the same storage anywhere on the page.
 * Core 0 owns allocation. Recycle only groups emptied by DOS writes. */
static void put_tag(unsigned i, uint8_t value)
{
    uint8_t *p = frank_tag_ptr(i);
    if (!p) {
        if (!value) return;
        FrankOverlay *m = &frank_overlay;
        unsigned b;
        if (blocks < FRANK_TAG_BLOCKS) b = ++blocks;
        else {
            static const uint8_t empty[32];
            unsigned j;
            for (j = 0; j < sizeof m->block; ++j) {
                b = m->block[j];
                if (b && !memcmp(m->tag[b-1], empty, 32)) break;
            }
            if (j == sizeof m->block) return;
            __atomic_store_n(&m->block[j], 0, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&m->block[i>>5], b, __ATOMIC_RELEASE);
        p = &m->tag[b-1][i&31];
    }
    __atomic_store_n(p, value, __ATOMIC_RELEASE);
}

void frank_overlay_span(unsigned base, unsigned offset, unsigned n, uint32_t cp, uint8_t oem)
{
    if (offset >= FRANK_TEXT_CELLS || n > FRANK_TEXT_CELLS - offset) return;
    if (base != frank_overlay.base) {
        frank_overlay_reset();
        __atomic_store_n(&frank_overlay.base, base, __ATOMIC_RELEASE);
    }
    unsigned tag = tag_for(cp, oem);
    for (unsigned i = 0; i < n; ++i)
        put_tag(offset+i, tag);
}

/* Called after the BIOS finishes copying one disjoint row, including
 * DOS scrolls after exit. Arguments are B000/B800 physical addresses. */
void frank_overlay_copy(uint32_t dst, uint32_t src, unsigned bytes)
{
    if (!blocks) return;
    unsigned d = ((dst & 0x7fffu) >> 1) - frank_overlay.base;
    unsigned s = ((src & 0x7fffu) >> 1) - frank_overlay.base;
    unsigned n = bytes >> 1;
    if (d >= FRANK_TEXT_CELLS || s >= FRANK_TEXT_CELLS ||
        n > FRANK_TEXT_CELLS - d || n > FRANK_TEXT_CELLS - s) return;
    for (unsigned i = 0; i < n; ++i) {
        uint8_t *p = frank_tag_ptr(s+i);
        put_tag(d+i, p ? *p : 0);
    }
}
#endif
