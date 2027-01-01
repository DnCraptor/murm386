/*
 * frank-dev — BBC BASIC's OS layer: keys, files, time, SYS and the start.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Written after R. T. Russell's bbccon.c (BBC BASIC for SDL's console
 * version, third_party/bbcbasic/src/bbccon.c, zlib licence), with its
 * functions kept where frank-dev is like a console (files, the line editor)
 * and written again where it is not: keys come from fk_key_get, the screen
 * is PicoBB's VDU drivers over fk (fkvdu.c), SYS finds any of the
 * firmware's functions by name (fk_sym), and TIME, the event timer and
 * Escape are looked at from the statement loop (frank_poll) since a program
 * has no interrupts of its own.
 *
 *   bbcbasic.elf [file [args]]    a program (.bbc tokenised, or text: .bas)
 *                                 run and left at its end; none: the prompt
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <fk.h>

#include "bbccon.h"
#include "vducmd.h"

#define HISTORY 50
#define WM_TIMER 275
#define RAM_MAX (8u << 20)          /* BASIC's memory: as much of this as PSRAM gives */
#define RAM_MIN (256u << 10)

#ifndef VERSION
#define VERSION "?"
#endif

void *userRAM = NULL;
void *progRAM = NULL;
void *userTOP = NULL;
const int bLowercase = 0;
const char szVersion[] = "BBC BASIC for frank-dev " VERSION;
const char szNotice[] = "(C) Copyright R. T. Russell, " YEAR;
char *szLoadDir, *szLibrary, *szUserDir, *szTempDir, *szCmdLine;
intptr_t MaximumRAM;
timer_t UserTimerID;
unsigned int palette[256];
void *TTFcache[1];

static const int vdulen[] = {0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             0, 1, 2, 5, 0, 0, 1, 9, 8, 5, 0, 1, 4, 4, 0, 2};

void oscli(char *);
char *setup(char *, char *, char *, char, unsigned char *);
void error(int, const char *);
void text(const char *);
void crlf(void);
unsigned int rnd(void);
int basic(void *, void *, void *);
unsigned char osbget(void *, int *);
void osbput(void *, unsigned char);
void quiet(void);
char *lexan(char *, char *, unsigned char);
void frank_vdu_init(void);
void frank_vdu_end(void);
void frank_flashcsr(void);
int frank_vdu_gfx(void);

void *pfont;                        /* the data file's (no TrueType fonts here) */

void gfxPrimitivesSetFont(void) {}
void gfxPrimitivesGetFont(void) {}
void RedefineChar(void) {}

/* ---- time ---- */

unsigned int GetTicks(void) { return (unsigned int)(fk_time_us() / 1000); }

/* ---- the event queue (ON TIME, ON ERROR...) ---- */

int putevt(heapptr handler, int msg, int wparam, int lparam) {
    unsigned char bl = evtqw;
    unsigned char al = bl + 8;
    int index = bl >> 2;
    if ((al == evtqr) || (eventq == NULL)) return 0;
    eventq[index] = lparam;
    eventq[index + 1] = msg;
    eventq[index + 64] = wparam;
    eventq[index + 65] = handler;
    evtqw = al;
    return 1;
}

static heapptr getevt(void) {
    heapptr handler;
    unsigned char al = evtqr;
    int index = al >> 2;
    flags &= ~ALERT;
    if ((al == evtqw) || (eventq == NULL)) return 0;
    lParam = eventq[index];
    iMsg = eventq[index + 1];
    wParam = eventq[index + 64];
    handler = eventq[index + 65];
    al += 8;
    evtqr = al;
    if (al != evtqw) flags |= ALERT;
    return handler;
}

/* ---- keys ---- */

static int putkey(char key) {
    unsigned char bl = kbdqw;
    unsigned char al = bl + 1;
    if ((key == 0x1B) && !(flags & ESCDIS)) {
        flags |= ESCFLG;
        return 0;
    }
    if (al != kbdqr) {
        keybdq[(int)bl] = key;
        kbdqw = al;
        return 1;
    }
    return 0;
}

int getkey(unsigned char *pkey) {
    unsigned char bl = kbdqr;
    if (bl != kbdqw) {
        *pkey = keybdq[(int)bl];
        kbdqr = bl + 1;
        return 1;
    }
    return 0;
}

/* fk's keys as BBC BASIC's: the cursor keys 136..139, Home 130, End 131,
 * PgUp 132, PgDn 133, Ins 134, Del 135, F1..F12 145..156; text as UTF-8 */
