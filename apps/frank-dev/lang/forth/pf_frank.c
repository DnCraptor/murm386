/*
 * frank-dev — pForth (Phil Burk's, third_party/pforth, 0BSD) as a program on
 * the card:
 *
 *   pforth.elf [file.fth [args]]    the file INCLUDEd, or the Forth prompt
 *
 * The dictionary is /frankdev/lang/forth/pforth.dic, which the first run
 * builds from fth/system.fth (a few seconds) when it is not there. Terminal
 * I/O is fk's keys and the screen. The board's API, any of it, by name:
 *
 *   S" fk_beep" FK-SYM  ( fn )      a firmware function's address (0: none)
 *   660 100 fn CALL2 DROP           CALL0 .. CALL6: n arguments, one result
 *                                   (CALL5, CALL6 and CALL7 in fk.fth, over FKA! and FKCALL)
 *   S" hello" FK-Z  ( z-addr )      a counted Forth string as a C string
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fk.h>

#include "pf_all.h"

#define HOME "/frankdev/lang/forth"

/* ---- terminal I/O ---- */

int sdTerminalOut(char c) { return putchar(c); }
/* the keys are not echoed by fk: Forth's ACCEPT echoes them through this */
int sdTerminalEcho(char c) {
    if (c == '\b' || c == 0x7F) return fputs("\b \b", stdout);
    return putchar(c);
}
int sdTerminalFlush(void) { return fflush(stdout); }

static unsigned char kq[8];
static int kn;

static void take(const fk_key_t *k) {
    const unsigned c = k->code;
    if (c == FK_KEY_ENTER) kq[kn++] = '\r';
    else if (c == FK_KEY_BS) kq[kn++] = 8;
    else if (c < 0x80) kq[kn++] = (unsigned char)c;
    else if (c < 0x800) kq[kn++] = (unsigned char)(0xC0 | c >> 6), kq[kn++] = (unsigned char)(0x80 | (c & 0x3F));
    else if (c < 0x110000) {
        kq[kn++] = (unsigned char)(0xE0 | c >> 12);
        kq[kn++] = (unsigned char)(0x80 | ((c >> 6) & 0x3F));
        kq[kn++] = (unsigned char)(0x80 | (c & 0x3F));
    }
}

int sdTerminalIn(void) {
    fflush(stdout);
    while (!kn) {
        fk_key_t k;
        fk_key_wait(&k);
        take(&k);
    }
    const int c = kq[0];
    memmove(kq, kq + 1, (size_t)--kn);
    return c;
}

int sdQueryTerminal(void) {
    fk_yield();
    if (kn) return -1;
    fk_key_t k;
    if (fk_key_get(&k)) take(&k);
    return kn ? -1 : 0;
}

void sdTerminalInit(void) {}
void sdTerminalTerm(void) {}
cell_t sdSleepMillis(cell_t msec) {
    fk_sleep_ms((unsigned)msec);
    return 0;
}

/* ---- the custom words: the board's functions by name ---- */

typedef cell_t (*fn0)(void);
typedef cell_t (*fn1)(cell_t);
typedef cell_t (*fn2)(cell_t, cell_t);
typedef cell_t (*fn3)(cell_t, cell_t, cell_t);
typedef cell_t (*fn4)(cell_t, cell_t, cell_t, cell_t);
typedef cell_t (*fn5)(cell_t, cell_t, cell_t, cell_t, cell_t);
typedef cell_t (*fn6)(cell_t, cell_t, cell_t, cell_t, cell_t, cell_t);

