/*
 * frank-dev — BBC BASIC's screen: the hardware half of PicoBB's VDU drivers
 * (third_party/bbcbasic/src/vducmd.c calls these, vducmd.h lists them).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Two screens. MODE 127, the one a program starts in, is frank-dev's text
 * screen (80x30 cells in the screen's font, UTF-8, what it prints stays on
 * the user screen afterwards); graphics there are ignored, as in MODE 7 on a
 * BBC Micro. MODE 0..20 draw on a 640x480 picture of 8 bits a pixel
 * (fk_gfx_open), a pixel of the mode a block of xs by ys of them, with the
 * BBC Micro's modes in their old sizes in a black border and the rest
 * filling the screen. A pixel's byte is its logical colour; the palette makes
 * it a colour.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#include "bbccon.h"
#include "vducmd.h"

#define SW 640
#define SH 480
#define TEXT_MODE 127           /* MODE n is masked to 0..127 */

/* the code point vducmd's showchr is showing (UTF-8 put together there) */
int frank_vdu_cp;

static const MODE modes[] = {
    /* ncbt gcol grow tcol trow vmgn hmgn nppb nbpl yshf thgt */
    {1, 640, 256, 80, 32, 112, 0, 0, 0, 0, 8},      /* 0 */
    {2, 320, 256, 40, 32, 112, 0, 0, 0, 0, 8},      /* 1 */
    {4, 160, 256, 20, 32, 112, 0, 0, 0, 0, 8},      /* 2 */
    {1, 640, 225, 80, 25, 15, 0, 0, 0, 1, 9},       /* 3 */
    {1, 320, 256, 40, 32, 112, 0, 0, 0, 0, 8},      /* 4 */
    {2, 160, 256, 20, 32, 112, 0, 0, 0, 0, 8},      /* 5 */
    {1, 320, 225, 40, 25, 15, 0, 0, 0, 1, 9},       /* 6 */
    {4, 320, 225, 40, 25, 15, 0, 0, 0, 1, 9},       /* 7: no teletext, 16 colours */
    {1, 640, 480, 80, 30, 0, 0, 0, 0, 0, 16},       /* 8 */
    {2, 320, 480, 40, 30, 0, 0, 0, 0, 0, 16},       /* 9 */
    {4, 160, 480, 20, 30, 0, 0, 0, 0, 0, 16},       /* 10 */
    {1, 640, 450, 80, 25, 15, 0, 0, 0, 0, 18},      /* 11 */
    {1, 320, 480, 40, 30, 0, 0, 0, 0, 0, 16},       /* 12 */
    {2, 160, 480, 20, 30, 0, 0, 0, 0, 0, 16},       /* 13 */
    {1, 320, 450, 40, 25, 15, 0, 0, 0, 0, 18},      /* 14 */
    {4, 320, 240, 40, 30, 0, 0, 0, 0, 1, 8},        /* 15 */
    {4, 640, 480, 80, 30, 0, 0, 0, 0, 0, 16},       /* 16: 640x480, 16 colours */
    {8, 640, 480, 80, 30, 0, 0, 0, 0, 0, 16},       /* 17: 640x480, 256 colours */
    {8, 320, 240, 40, 30, 0, 0, 0, 0, 1, 8},        /* 18: 320x240, 256 colours */
    {4, 320, 240, 40, 15, 0, 0, 0, 0, 1, 16},       /* 19: 320x240, 16 colours, big text */
    {8, 640, 240, 80, 15, 0, 0, 0, 0, 1, 16},       /* 20: 640x240, 256 colours */
};
#define NMODES (int)(sizeof modes / sizeof modes[0])

static MODE textmode;                /* the text screen, as a mode */
static const MODE *pm;
static bool gfx;                     /* on the picture (not the text screen) */
static uint8_t *fb;
static int pitch, xs = 1, ys = 1, ox, oy;
static uint8_t cmask = 15;
static unsigned pal[256];            /* 0xRRGGBB */

/* the BBC's colours (BBC BASIC for Windows'), and its 2- and 4-colour modes' */
static const unsigned defpal[16] = {0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080,
                                    0x008080, 0xC0C0C0, 0x808080, 0xFF0000, 0x00FF00, 0xFFFF00,
                                    0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF};
/* the BBC's colour numbers as the text screen's (CGA order) */
static const uint8_t bbc2cga[16] = {0, 4, 2, 6, 1, 5, 3, 7, 8, 12, 10, 14, 9, 13, 11, 15};

/* ---- the text screen: cells kept here too (read back, scrolled in a window) ---- */

static uint32_t *cells;              /* code point | attr << 24 */
static int tcols, trows;

static int tattr(void) { return bbc2cga[txtbak & 15] << 4 | bbc2cga[txtfor & 15]; }