static void kbpoll(void) {
    fk_key_t k;
    while (fk_key_get(&k)) {
        const unsigned c = k.code;
        int b = -1;
        switch (c) {
            case FK_KEY_LEFT: b = 136; break;
            case FK_KEY_RIGHT: b = 137; break;
            case FK_KEY_DOWN: b = 138; break;
            case FK_KEY_UP: b = 139; break;
            case FK_KEY_HOME: b = 130; break;
            case FK_KEY_END: b = 131; break;
            case FK_KEY_PGUP: b = 132; break;
            case FK_KEY_PGDN: b = 133; break;
            case FK_KEY_INS: b = 134; break;
            case FK_KEY_DEL: b = 135; break;
            case FK_KEY_BREAK: b = 0x1B; break;
            default:
                if (c >= FK_KEY_F1 && c <= FK_KEY_F12) b = 145 + (int)(c - FK_KEY_F1);
                break;
        }
        if (b >= 0) {
            putkey((char)b);
            continue;
        }
        if (c >= 0x110000) continue;
        if (c < 0x80) putkey((char)c);
        else if (c < 0x800) putkey((char)(0xC0 | c >> 6)), putkey((char)(0x80 | (c & 0x3F)));
        else putkey((char)(0xE0 | c >> 12)), putkey((char)(0x80 | ((c >> 6) & 0x3F))), putkey((char)(0x80 | (c & 0x3F)));
    }
}

/* ---- the poll: from the statement loop (bbexec.c, every 256 statements),
 * trap() and the waits ---- */

static unsigned timer_ms, timer_next, poll_next, flash_next;
unsigned frank_tick;
/* how deep BASIC may go: an error some way above the processor's stack limit
 * (MSPLIM, which frank-dev sets for the run's stack, as big as languages.ini
 * says), rather than the fault at it */
#define STACK_MARGIN (6 * 1024)
char *frank_stack_low;

void snd_pump(void);   /* bbsound.c: SOUND, ENVELOPE, SOUND OFF */
int snd_room(int chan);

void frank_poll(void) {
    const unsigned now = GetTicks();
    if ((int)(now - poll_next) < 0) return;
    poll_next = now + 10;
    snd_pump();
    fk_yield();
    kbpoll();
    if (timer_ms && (int)(now - timer_next) >= 0) {
        timer_next = now + timer_ms;
        if (timtrp) putevt(timtrp, WM_TIMER, 0, 0);
        flags |= ALERT;
    }
    if ((int)(now - flash_next) >= 0) {
        flash_next = now + 250;
        frank_flashcsr();
    }
}

timer_t StartTimer(int period) {
    timer_ms = period > 0 ? (unsigned)period : 0;
    timer_next = GetTicks() + timer_ms;
    return 1;
}
void StopTimer(timer_t t) {
    (void)t;
    timer_ms = 0;
}
void SystemIO(int flag) { (void)flag; }

/* the console's: the cursor is the VDU drivers' business here */
int stdin_handler(int *px, int *py) {
    (void)px, (void)py;
    kbpoll();
    return 0;
}

/* VDU 7 */
void bell(void) { fk_beep(880, 80); }

/* SOUND, ENVELOPE, SOUND OFF: bbsound.c */

int getmodeno(void) { return modeno; }

int osbyte(int al, int xy) {
    (void)al, (void)xy;
    error(255, "Sorry, not implemented");
    return -1;
}

void osword(int al, void *xy) {
    (void)al, (void)xy;
    error(255, "Sorry, not implemented");
}

/* ADVAL: -1 the keyboard queue's room; -5..-8 sound channel 0..3's; 1..4 pad 0's directions and buttons */
int adval(int n) {
    if (n == -1) return (kbdqr - kbdqw - 1) & 0xFF;
    if (n <= -5 && n >= -8) return snd_room(-5 - n);
    if (n == 0) return (int)fk_pad(0);
    if (n >= 1 && n <= 2) {
        const unsigned p = fk_pad(0);
        if (n == 1) return p & FK_PAD_LEFT ? 0xFFFF : p & FK_PAD_RIGHT ? 0 : 0x8000;
        return p & FK_PAD_UP ? 0xFFFF : p & FK_PAD_DOWN ? 0 : 0x8000;
    }
    error(255, "Sorry, not implemented");
    return -1;
}

