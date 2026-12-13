/* SPDX-License-Identifier: GPL-3.0-or-later
 * Frank DEV Commander on the guest's color text page. Avoid raw VGA aliases. */
#include "screen.h"
#include <string.h>
#include <dos.h>
#include <conio.h>
#include <dos_phys.h>
#include <dos_yield.h>
#include <dos_process.h>
#include <stdlib.h>

enum { COLS = 80, MAX_ROWS = 50 };
static int rows;
static uint32_t page, cells[COLS * MAX_ROWS];
static uint16_t user[COLS * MAX_ROWS], last[COLS * MAX_ROWS];
static uint16_t pos, shape, user_pos, user_shape, old_pos, old_shape;

int vid_cols(void) { return COLS; }
int vid_rows(void) { return rows; }
uint32_t *vid_cells(void) { return cells; }

static int glyph(uint32_t c) {
    if (c < 128) return (int)c;
    if (c >= 0x410 && c <= 0x43f) return c - 0x410 + 128;
    if (c >= 0x440 && c <= 0x44f) return c - 0x440 + 224;
    if (c == 0x2502) return 0xb3;
    if (c == 0x2550) return 0xcd;
    if (c == 0x2551) return 0xba;
    if (c == 0x25ba) return 16;
    if (c == 0x25c4) return 17;
    for (int i = 176; i < 256; i++) if (cp866_to_uni(i) == c) return i;
    return -1;
}

bool dos_encode(const char *s, char *dest, size_t cap) {
    while (*s) {
        int c = glyph(utf8_next(&s));
        if (c < 32 || cap < 2) return false;
        *dest++ = (char)c;
        cap--;
    }
    *dest = 0;
    return true;
}

/* Caller reserves 3 bytes per DOS byte and a terminator. */
void dos_decode(const char *src, char *utf) {
    while (*src) utf += utf8_put(cp866_to_uni((uint8_t)*src++), utf);
    *utf = 0;
}

void scr_put(int x, int y, uint32_t c, uint8_t attr) {
    if ((unsigned)x >= COLS || (unsigned)y >= (unsigned)rows) return;
    int g = glyph(c);
    cells[y*COLS+x] = VID_CELL(g < 0 ? '?' : g, attr);
}

void scr_fill(int x, int y, int w, int h, uint32_t c, uint8_t a) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) scr_put(x+i,y+j,c,a);
}

void scr_putsn(int x, int y, const char *s, int w, uint8_t a, bool pad) {
    for (int i = 0; i < w && (*s || pad); i++)
        scr_put(x+i, y, *s ? utf8_next(&s) : ' ', a);
}

int scr_puts(int x, int y, const char *s, uint8_t a) {
    scr_putsn(x,y,s,COLS-x,a,false);
    return utf8_len(s);
}

void vid_cursor(int x, int y, bool visible) {
    pos = (y<<8) | x;
    shape = visible ? (user_shape & 0x1f1f) : 0x2000;
}

static void flush(void) {
    for (int i = 0; i < COLS*rows; i++) {
        if (last[i] != cells[i])
            dos_phys_write16(page+2*i, last[i] = (uint16_t)cells[i]);
    }
    union REGS r = {0};
    if (old_shape != shape) {
        r.h.ah = 1;
        r.w.cx = old_shape = shape;
        int386(0x10,&r,&r);
    }
    if (old_pos != pos) {
        r.h.ah = 2;
        r.h.bh = dos_phys_read8(0x462);
        r.w.dx = old_pos = pos;
        int386(0x10,&r,&r);
    }
}

/* Re-sample mode, page and cursor after each child, including graphical ELFs. */
void screen_capture(void) {
    union REGS r = {0};
    rows = dos_phys_read8(0x484)+1;
    unsigned mode = dos_phys_read8(0x449) & 127;
    if ((mode != 2 && mode != 3) || dos_phys_read16(0x44a) != COLS || rows < 25 || rows > MAX_ROWS) {
        r.w.ax = 3;
        int386(0x10,&r,&r);
        rows = 25;
    }
    page = 0xb8000u + dos_phys_read16(0x44e);
    r.h.ah = 3;
    r.h.bh = dos_phys_read8(0x462);
    int386(0x10,&r,&r);
    old_pos = user_pos = pos = r.w.dx;
    old_shape = user_shape = shape = r.w.cx;
    for (int i = 0; i < rows*COLS; i++)
        cells[i] = user[i] = last[i] = dos_phys_read16(page+2*i);
}

