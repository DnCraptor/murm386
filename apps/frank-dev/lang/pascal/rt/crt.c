/*
 * frank-dev — Turbo Pascal's Crt for p2c's C: the board's text screen (its
 * window, colours and cursor), the keys as ReadKey gives them, the beeper.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <p2c/p2c.h>
#include <fk.h>

#include "crt.h"

boolean CheckBreak = 1, CheckEOF = 0, DirectVideo = 1, CheckSnow = 0;
unsigned short LastMode = CO80, WindMin, WindMax;
uchar TextAttr = 0x07;

/* the window, 0-based, the right and bottom edges inside it */
static int wx1, wy1, wx2 = 79, wy2 = 29, inited;
static int tone_hz;

static void init(void) {
    if (inited) return;
    inited = 1;
    wx2 = fk_text_cols() - 1, wy2 = fk_text_rows() - 1;
    WindMin = 0, WindMax = (unsigned short)(wy2 << 8 | wx2);
}

static void attr(void) {
    fflush(stdout);
    fk_text_attr(TextAttr & 0x7F);
}

/* ReadKey: a character (UTF-8, a byte at a time), or #0 and the PC's scan code */
static unsigned char pending[4];
static int npending;

static void take(const fk_key_t *k) {
    static const struct { unsigned key; unsigned char scan; } ext[] = {
        {FK_KEY_UP, 72}, {FK_KEY_DOWN, 80}, {FK_KEY_LEFT, 75}, {FK_KEY_RIGHT, 77}, {FK_KEY_HOME, 71},
        {FK_KEY_END, 79}, {FK_KEY_PGUP, 73}, {FK_KEY_PGDN, 81}, {FK_KEY_INS, 82}, {FK_KEY_DEL, 83},
        {FK_KEY_F11, 133}, {FK_KEY_F12, 134}};
    const unsigned c = k->code;
    npending = 0;
    if (c >= FK_KEY_F1 && c <= FK_KEY_F10) {
        pending[npending++] = 0, pending[npending++] = (unsigned char)(59 + c - FK_KEY_F1);
        return;
    }
    for (unsigned i = 0; i < sizeof ext / sizeof ext[0]; i++)
        if (ext[i].key == c) {
            pending[npending++] = 0, pending[npending++] = ext[i].scan;
            return;
        }
    if (c >= 0x110000) return;
    if (c < 0x80) pending[npending++] = (unsigned char)c;
    else if (c < 0x800) pending[npending++] = (unsigned char)(0xC0 | c >> 6), pending[npending++] = (unsigned char)(0x80 | (c & 0x3F));
    else {
        pending[npending++] = (unsigned char)(0xE0 | c >> 12);
        pending[npending++] = (unsigned char)(0x80 | ((c >> 6) & 0x3F));
        pending[npending++] = (unsigned char)(0x80 | (c & 0x3F));
    }
}

static int next_byte(void) {
    const int b = pending[0];
    for (int i = 1; i < npending; i++) pending[i - 1] = pending[i];
    npending--;
    return b;
}

boolean kbhit(void) {
    fflush(stdout);
    fk_yield();
    if (npending) return 1;
    fk_key_t k;
    if (!fk_key_get(&k)) return 0;
    take(&k);
    return npending > 0;
}

Char getch(void) {
    fflush(stdout);
    while (!npending) {
        fk_key_t k;
        fk_key_wait(&k);
        take(&k);
    }
    return (Char)next_byte();
}

Void AssignCrt(FILE **f) { *f = stdout; }

Void ClrScr(void) {
    init();
    attr();
    fk_text_fill(wx1, wy1, wx2 - wx1 + 1, wy2 - wy1 + 1, ' ', TextAttr & 0x7F);
    fk_text_at(0, 0);
}

Void ClrEol(void) {
    init();
    attr();
    int x, y;
    fk_text_where(&x, &y);
    fk_text_fill(wx1 + x, wy1 + y, wx2 - wx1 + 1 - x, 1, ' ', TextAttr & 0x7F);
}

Void Delay(int ms) {
    fflush(stdout);
    if (tone_hz) fk_beep((unsigned)tone_hz, (unsigned)(ms > 0 ? ms : 0));
    else fk_sleep_ms((unsigned)(ms > 0 ? ms : 0));
}

Void Sound(int hz) { tone_hz = hz > 0 ? hz : 0; }
Void NoSound(void) { tone_hz = 0; }

Void GotoXY(int x, int y) {
    init();
    if (x < 1 || y < 1 || x > wx2 - wx1 + 1 || y > wy2 - wy1 + 1) return;
    fflush(stdout);
    fk_text_at(x - 1, y - 1);
}

uchar WhereX(void) {
    int x, y;
    fflush(stdout);
    fk_text_where(&x, &y);
    return (uchar)(x + 1);
}

uchar WhereY(void) {
    int x, y;
    fflush(stdout);
    fk_text_where(&x, &y);
    return (uchar)(y + 1);
}

Void Window(int x1, int y1, int x2, int y2) {
    init();
    const int cols = fk_text_cols(), rows = fk_text_rows();
    if (x1 < 1 || y1 < 1 || x2 > cols || y2 > rows || x1 > x2 || y1 > y2) return;
    wx1 = x1 - 1, wy1 = y1 - 1, wx2 = x2 - 1, wy2 = y2 - 1;
    WindMin = (unsigned short)(wy1 << 8 | wx1), WindMax = (unsigned short)(wy2 << 8 | wx2);
    fflush(stdout);
    fk_text_window(wx1, wy1, wx2 - wx1 + 1, wy2 - wy1 + 1);
}

Void TextColor(int color) {
    TextAttr = (uchar)((TextAttr & 0x70) | (color & 0x0F) | (color & Blink));
    attr();
}

Void TextBackground(int color) {
    TextAttr = (uchar)((TextAttr & 0x8F) | (color & 7) << 4);
    attr();
}

Void HighVideo(void) { TextColor((TextAttr & 0x0F) | 8); }
Void LowVideo(void) { TextColor(TextAttr & 0x07); }
Void NormVideo(void) {
    TextAttr = 0x07;
    attr();
}

Void TextMode(int mode) {
    (void)mode;
    LastMode = CO80;
    Window(1, 1, fk_text_cols(), fk_text_rows());
    NormVideo();
    ClrScr();
}

/* not on this screen: lines inserted and deleted (the text scrolls only at its end) */
Void InsLine(void) {}
Void DelLine(void) {}