/* SYS: up to 12 words in r0-r3 and on the stack (softfp: a double is two) */
typedef long long (*api_t)(size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t,
                           size_t, size_t);
typedef double (*fapi_t)(size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t,
                         size_t, size_t);
long long apicall_(void *f, PARM *p) {
    return ((api_t)f)(p->i[0], p->i[1], p->i[2], p->i[3], p->i[4], p->i[5], p->i[6], p->i[7], p->i[8], p->i[9],
                      p->i[10], p->i[11]);
}
double fltcall_(void *f, PARM *p) {
    return ((fapi_t)f)(p->i[0], p->i[1], p->i[2], p->i[3], p->i[4], p->i[5], p->i[6], p->i[7], p->i[8], p->i[9],
                       p->i[10], p->i[11]);
}
size_t guicall(void *func, PARM *parm) { return (size_t)apicall_(func, parm); }

void *sysadr(char *name) { return fk_sym(name); }

/* ---- Escape ---- */

void trap(void) {
    frank_poll();
    if (fk_break_requested()) flags |= ESCFLG;
    if (flags & KILL) error(-1, NULL);
    if (flags & ESCFLG) {
        flags &= ~ESCFLG;
        kbdqr = kbdqw;
        quiet();
        if (exchan) {
            fclose(exchan);
            exchan = NULL;
        }
        error(17, NULL);
    }
}

heapptr xtrap(void) {
    trap();
    if (flags & ALERT) return getevt();
    return 0;
}

void faterr(const char *msg) {
    (void)msg;
    error(512, "");
}

static int rdkey(unsigned char *pkey) {
    if (keyptr) {
        *pkey = *keyptr++;
        if (*keyptr == 0) keyptr = NULL;
        return 1;
    }
    while (getkey(pkey)) {
        int keyno = 0;
        if ((*pkey >= 128) && (*pkey < 156)) keyno = *pkey ^ 144;
        if (keyno >= 24) keyno -= 12;
        if (*pkey == 127) {
            *pkey = 8;
            keyno = 24;
        }
        if (keyno) {
            keyptr = *((unsigned char **)keystr + keyno);
            if (keyptr) {
                *pkey = *keyptr++;
                if (*keyptr == 0) keyptr = NULL;
            }
        }
        return 1;
    }
    return 0;
}

/* INKEY(n): n centiseconds for a key; INKEY(-n): a key held (by its BBC number: not yet) */
int oskey(int wait) {
    if (wait >= 0) {
        unsigned int start = GetTicks();
        while (1) {
            unsigned char key;
            trap();
            if (rdkey(&key)) return (int)key;
            if ((unsigned int)(GetTicks() - start) >= (unsigned)wait * 10) return -1;
            fk_sleep_ms(2);
        }
    }
    if (wait == -256) return 'f';      /* the platform: frank-dev */
    return 0;
}

unsigned char osrdch(void) {
    unsigned char key;
    if (exchan) {
        if (fread(&key, 1, 1, exchan)) return key;
        fclose(exchan);
        exchan = NULL;
    }
    if (optval >> 4) return osbget((void *)(size_t)(optval >> 4), NULL);
    while (!rdkey(&key)) {
        fk_sleep_ms(2);
        trap();
    }
    return key;
}

void oswrch(unsigned char vdu) {
    unsigned char *pqueue = vduq;
    if (optval & 0x0F) {
        osbput((void *)(size_t)(optval & 0x0F), vdu);
        return;
    }
    if (spchan) {
        if (0 == fwrite(&vdu, 1, 1, spchan)) {
            fclose(spchan);
            spchan = NULL;
        }
    }
    if (vduq[10] != 0) {
        vduq[9 - vduq[10]] = vdu;
        vduq[10]--;
        if (vduq[10] != 0) return;
        vdu = vduq[9];
        if (vdu >= 0x80) {
            xeqvdu(vdu << 8, 0, 0);
            int ecx = (vdu >> 4) & 3;
            if (ecx == 0) ecx++;
            pqueue -= ecx - 9;
            for (; ecx > 0; ecx--) xeqvdu(*pqueue++ << 8, 0, 0);
            return;
        }
    } else if (vdu >= 0x20) {
        if ((vdu >= 0x80) && (vflags & UTF8)) {
            char ah = (vdu >> 4) & 3;
            if (ah == 0) ah++;
            vduq[10] = ah;
            vduq[9] = vdu;
            return;
        }
        xeqvdu(vdu << 8, 0, 0);
        return;
    } else {
        vduq[10] = vdulen[(int)vdu];
        vduq[9] = vdu;
        if (vduq[10] != 0) return;
    }
    xeqvdu(*(int *)(pqueue + 8) & 0xFFFF, *(int *)(pqueue + 4), *(int *)pqueue);
}