static void tput(int x, int y, uint32_t cp, int attr) {
    if (x < 0 || y < 0 || x >= tcols || y >= trows) return;
    cells[y * tcols + x] = (cp & 0xFFFFFF) | (uint32_t)attr << 24;
    fk_text_put(x, y, cp, attr);
}

static void tredraw(int l, int t, int r, int b) {
    for (int y = t; y <= b; y++)
        for (int x = l; x <= r; x++) {
            const uint32_t c = cells[y * tcols + x];
            fk_text_put(x, y, c & 0xFFFFFF, (int)(c >> 24));
        }
}

/* ---- the picture ---- */

static inline uint8_t *pix(int x, int y) { return fb + (oy + y * ys) * pitch + ox + x * xs; }

static inline uint8_t op(int o, uint8_t old, uint8_t c) {
    switch (o) {
        case 1: return old | c;
        case 2: return old & c;
        case 3: return old ^ c;
        case 4: return old ^ cmask;
        case 5: return old;
        default: return c;
    }
}

static void block(int o, int x, int y, uint8_t c) {
    uint8_t *p = pix(x, y);
    for (int j = 0; j < ys; j++, p += pitch)
        for (int i = 0; i < xs; i++) p[i] = op(o, p[i], c);
}

/* physical rows a..b (exclusive), columns l..r (exclusive) */
static void pfill(int l, int a, int r, int b, uint8_t c) {
    for (int y = a; y < b; y++) memset(fb + y * pitch + l, c, (size_t)(r - l));
    fk_gfx_pace();
}

/* a text cell's physical rectangle */
static void cellrect(int cx, int cy, int *l, int *t, int *r, int *b) {
    *l = ox + cx * 8 * xs;
    *t = oy + cy * pm->thgt * ys;
    *r = *l + 8 * xs;
    *b = *t + pm->thgt * ys;
}

/* ---- the cursor: inverted rows of the cell (the picture), the text screen's own ---- */

static int csr_hide;                 /* CSR_* of vducmd.h */
static bool csr_vis;

static void flipcsr(int xp, int yp, int ya, int yb) {
    for (int y = yp + ya; y <= yp + yb && y < (int)pm->grow; y++)
        for (int x = xp; x < xp + 8 && x < (int)pm->gcol; x++) block(4, x, y, 0);
}

void hidecsr(void) {
    ++csr_hide;
    if (!gfx) {
        fk_text_cursor(0);
        return;
    }
    int xp, yp;
    if (!csrpos(&xp, &yp)) {
        csr_hide |= CSR_INV;
        return;
    }
    if (csr_vis) {
        flipcsr(xp, yp, cursa, cursb);
        csr_vis = false;
    }
}

void showcsr(void) {
    int xp, yp;
    if ((csr_hide & CSR_CNT) > 0) --csr_hide;
    if (csrpos(&xp, &yp)) csr_hide &= ~CSR_INV;
    else csr_hide |= CSR_INV;
    if (csr_hide) return;
    if (!gfx) {
        fk_text_goto(xcsr, ycsr);
        fk_text_cursor(1);
        return;
    }
    if (!csr_vis) {
        flipcsr(xp, yp, cursa, cursb);
        csr_vis = true;
    }
}

/* every 1/4 s from the run's poll (bbfrank.c): the picture's cursor blinks */
void frank_flashcsr(void) {
    int xp, yp;
    if (!gfx || csr_hide || !csrpos(&xp, &yp)) return;
    flipcsr(xp, yp, cursa, cursb);
    csr_vis = !csr_vis;
}

void enablecsr(bool on) {
    if (on) csr_hide &= ~CSR_OFF;
    else csr_hide |= CSR_OFF;
    if (!gfx && !on) fk_text_cursor(0);
}

/* ---- text ---- */

static void scroll(bool up) {
    hidecsr();
    if (!gfx) {
        const int w = tvr - tvl + 1;
        if (up) {
            for (int y = tvt; y < tvb; y++) memmove(&cells[y * tcols + tvl], &cells[(y + 1) * tcols + tvl], (size_t)w * 4);
        } else {
            for (int y = tvb; y > tvt; y--) memmove(&cells[y * tcols + tvl], &cells[(y - 1) * tcols + tvl], (size_t)w * 4);
        }
        const int row = up ? tvb : tvt;
        for (int x = tvl; x <= tvr; x++) cells[row * tcols + x] = ' ' | (uint32_t)tattr() << 24;
        tredraw(tvl, tvt, tvr, tvb);
    } else {
        int l, t, r, b, l2, t2, r2, b2;
        cellrect(tvl, tvt, &l, &t, &r, &b);
        cellrect(tvr, tvb, &l2, &t2, &r2, &b2);
        const int line = pm->thgt * ys, w = r2 - l;
        if (up) {
            for (int y = t; y < b2 - line; y++) memmove(fb + y * pitch + l, fb + (y + line) * pitch + l, (size_t)w);
            pfill(l, b2 - line, r2, b2, txtbak);
        } else {
            for (int y = b2 - 1; y >= t + line; y--) memmove(fb + y * pitch + l, fb + (y - line) * pitch + l, (size_t)w);
            pfill(l, t, r2, t + line, txtbak);
        }
    }
    showcsr();
}

