/*
 * frank-dev — Berry (Guan Wenliang's and its contributors', third_party/berry,
 * MIT) as a program on the card:
 *
 *   berry.elf script.be [args]    the script (_argv its arguments)
 *   berry.elf                     Berry's prompt
 *
 * import fk is the board's API (fk.gfx.line(0, 0, 319, 239, 15), fk.text.puts,
 * fk.beep(440, 100), fk.key() as [code, mods, hid] or nil, fk.KEY_UP): fk.be in
 * /frankdev/lang/berry arranges the natives registered here. An error tells
 * the IDE its file and line.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#include "be_repl.h"
#include "berry.h"

#define LIB "/frankdev/lang/berry"

static const void *fkb_buf(bvm *vm, int i) {
    size_t n;
    return be_isbytes(vm, i) ? be_tobytes(vm, i, &n) : be_tostring(vm, i);
}

#include "fkb_gen.h"

/* from a loop's backward jump (be_vm.c), every 1024: the board's turn every 5 ms */
void frank_berry_poll(void) {
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (now < next) return;
    next = now + 5000;
    fk_yield();
}

/* what Berry writes while an error is told (be_port.c's be_writebuffer) */
static int hearing;
static char heard[1024];
static size_t heard_n;
void frank_berry_heard(const char *b, size_t n) {
    if (!hearing) return;
    while (n-- && heard_n < sizeof heard - 1) heard[heard_n++] = *b++;
    heard[heard_n] = 0;
}

/* the exception's type and value on the stack: printed, and the IDE told
 * where (the traceback's first "file:line:"; a syntax error's own message) */
static void tell(bvm *vm) {
    char what[200];
    snprintf(what, sizeof what, "%s: %s", be_tostring(vm, -2), be_tostring(vm, -1));
    heard_n = 0, heard[0] = 0, hearing = 1;
    be_dumpexcept(vm);
    hearing = 0;
    char file[160], text[160];
    int line;
    const char *colon = strchr(what, ':');
    /* "syntax_error: script.be:3: unexpected symbol..." */
    if (colon && sscanf(colon + 2, "%159[^:]:%d: %159[^\n]", file, &line, text) == 3) {
        fk_error_at(file, line, text);
        return;
    }
    /* "\tscript.be:3: in function `f`" */
    for (char *p = heard; (p = strchr(p, '\t')); p++)
        if (sscanf(p + 1, "%159[^:]:%d:", file, &line) == 2 && file[0] != '<') {
            fk_error_at(file, line, what);
            return;
        }
    fk_error_at(NULL, 0, what);
}

/* ---- by hand: the results as lists ---- */

static int ints(bvm *vm, int n, const int *v) {
    be_newobject(vm, "list");
    for (int i = 0; i < n; i++) {
        be_pushint(vm, v[i]);
        be_data_push(vm, -2);
        be_pop(vm, 1);
    }
    be_pop(vm, 1);
    be_return(vm);
}

/* [code, mods, hid], or nil: code is the character, or one of fk.KEY_... */
static int n_key(bvm *vm) {
    fk_key_t k;
    if (!fk_key_get(&k)) be_return_nil(vm);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(vm, 3, v);
}
static int n_key_wait(bvm *vm) {
    fk_key_t k;
    fflush(stdout);
    fk_key_wait(&k);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(vm, 3, v);
}
/* [hid, down, mods], or nil */
static int n_key_event(bvm *vm) {
    fk_keyev_t e;
    if (!fk_key_event(&e)) be_return_nil(vm);
    const int v[3] = {e.hid, e.down, e.mods};
    return ints(vm, 3, v);
}
/* [x, y, buttons, wheel], or nil */
static int n_mouse(bvm *vm) {
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) be_return_nil(vm);
    return ints(vm, 4, v);
}
/* [w, h, bpp, pitch, psram, doubled], or nil in text */
static int n_gfx_info(bvm *vm) {
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) be_return_nil(vm);
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    return ints(vm, 6, v);
}
/* [year, month, day, hour, minute, second], or nil */
static int n_rtc_get(bvm *vm) {
    fk_time_t t;
    if (fk_rtc_get(&t)) be_return_nil(vm);
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return ints(vm, 6, v);
}
static int n_rtc_set(bvm *vm) {
    if (be_top(vm) != 6) be_raise(vm, "type_error", "fk.rtc.set(year, month, day, hour, minute, second)");
    const fk_time_t t = {(int) be_toint(vm, 1), (int) be_toint(vm, 2), (int) be_toint(vm, 3),
                         (int) be_toint(vm, 4), (int) be_toint(vm, 5), (int) be_toint(vm, 6)};
    be_pushint(vm, fk_rtc_set(&t));
    be_return(vm);
}
/* [state, position_ms, length_ms] */
static int n_music_info(bvm *vm) {
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int) m.pos_ms, (int) m.len_ms};
    return ints(vm, 3, v);
}

/* ---- the prompt ---- */

static char *get_line(const char *prompt) {
    static char buffer[1000];
    fputs(prompt, stdout);
    fflush(stdout);
    if (!fgets(buffer, sizeof buffer, stdin)) return NULL;
    buffer[strcspn(buffer, "\n")] = 0;
    return buffer;
}
static void free_line(char *p) { (void) p; }

int main(int argc, char **argv) {
    bvm *vm = be_vm_new();
    be_module_path_set(vm, LIB);
    fkb_gen_init(vm);
    be_regfunc(vm, "fk_key", n_key);
    be_regfunc(vm, "fk_key_wait", n_key_wait);
    be_regfunc(vm, "fk_key_event", n_key_event);
    be_regfunc(vm, "fk_mouse", n_mouse);
    be_regfunc(vm, "fk_gfx_info", n_gfx_info);
    be_regfunc(vm, "fk_rtc_get", n_rtc_get);
    be_regfunc(vm, "fk_rtc_set", n_rtc_set);
    be_regfunc(vm, "fk_music_info", n_music_info);
    /* _argv: the script and its arguments, as Berry's own main gives them */
    be_newobject(vm, "list");
    for (int i = 1; i < argc; i++) {
        be_pushstring(vm, argv[i]);
        be_data_push(vm, -2);
        be_pop(vm, 1);
    }
    be_pop(vm, 1);
    be_setglobal(vm, "_argv");
    be_pop(vm, 1);
    int r = 0;
    if (argc > 1) {
        /* the script's directory too, for its own modules */
        char dir[256];
        snprintf(dir, sizeof dir, "%s", argv[1]);
        char *slash = strrchr(dir, '/');
        if (slash) *slash = 0, be_module_path_set(vm, dir);
        int res = be_loadfile(vm, argv[1]);
        if (res == BE_OK) res = be_pcall(vm, 0);
        if (res == BE_EXCEPTION) {
            tell(vm);
            r = 1;
        } else if (res == BE_IO_ERROR) {
            printf("berry: %s: %s\n", argv[1], be_tostring(vm, -1));
            r = 2;
        } else if (res != BE_OK) {
            printf("berry: out of memory\n");
            r = 3;
        }
    } else {
        printf("Berry %s for frank-dev: import fk; Ctrl+D ends.\n", BERRY_VERSION);
        be_repl(vm, get_line, free_line);
    }
    fflush(stdout);
    be_vm_delete(vm);
    return r;
}