void screen_user(bool full) {
    int skip = full ? 0 : (user_pos >> 8) - (rows - 3);
    if (skip < 0) skip = 0;
    if (skip > 2) skip = 2;
    for (int i = 0; i < (rows-skip)*COLS; i++) cells[i] = user[i+skip*COLS];
    if (full) {
        pos = user_pos;
        shape = user_shape;
        flush();
    }
}

static bool decode_key(uint16_t ax, uint8_t flags, kbd_key_t *k) {
    const int sc = ax >> 8, ch = ax & 255;
    *k = (kbd_key_t){0};
    static const int base[] = {0x3b,0x54,0x5e,0x68};
    static const int mods[] = {0,KMOD_SHIFT,KMOD_CTRL,KMOD_ALT};
    for (int i = 0; i < 4; i++)
        if (!ch && sc >= base[i] && sc < base[i]+10) {
            k->code = KEY_F1+sc-base[i];
            k->mods = mods[i];
            return true;
        }
    if (sc>=2 && sc<=11 && (flags & 8)) {
        k->code="1234567890"[sc-2];
        k->mods=KMOD_ALT;
        return true;
    }
    if (!ch || ch == 0xe0) {
        static const int nav[] = {KEY_HOME,KEY_UP,KEY_PGUP,0,KEY_LEFT,0,KEY_RIGHT,0,
                                  KEY_END,KEY_DOWN,KEY_PGDN,KEY_INS,KEY_DEL};
        if (sc >= 0x47 && sc <= 0x53) {
            k->code = nav[sc-0x47];
            if (flags & 4) k->mods = KMOD_CTRL;
            if (flags & 3) k->mods |= KMOD_SHIFT;
            return k->code != 0;
        }
        const char *letters = "qwertyuiop";
        if (sc >= 0x10 && sc <= 0x19) k->code = letters[sc-0x10];
        if (sc >= 0x1e && sc <= 0x26) k->code = "asdfghjkl"[sc-0x1e];
        if (sc >= 0x2c && sc <= 0x32) k->code = "zxcvbnm"[sc-0x2c];
        if (!ch && k->code) { k->mods = KMOD_ALT; return true; }
        if (!ch && sc == 15) { k->mods = KMOD_SHIFT; k->code = KEY_TAB; return true; }
        if (!ch) return false;
    }
    if (sc == 0xe0 && ch == KEY_ENTER) k->code = KEY_ENTER;
    else if (sc == 0x1c && ch == 10) k->code = KEY_ENTER, k->mods = KMOD_CTRL;
    else if (ch >= 1 && ch <= 26 && sc != 14 && sc != 15 && sc != 28)
        k->code = 'a'+ch-1, k->mods = KMOD_CTRL | ((flags & 3) ? KMOD_SHIFT : 0);
    else {
        k->code = cp866_to_uni(ch);
        if (flags & 3) k->mods = KMOD_SHIFT;
        if (sc == 0x4e) k->hid = 0x57;
        if (sc == 0x4a) k->hid = 0x56;
        if (sc == 0x37) k->hid = 0x55;
    }
    return true;
}

bool kbd_get(kbd_key_t *k) {
    while (kbhit()) {
        union REGS r = {0};
        r.h.ah = 0x10;
        int386(0x16,&r,&r);
        if (decode_key(r.w.ax,dos_phys_read8(0x417),k)) return true;
    }
    return false;
}

void sys_poll(void) {
    flush();
    dos_yield();
}

bool sys_key(kbd_key_t *k, int ms) {
    sys_poll();
    uint32_t start = dos_yield();
    do {
        if (dos_termination_requested()) {
            screen_user(true);
            exit(0);
        }
        if (kbd_get(k)) return true;
    } while (ms < 0 || dos_yield()-start < (uint32_t)ms*1000u);
    return false;
}