void scrlup(void) { scroll(true); }
void scrldn(void) { scroll(false); }

void cls(void) {
    hidecsr();
    if (!gfx) {
        for (int y = tvt; y <= tvb; y++)
            for (int x = tvl; x <= tvr; x++) cells[y * tcols + x] = ' ' | (uint32_t)tattr() << 24;
        tredraw(tvl, tvt, tvr, tvb);
    } else {
        int l, t, r, b, l2, t2, r2, b2;
        cellrect(tvl, tvt, &l, &t, &r, &b);
        cellrect(tvr, tvb, &l2, &t2, &r2, &b2);
        pfill(l, t, r2, b2, txtbak);
    }
    home();
    showcsr();
}

void disp_ttx(char chr) { (void)chr; }

void disp_glyph(uint8_t *pch) {
    if (!gfx) {
        tput(xcsr, ycsr, (uint32_t)frank_vdu_cp, tattr());
        return;
    }
    int l, t, r, b;
    cellrect(xcsr, ycsr, &l, &t, &r, &b);
    if (frank_vdu_cp >= 0x80 && pm->thgt * ys >= 16 && xs == 1) {
        /* a letter past ASCII: the screen's own font (Cyrillic, Greek...) */
        char u[5];
        const int cp = frank_vdu_cp;
        int n = 0;
        if (cp < 0x800) u[n++] = (char)(0xC0 | cp >> 6), u[n++] = (char)(0x80 | (cp & 0x3F));
        else u[n++] = (char)(0xE0 | cp >> 12), u[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)), u[n++] = (char)(0x80 | (cp & 0x3F));
        u[n] = 0;
        pfill(l, t, r, b, txtbak);
        fk_gfx_text(l, t + (b - t - 16) / 2, u, txtfor, txtbak);
        return;
    }
    /* the 8x8 glyph, rows doubled in tall cells, the rest of the cell the background */
    const int dbl = pm->thgt > 10 ? 2 : 1;
    const uint8_t f = txtfor, k = txtbak;
    for (int row = 0; row < (int)pm->thgt; row++) {
        const int g = row / dbl;
        const uint8_t bits = g < 8 ? pch[g] : 0;
        uint8_t *p = fb + (t + row * ys) * pitch + l;
        for (int j = 0; j < ys; j++, p += pitch)
            for (int i = 0; i < 8; i++) memset(p + i * xs, (bits & (0x80 >> i)) ? f : k, (size_t)xs);
    }
}

/* ---- graphics ---- */

void point(int clrop, uint32_t xp, uint32_t yp) {
    if (!gfx || xp >= pm->gcol || yp >= pm->grow) return;
    block(clrop >> 8, (int)xp, (int)yp, (uint8_t)(clrop & cmask));
}

void hline(int clrop, int xp1, int xp2, int yp) {
    if (!gfx || yp < 0 || yp >= (int)pm->grow) return;
    if (xp1 > xp2) {
        const int t = xp1;
        xp1 = xp2, xp2 = t;
    }
    if (xp1 < 0) xp1 = 0;
    if (xp2 >= (int)pm->gcol) xp2 = (int)pm->gcol - 1;
    const int o = clrop >> 8;
    const uint8_t c = (uint8_t)(clrop & cmask);
    if (o == 0) {
        uint8_t *p = pix(xp1, yp);
        for (int j = 0; j < ys; j++, p += pitch) memset(p, c, (size_t)((xp2 - xp1 + 1) * xs));
    } else {
        for (int x = xp1; x <= xp2; x++) block(o, x, yp, c);
    }
}

void clrgraph(void) {
    for (int yp = gvt; yp <= gvb; ++yp) hline(bakgnd, gvl, gvr, yp);
}

uint8_t getpix(int xp, int yp) {
    if (!gfx || xp < 0 || yp < 0 || xp >= (int)pm->gcol || yp >= (int)pm->grow) return 0;
    return *pix(xp, yp) & cmask;
}

int get_ttx(int x, int y) {
    (void)x, (void)y;
    return ' ';
}