void reset(void) {
    vduq[10] = 0;
    keyptr = NULL;
    optval = 0;
    reflag = 0;
}

/* the line editor: bbccon.c's, with its history */
void osline(char *buffer) {
    static char *history[HISTORY] = {NULL};
    static int empty = 0;
    int current = empty;
    char *eol = buffer;
    char *p = buffer;
    *buffer = 0x0D;
    int n;
    while (1) {
        unsigned char key = osrdch();
        switch (key) {
            case 0x0A:
            case 0x0D:
                n = (char *)memchr(buffer, 0x0D, 256) - buffer;
                if (n == 0) return;
                if ((current == (empty + HISTORY - 1) % HISTORY) && history[current] &&
                    (0 == memcmp(buffer, history[current], n)))
                    return;
                history[empty] = malloc(n + 1);
                if (history[empty]) memcpy(history[empty], buffer, n + 1);
                empty = (empty + 1) % HISTORY;
                if (history[empty]) {
                    free(history[empty]);
                    history[empty] = NULL;
                }
                return;
            case 8:
            case 127:
                if (p > buffer) {
                    char *q = p;
                    do p--;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                    oswrch(8);
                    memmove(p, q, buffer + 256 - q);
                }
                break;
            case 21:
                while (p > buffer) {
                    char *q = p;
                    do p--;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                    oswrch(8);
                    memmove(p, q, buffer + 256 - q);
                }
                break;
            case 130:
                while (p > buffer) {
                    oswrch(8);
                    do p--;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                }
                break;
            case 131:
                while (*p != 0x0D) {
                    oswrch(9);
                    do p++;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                }
                break;
            case 134:
                vflags ^= IOFLAG;
                break;
            case 135:
                if (*p != 0x0D) {
                    char *q = p;
                    do q++;
                    while ((vflags & UTF8) && (*(signed char *)q < -64));
                    memmove(p, q, buffer + 256 - q);
                }
                break;
            case 136:
                if (p > buffer) {
                    oswrch(8);
                    do p--;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                }
                break;
            case 137:
                if (*p != 0x0D) {
                    oswrch(9);
                    do p++;
                    while ((vflags & UTF8) && (*(signed char *)p < -64));
                }
                break;
            case 138:
            case 139:
                n = key == 138 ? (current + 1) % HISTORY : (current + HISTORY - 1) % HISTORY;
                if (history[n]) {
                    char *s = history[n];
                    while (*p != 0x0D) {
                        oswrch(9);
                        do p++;
                        while ((vflags & UTF8) && (*(signed char *)p < -64));
                    }
                    while (p > buffer) {
                        oswrch(127);
                        do p--;
                        while ((vflags & UTF8) && (*(signed char *)p < -64));
                    }
                    while ((*s != 0x0D) && (p < (buffer + 255))) {
                        oswrch(*s);
                        *p++ = *s++;
                    }
                    *p = 0x0D;
                    current = n;
                }
                break;
            case 9:
            case 132:
            case 133:
            case 140:
            case 141:
                break;
            default:
                if (p < (buffer + 255)) {
                    if (key != 0x0A) oswrch(key);
                    if (key >= 32) {
                        memmove(p + 1, p, buffer + 255 - p);
                        *p++ = key;
                        *(buffer + 255) = 0x0D;
                        if ((*p != 0x0D) && (vflags & IOFLAG)) {
                            char *q = p;
                            do q++;
                            while ((vflags & UTF8) && (*(signed char *)q < -64));
                            memmove(p, q, buffer + 256 - q);
                        }
                    }
                }
        }
        if (*p != 0x0D) {
            oswrch(23);
            oswrch(1);
            for (n = 8; n != 0; n--) oswrch(0);
        }
        n = 0;
        while (*p != 0x0D) {
            oswrch(*p++);
            n++;
        }
        for (int i = 0; i < (eol - p); i++) oswrch(32);
        for (int i = 0; i < (eol - p); i++) oswrch(8);
        eol = p;
        while (n) {
            if (!(vflags & UTF8) || (*(signed char *)p >= -64)) oswrch(8);
            p--;
            n--;
        }
        if (*p != 0x0D) {
            oswrch(23);
            oswrch(1);
            oswrch(1);
            for (n = 7; n != 0; n--) oswrch(0);
        }
    }
}