/* (c-addr u -- C string), from a few rotating buffers */
static cell_t fkz(cell_t addr, cell_t len) {
    static char buf[4][256];
    static int i;
    char *b = buf[i++ & 3];
    if (len < 0) len = 0;
    if (len > 255) len = 255;
    memcpy(b, (const char *)addr, (size_t)len);
    b[len] = 0;
    return (cell_t)b;
}
static cell_t fksym(cell_t addr, cell_t len) { return (cell_t)fk_sym((const char *)fkz(addr, len)); }
static cell_t call0(cell_t f) { return f ? ((fn0)f)() : 0; }
static cell_t call1(cell_t a, cell_t f) { return f ? ((fn1)f)(a) : 0; }
static cell_t call2(cell_t a, cell_t b, cell_t f) { return f ? ((fn2)f)(a, b) : 0; }
static cell_t call3(cell_t a, cell_t b, cell_t c, cell_t f) { return f ? ((fn3)f)(a, b, c) : 0; }
static cell_t call4(cell_t a, cell_t b, cell_t c, cell_t d, cell_t f) { return f ? ((fn4)f)(a, b, c, d) : 0; }
/* more than four arguments: pForth's glue passes five cells at most, so they
 * are stored first (FKA!) and the call made with their count (FKCALL); CALL5
 * and CALL6 are Forth words over these (fk.fth, in the dictionary) */
static cell_t fka[8];
static cell_t fka_store(cell_t x, cell_t n) {
    if (n >= 0 && n < 8) fka[n] = x;
    return 0;
}
static cell_t fkcall(cell_t n, cell_t f) {
    if (!f) return 0;
    switch (n) {
        case 5: return ((fn5)f)(fka[0], fka[1], fka[2], fka[3], fka[4]);
        case 6: return ((fn6)f)(fka[0], fka[1], fka[2], fka[3], fka[4], fka[5]);
        default: return ((cell_t (*)(cell_t, cell_t, cell_t, cell_t, cell_t, cell_t, cell_t, cell_t))f)(
            fka[0], fka[1], fka[2], fka[3], fka[4], fka[5], fka[6], fka[7]);
    }
}

CFunc0 CustomFunctionTable[] = {(CFunc0)fksym, (CFunc0)fkz,   (CFunc0)call0,     (CFunc0)call1, (CFunc0)call2,
                                (CFunc0)call3, (CFunc0)call4, (CFunc0)fka_store, (CFunc0)fkcall};

Err CompileCustomFunctions(void) {
    static const struct { const char *name; int args; } w[] = {{"FK-SYM", 2}, {"FK-Z", 2},   {"CALL0", 1},
                                                              {"CALL1", 2},  {"CALL2", 3},  {"CALL3", 4},
                                                              {"CALL4", 5},  {"FKA!", 2},   {"FKCALL", 2}};
    for (int i = 0; i < 9; i++) {
        const Err err = CreateGlueToC(w[i].name, i, i == 7 ? C_RETURNS_VOID : C_RETURNS_VALUE, w[i].args);   /* FKA!: nothing */
        if (err < 0) return err;
    }
    return 0;
}

/* what pForth's files want and the board's C library has not */
FILE *tmpfile(void) { return fopen("/frankdev/tmp/pforth.tmp", "w+b"); }
FILE *freopen(const char *path, const char *mode, FILE *f) {
    if (f) fclose(f);
    return fopen(path, mode);
}

/* ---- the start ---- */

int main(int argc, char **argv) {
    char cwd[256];
    if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
    struct stat st;
    if (stat(HOME "/pforth.dic", &st)) {
        printf("pForth: building its dictionary (once): " HOME "/pforth.dic\n");
        chdir(HOME "/fth");
        const ThrowCode r = pfDoForth(NULL, "system.fth", 1);
        rename(HOME "/fth/pforth.dic", HOME "/pforth.dic");
        chdir(cwd);
        if (r || stat(HOME "/pforth.dic", &st)) {
            printf("pForth: the dictionary could not be built (%d)\n", (int)r);
            return 1;
        }
    }
    pfSetQuiet(argc > 1);
    const ThrowCode r = pfDoForth(HOME "/pforth.dic", argc > 1 ? argv[1] : NULL, 0);
    return (int)r;
}