void get_glyph(int x, int y, uint8_t *prow) {
    if (!gfx) {     /* the text screen: the character itself (vgetc) */
        memset(prow, 0, 8);
        return;
    }
    int bg = 0;
    const int dbl = pm->thgt > 10 ? 2 : 1;
    x *= 8;
    y *= (int)pm->thgt;
    for (int j = 0; j < 8; ++j, y += dbl, ++prow) {
        for (int i = 0; i < 8; ++i) {
            const int c = getpix(x + i, y);
            if (!i && !j) bg = c;
            *prow = (uint8_t)(*prow << 1 | (c != bg));
        }
    }
}

/* the character at a text cell, for VDU's GET$/vgetc on the text screen */
int frank_text_char(int x, int y) {
    if (gfx || x < 0 || y < 0 || x >= tcols || y >= trows) return -1;
    return (int)(cells[y * tcols + x] & 0xFFFFFF);
}

void gsize(uint32_t *pwth, uint32_t *phgt) {
    *pwth = SW;
    *phgt = SH;
}

int clrrgb(int clr) {
    const unsigned c = pal[clr & 255];
    return (int)(((c >> 16) & 0xFF) | (c & 0xFF00) | ((c & 0xFF) << 16));    /* 0xBBGGRR */
}

static void setpal(int i, unsigned rgb) {
    pal[i & 255] = rgb;
    if (gfx) fk_gfx_palette(i & 255, rgb);
}

void clrreset(void) {
    const int n = pm->ncbt;
    if (n == 1) {
        setpal(0, defpal[0]);
        setpal(1, defpal[15]);
    } else if (n == 2) {
        setpal(0, defpal[0]);
        setpal(1, defpal[9]);
        setpal(2, defpal[11]);
        setpal(3, defpal[15]);
    } else {
        for (int i = 0; i < 16; i++) setpal(i, defpal[i]);
        if (n == 8) {               /* the rest of 256: a 6x6x6 cube, then greys */
            static const uint8_t lv[6] = {0, 51, 102, 153, 204, 255};
            int i = 16;
            for (int r = 0; r < 6; r++)
                for (int g = 0; g < 6; g++)
                    for (int b = 0; b < 6; b++) setpal(i++, (unsigned)lv[r] << 16 | lv[g] << 8 | lv[b]);
            for (; i < 256; i++) {
                const unsigned v = (unsigned)(8 + (i - 232) * 10);
                setpal(i, v << 16 | v << 8 | v);
            }
        }
    }
}

void clrset(int p, int phy, int r, int g, int b) {
    if (phy < 16) setpal(p, defpal[phy]);
    else if (phy == 16) setpal(p, (unsigned)(r & 255) << 16 | (g & 255) << 8 | (b & 255));
    else if (phy == 255) setpal(p, (unsigned)(8 * r & 255) << 16 | (8 * g & 255) << 8 | (8 * b & 255));
}

const MODE *modeinfo(int mode) {
    if (mode == TEXT_MODE) return &textmode;
    if (mode < 0 || mode >= NMODES) return NULL;
    return &modes[mode];
}

const MODE *setmode(int mode) {
    const MODE *m = modeinfo(mode);
    if (!m) return NULL;
    csr_vis = false;
    if (m == &textmode) {
        if (gfx) fk_gfx_close();
        gfx = false;
        xs = ys = 1, ox = oy = 0;
        pm = m;
        cmask = 15;
        fk_text_clear(0x07);
        return pm;
    }
    if (!gfx || !fb) {
        fb = fk_gfx_open(SW, SH, 8);
        if (!fb) return NULL;
        fk_gfx_info_t gi;
        fk_gfx_info(&gi);
        pitch = gi.pitch;
        gfx = true;
    }
    pm = m;
    xs = SW / (int)m->gcol;
    ys = 1 << m->yshf;
    oy = (int)m->vmgn;
    ox = (SW - (int)m->gcol * xs) / 2;
    cmask = (uint8_t)((1 << m->ncbt) - 1);
    memset(fb, 0, (size_t)pitch * SH);   /* the border too */
    return pm;
}

void dispenable(void) {}
void prtscrn(void) {}

/* the run's start and end (bbfrank.c) */
void frank_vdu_init(void) {
    tcols = fk_text_cols(), trows = fk_text_rows();
    cells = malloc((size_t)tcols * trows * 4);
    for (int i = 0; cells && i < tcols * trows; i++) cells[i] = ' ' | 0x07u << 24;
    textmode = (MODE){4, (uint32_t)tcols * 8, (uint32_t)trows * 16, (uint32_t)tcols, (uint32_t)trows, 0, 0, 0, 0, 0, 16};
    pm = &textmode;
}

void frank_vdu_end(void) {
    if (gfx) fk_gfx_close();
    gfx = false;
    fk_text_cursor(1);
}

int frank_vdu_gfx(void) { return gfx; }