/* ---- TIME and TIME$ ---- */

int getime(void) {
    unsigned int n = GetTicks();
    if (n < lastick) timoff += 0x19999999;
    lastick = n;
    return n / 10 + timoff;
}

/* "Sat.12 Dec 2026,03:04:05" */
int getims(void) {
    static const char *const dn[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const mn[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t tt = time(NULL);
    struct tm tmv, *t = tt > 0 ? gmtime_r(&tt, &tmv) : NULL;
    if (!t) {
        memset(&tmv, 0, sizeof tmv);
        tmv.tm_mday = 1, tmv.tm_year = 126;
        t = &tmv;
    }
    char s[32];
    snprintf(s, sizeof s, "%s.%02d %s %04d,%02d:%02d:%02d", dn[t->tm_wday % 7], t->tm_mday, mn[t->tm_mon % 12],
             t->tm_year + 1900, t->tm_hour, t->tm_min, t->tm_sec);
    memcpy(accs, s, 24);
    return 24;
}

void putime(int n) {
    lastick = GetTicks();
    timoff = n - lastick / 10;
}

void oswait(int cs) {
    unsigned int start = GetTicks();
    if (cs < 0) {
        fk_yield();
        return;
    }
    cs *= 10;
    do {
        trap();
        fk_sleep_ms(1);
    } while ((unsigned int)(GetTicks() - start) < (unsigned)cs);
}

/* MOUSE x, y, b: the mouse's moves added up, on the screen in graphics units */
static int mx, my;
void mouse(int *px, int *py, int *pb) {
    int dx = 0, dy = 0, w = 0, b = 0;
    fk_mouse(&dx, &dy, &w, &b);
    mx += dx * 2, my -= dy * 2;
    if (mx < 0) mx = 0;
    if (mx > 1279) mx = 1279;
    if (my < 0) my = 0;
    if (my > 959) my = 959;
    if (px) *px = mx - origx;
    if (py) *py = my - origy;
    if (pb) *pb = (b & FK_MOUSE_LEFT ? 4 : 0) | (b & FK_MOUSE_MIDDLE ? 2 : 0) | (b & FK_MOUSE_RIGHT ? 1 : 0);
}
void mouseon(int type) { (void)type; }
void mouseoff(void) {}
void mouseto(int x, int y) {
    mx = x + origx, my = y + origy;
}

int oscall(int addr) {
    int al = stavar[1];
    void *xy = (void *)((size_t)stavar[24] | ((size_t)stavar[25] << 8));
    switch (addr) {
        case 0xFFE0: return (int)osrdch();
        case 0xFFE3:
            if (al != 0x0D) {
                oswrch(al);
                return 0;
            }
            /* fall through */
        case 0xFFE7: crlf(); return 0;
        case 0xFFEE: oswrch(al); return 0;
        case 0xFFF1: memcpy((char *)xy + 1, &bbcfont[*(unsigned char *)(xy) << 3], 8); return 0;
        case 0xFFF4: return (vgetc(0x80000000, 0x80000000) << 8);
        case 0xFFF7: oscli(xy); return 0;
        default: error(8, NULL);
    }
    return 0;
}

heapptr oshwm(void *addr, int settop) {
    if ((addr < userRAM) || (addr > (void *)((char *)userRAM + MaximumRAM))) return 0;
    if (settop && (addr > userTOP)) userTOP = addr;
    return (size_t)addr;
}

/* ---- files: bbccon.c's, on the card ---- */

static FILE *lookup(void *chan) {
    FILE *file = NULL;
    if ((chan >= (void *)1) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) file = (FILE *)filbuf[(size_t)chan];
    else file = (FILE *)chan;
    if (file == NULL) error(222, "Invalid channel");
    return file;
}

void osload(char *p, void *addr, unsigned int max) {
    if (NULL == setup(path, p, ".bbc", '\0', NULL)) error(253, "Bad string");
    FILE *file = fopen(path, "rb");
    if (file == NULL) error(214, "File or path not found");
    int n = (int)fread(addr, 1, max, file);
    fclose(file);
    if (n == 0) error(189, "Couldn't read from file");
}

void ossave(char *p, void *addr, unsigned int len) {
    if (NULL == setup(path, p, ".bbc", '\0', NULL)) error(253, "Bad string");
    FILE *file = fopen(path, "w+b");
    if (file == NULL) error(214, "Couldn't create file");
    unsigned n = (unsigned)fwrite(addr, 1, len, file);
    fclose(file);
    if (n < len) error(189, "Couldn't write to file");
}

void *osopen(int type, char *p) {
    if (setup(path, p, ".bbc", '\0', NULL) == NULL) return 0;
    FILE *file = fopen(path, type == 0 ? "rb" : type == 1 ? "w+b" : "r+b");
    if (file == NULL) return NULL;
    for (int chan = MAX_PORTS + 1; chan <= MAX_PORTS + MAX_FILES; chan++) {
        if (filbuf[chan] == 0) {
            filbuf[chan] = file;
            *(int *)&fcbtab[chan - MAX_PORTS - 1] = 0;
            return (void *)(size_t)chan;
        }
    }
    fclose(file);
    error(192, "Too many open files");
    return NULL;
}

static void readb(FILE *context, unsigned char *buffer, FCB *pfcb) {
    if (context == NULL) error(222, "Invalid channel");
    fseek(context, (pfcb->p - pfcb->o) & 0xFF, SEEK_CUR);
    int amount = (int)fread(buffer, 1, 256, context);
    pfcb->p = 0;
    pfcb->o = amount & 0xFF;
    pfcb->w = 0;
    pfcb->f = (amount != 0);
    while (amount < 256) buffer[amount++] = 0;
}

static int writeb(FILE *context, unsigned char *buffer, FCB *pfcb) {
    if (pfcb->f >= 0) {
        pfcb->f = 0;
        return 0;
    }
    if (context == NULL) error(222, "Invalid channel");
    if (pfcb->f & 1) fseek(context, pfcb->o ? -pfcb->o : -256, SEEK_CUR);
    int amount = (int)fwrite(buffer, 1, pfcb->w ? pfcb->w : 256, context);
    pfcb->o = amount & 0xFF;
    pfcb->w = 0;
    pfcb->f = 1;
    return (amount == 0);
}

static int closeb(void *chan) {
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        int index = (size_t)chan - MAX_PORTS - 1;
        unsigned char *buffer = (unsigned char *)filbuf[0] + index * 0x100;
        FCB *pfcb = &fcbtab[index];
        FILE *handle = (FILE *)filbuf[(size_t)chan];
        if (writeb(handle, buffer, pfcb)) return 1;
    }
    int result = fclose(lookup(chan));
    if ((chan >= (void *)1) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) filbuf[(size_t)chan] = 0;
    return result;
}

unsigned char osbget(void *chan, int *peof) {
    unsigned char byte = 0;
    if (peof != NULL) *peof = 0;
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        int index = (size_t)chan - MAX_PORTS - 1;
        unsigned char *buffer = (unsigned char *)filbuf[0] + index * 0x100;
        FCB *pfcb = &fcbtab[index];
        if (pfcb->p == pfcb->o) {
            FILE *handle = (FILE *)filbuf[(size_t)chan];
            if (writeb(handle, buffer, pfcb)) error(189, "Couldn't write to file");
            readb(handle, buffer, pfcb);
            if ((pfcb->f & 1) == 0) {
                if (peof != NULL) *peof = 1;
                return 0;
            }
        }
        return buffer[pfcb->p++];
    }
    if ((0 == fread(&byte, 1, 1, lookup(chan))) && (peof != NULL)) *peof = 1;
    return byte;
}

void osbput(void *chan, unsigned char byte) {
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        int index = (size_t)chan - MAX_PORTS - 1;
        unsigned char *buffer = (unsigned char *)filbuf[0] + index * 0x100;
        FCB *pfcb = &fcbtab[index];
        if (pfcb->p == pfcb->o) {
            FILE *handle = (FILE *)filbuf[(size_t)chan];
            if (writeb(handle, buffer, pfcb)) error(189, "Couldn't write to file");
            readb(handle, buffer, pfcb);
        }
        buffer[pfcb->p++] = byte;
        pfcb->w = pfcb->p;
        pfcb->f |= 0x80;
        return;
    }
    if (0 == fwrite(&byte, 1, 1, lookup(chan))) error(189, "Couldn't write to file");
}

long long getptr(void *chan) {
    fseek(lookup(chan), 0, SEEK_CUR);
    long long ptr = ftell(lookup(chan));
    if (ptr == -1) error(189, "Couldn't read file pointer");
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        FCB *pfcb = &fcbtab[(size_t)chan - MAX_PORTS - 1];
        if (pfcb->o) ptr -= pfcb->o;
        else if (pfcb->f & 1) ptr -= 256;
        if (pfcb->p) ptr += pfcb->p;
        else if (pfcb->f & 0x81) ptr += 256;
    }
    return ptr;
}

void setptr(void *chan, long long ptr) {
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        int index = (size_t)chan - MAX_PORTS - 1;
        unsigned char *buffer = (unsigned char *)filbuf[0] + index * 0x100;
        FCB *pfcb = &fcbtab[index];
        FILE *handle = (FILE *)filbuf[(size_t)chan];
        if (writeb(handle, buffer, pfcb)) error(189, "Couldn't write to file");
        *(int *)pfcb = 0;
    }
    if (-1 == fseek(lookup(chan), (long)ptr, SEEK_SET)) error(189, "Couldn't set file pointer");
}

long long getext(void *chan) {
    FILE *file = lookup(chan);
    long long newptr = getptr(chan);
    fseek(file, 0, SEEK_CUR);
    long long ptr = ftell(file);
    fseek(file, 0, SEEK_END);
    long long size = ftell(file);
    if ((ptr == -1) || (size == -1)) error(189, "Couldn't set file pointer");
    fseek(file, (long)ptr, SEEK_SET);
    return newptr > size ? newptr : size;
}

void setext(void *chan, long long ptr) {
    (void)chan, (void)ptr;
    error(255, "Sorry, not implemented");
}

long long geteof(void *chan) {
    if ((chan > (void *)MAX_PORTS) && (chan <= (void *)(MAX_PORTS + MAX_FILES))) {
        FCB *pfcb = &fcbtab[(size_t)chan - MAX_PORTS - 1];
        if ((pfcb->p != 0) && (pfcb->o == 0) && ((pfcb->f) & 1)) return 0;
    }
    return -(getptr(chan) >= getext(chan));
}

void osshut(void *chan) {
    if (chan == NULL) {
        for (int c = MAX_PORTS + MAX_FILES; c > 0; c--)
            if (filbuf[c]) closeb((void *)(size_t)c);
        return;
    }
    if (closeb(chan)) error(189, "Couldn't close file");
}

/* ---- the start ---- */

int entry(void *immediate) {
    accs = (char *)userRAM;
    buff = (char *)accs + ACCSLEN;
    path = (char *)buff + 0x100;
    keystr = (char **)(path + 0x100);
    keybdq = (char *)keystr + 0x100;
    eventq = (void *)(keybdq + 0x100);
    filbuf[0] = (eventq + 0x200 / 4);
    farray = 1;
    fasize = MAX_PORTS + MAX_FILES + 4;
    vflags = UTF8;
    prand.l = (unsigned int)GetTicks();
    prand.h = (prand.l == 0);
    rnd();
    memset(keystr, 0, 256);
    xeqvdu(0x1700, 0, 0x1F);
    modechg(127);
    spchan = NULL;
    exchan = NULL;
    if (immediate == (void *)1) {
        text(szVersion);
        crlf();
        text(szNotice);
        crlf();
    }
    return basic(progRAM, userTOP, immediate);
}

/* a program in text (a .bas): read and tokenised into PAGE as LOAD does it,
 * lines without numbers numbered on from the last; 0 or an error's text */
static const char *load_text(FILE *f, unsigned char *esi, unsigned char *top) {
    unsigned short lino = 0;
    static char line[1024];          /* (ACCSLEN is 64 KB: not on the stack) */
    int truncated = 0;
    while (fgets(line, sizeof line - 2, f)) {
        size_t n = strlen(line);
        if (n && line[n - 1] != '\n' && !feof(f)) truncated = 1;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        line[n] = 0x0D, line[n + 1] = 0;
        lino++;
        int k = 0;
        sscanf(line, "%hu%n", &lino, &k);
        char *s = line + k;
        while (*s == ' ' || *s == '\t') s++;
        if (esi + 300 > top) return "the program is bigger than the memory";
        char *end = lexan(s, (char *)esi + 3, 1);
        const int len = (int)(end - (char *)esi);
        if (len > 255 || truncated) {
            static char why[48];
            snprintf(why, sizeof why, "line %u is too long", lino);
            return why;
        }
        *esi = (unsigned char)len;
        esi[1] = (unsigned char)lino;
        esi[2] = (unsigned char)(lino >> 8);
        esi += len;
    }
    *esi = 0;
    return NULL;
}

/* where the program failed, for the IDE (bbmain.c's report, through basic()) */
void frank_error(int line, const char *msg) {
    if (szCmdLine && *szCmdLine) {
        char file[256];
        snprintf(file, sizeof file, "%s", szCmdLine);
        char *sp = strchr(file, ' ');
        if (sp) *sp = 0;
        fk_error_at(file, line, msg);
    }
}

int main(int argc, char *argv[]) {
    uintptr_t lim;
    __asm volatile("mrs %0, msplim" : "=r"(lim));
    char here;
    frank_stack_low = lim ? (char *)lim + STACK_MARGIN : &here - 52 * 1024;
    /* BASIC's memory: from PSRAM, as much as there is up to RAM_MAX */
    MaximumRAM = RAM_MAX;
    while (MaximumRAM >= (intptr_t)RAM_MIN && !(userRAM = malloc((size_t)MaximumRAM + 256))) MaximumRAM /= 2;
    if (!userRAM) {
        fprintf(stderr, "bbcbasic: no memory\n");
        return 9;
    }
    userRAM = (void *)(((uintptr_t)userRAM + 255) & ~(uintptr_t)255);
    userTOP = (char *)userRAM + MaximumRAM;
    progRAM = (char *)userRAM + PAGE_OFFSET;
    szCmdLine = (char *)progRAM - 0x100;
    szTempDir = szCmdLine - 0x100;
    szUserDir = szTempDir - 0x100;
    szLibrary = szUserDir - 0x100;
    szLoadDir = szLibrary - 0x100;
    strcpy(szTempDir, "/frankdev/tmp/");
    strcpy(szUserDir, "/");
    strcpy(szLibrary, "/frankdev/lang/bbcbasic/lib/");
    if (getcwd(szLoadDir, 240)) {
        if (szLoadDir[strlen(szLoadDir) - 1] != '/') strcat(szLoadDir, "/");
    } else {
        strcpy(szLoadDir, "/");
    }
    *szCmdLine = 0;

    void *immediate = (void *)1;
    /* argv[0] is this interpreter; argv[1] the program, then its arguments */
    if (argc >= 2) {
        for (int i = 1; i < argc; i++) {
            if (i > 1) strcat(szCmdLine, " ");
            if (strlen(szCmdLine) + strlen(argv[i]) < 250) strcat(szCmdLine, argv[i]);
        }
        progRAM = (void *)(((intptr_t)szCmdLine + strlen(szCmdLine) + 256) & -256);
        FILE *f = fopen(argv[1], "rb");
        if (!f) {
            fprintf(stderr, "bbcbasic: %s: no such file\n", argv[1]);
            return 2;
        }
        /* tokenised (lines of length, number, tokens, 0x0D) or text */
        unsigned char *esi = progRAM;
        const size_t n = fread(progRAM, 1, (char *)userTOP - (char *)progRAM - 0x10000, f);
        ((char *)progRAM)[n] = 0;
        int tokenised = n > 0;
        while (tokenised && *esi && esi < (unsigned char *)progRAM + n) {
            esi += *esi;
            if (*(esi - 1) != 0x0D) tokenised = 0;
        }
        if (!tokenised) {
            fseek(f, 0, SEEK_SET);
            const char *why = load_text(f, progRAM, (unsigned char *)userTOP - 0x10000);
            if (why) {
                fclose(f);
                fprintf(stderr, "bbcbasic: %s: %s\n", argv[1], why);
                return 10;
            }
        }
        fclose(f);
        /* its directory: where @dir$ and relative names are */
        const char *sl = strrchr(argv[1], '/');
        if (sl && sl - argv[1] < 240) {
            memcpy(szLoadDir, argv[1], (size_t)(sl - argv[1] + 1));
            szLoadDir[sl - argv[1] + 1] = 0;
        }
        immediate = (void *)-1;       /* run it, and end with it */
    } else {
        *(char *)progRAM = 0;
    }
    frank_vdu_init();
    flags = 0;
    int r = entry(immediate);
    frank_vdu_end();
    if (r == 256) r = 0;       /* END */
    return r;
}
