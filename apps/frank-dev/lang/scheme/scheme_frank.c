/*
 * frank-dev — Scheme: s7 (Bill Schottstaedt's, third_party/s7, 0-clause BSD) as
 * a program on the card: R7RS with s7's extensions (hash tables, vectors of
 * all kinds, define-macro, first-class environments, exact rationals, 64-bit
 * integers, format), no complex numbers or big integers:
 *
 *   scheme.elf script.scm [args]    the script ((command-line) its words)
 *   scheme.elf                      a prompt: lines until the brackets close
 *
 * The board's API as functions: (fk-gfx-line 0 0 319 239 15), (fk-text-puts
 * ...), (fk-beep 440 100), (fk-key) as (code mods hid) or #f, fk-KEY-UP. An
 * error no one catches tells the IDE its file and line.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#include "s7.h"

static s7_int fks_int(s7_scheme *sc, s7_pointer x) {
    return s7_is_integer(x) ? s7_integer(x) : (s7_int) s7_number_to_real(sc, x);
}

#include "fks_gen.h"

/* ---- by hand: the results as lists ---- */

static s7_pointer ints(s7_scheme *sc, int n, const int *v) {
    s7_pointer l = s7_nil(sc);
    for (int i = n - 1; i >= 0; i--) l = s7_cons(sc, s7_make_integer(sc, v[i]), l);
    return l;
}

/* (code mods hid), or #f: code is the character, or one of fk-KEY-... */
static s7_pointer f_key(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_key_t k;
    if (!fk_key_get(&k)) return s7_f(sc);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(sc, 3, v);
}
static s7_pointer f_key_wait(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_key_t k;
    fflush(stdout);
    fk_key_wait(&k);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(sc, 3, v);
}
/* (hid down mods), or #f */
static s7_pointer f_key_event(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_keyev_t e;
    if (!fk_key_event(&e)) return s7_f(sc);
    const int v[3] = {e.hid, e.down, e.mods};
    return ints(sc, 3, v);
}
/* (x y buttons wheel), or #f */
static s7_pointer f_mouse(s7_scheme *sc, s7_pointer args) {
    (void) args;
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) return s7_f(sc);
    return ints(sc, 4, v);
}
/* (w h bpp pitch psram doubled), or #f in text */
static s7_pointer f_gfx_info(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return s7_f(sc);
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    return ints(sc, 6, v);
}
/* (year month day hour minute second), or #f */
static s7_pointer f_rtc_get(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_time_t t;
    if (fk_rtc_get(&t)) return s7_f(sc);
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return ints(sc, 6, v);
}
static s7_pointer f_rtc_set(s7_scheme *sc, s7_pointer args) {
    int v[6];
    for (int i = 0; i < 6; i++, args = s7_cdr(args)) {
        if (!s7_is_real(s7_car(args))) return s7_wrong_type_arg_error(sc, "fk-rtc-set", i + 1, s7_car(args), "a number");
        v[i] = (int) fks_int(sc, s7_car(args));
    }
    const fk_time_t t = {v[0], v[1], v[2], v[3], v[4], v[5]};
    return s7_make_integer(sc, fk_rtc_set(&t));
}
/* (state position-ms length-ms) */
static s7_pointer f_music_info(s7_scheme *sc, s7_pointer args) {
    (void) args;
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int) m.pos_ms, (int) m.len_ms};
    return ints(sc, 3, v);
}

/* ---- the board's turn, errors ---- */

/* s7's begin hook, often: the board's turn every 5 ms */
static void begin_hook(s7_scheme *sc, bool *stop) {
    (void) sc, (void) stop;
    static unsigned tick;
    static unsigned long long next;
    if (++tick & 255) return;
    const unsigned long long now = fk_time_us();
    if (now < next) return;
    next = now + 5000;
    fk_yield();
}

/* (frank-error type message file line), from *error-hook*: for the IDE */
static int failed;
static s7_pointer f_error(s7_scheme *sc, s7_pointer args) {
    char msg[200];
    const char *type = s7_is_string(s7_car(args)) ? s7_string(s7_car(args)) : "error";
    const char *text = s7_is_string(s7_cadr(args)) ? s7_string(s7_cadr(args)) : "";
    snprintf(msg, sizeof msg, "%s: %s", type, text);
    const s7_pointer file = s7_caddr(args), line = s7_cadddr(args);
    failed = 1;
    /* (with a hook there, s7 prints nothing itself) */
    fflush(stdout);
    if (s7_is_string(file) && s7_is_integer(line) && s7_integer(line) > 0)
        fprintf(stderr, ";%s\n;    %s, line %d\n", msg, s7_string(file), (int) s7_integer(line));
    else
        fprintf(stderr, ";%s\n", msg);
    if (s7_is_string(file) && s7_is_integer(line) && s7_integer(line) > 0)
        fk_error_at(s7_string(file), (int) s7_integer(line), msg);
    else
        fk_error_at(NULL, 0, msg);
    return s7_unspecified(sc);
}

static const char error_hook[] =
    "(set! (hook-functions *error-hook*)"
    "  (list (lambda (h)"
    "    (let* ((d (h 'data))"
    "           (m (if (and (pair? d) (string? (car d)))"
    "                  (catch #t (lambda () (apply format #f d)) (lambda args (object->string d)))"
    "                  (object->string d))))"
    "      (frank-error (symbol->string (h 'type)) m ((owlet) 'error-file) ((owlet) 'error-line))))))";

/* ---- the prompt ---- */

static int depth_of(const char *s, int depth) {
    int in_str = 0;
    for (; *s; s++) {
        if (in_str) {
            if (*s == '\\' && s[1]) s++;
            else if (*s == '"') in_str = 0;
        } else if (*s == '"') in_str = 1;
        else if (*s == ';') break;
        else if (*s == '(' || *s == '[') depth++;
        else if (*s == ')' || *s == ']') depth--;
    }
    return depth;
}

static void repl(s7_scheme *sc) {
    printf("s7 Scheme %s for frank-dev: (fk-beep 440 100); Ctrl+D ends.\n", S7_VERSION);
    static char src[8192], line[512];
    for (;;) {
        size_t len = 0;
        int depth = 0;
        do {
            fputs(len ? "  " : "> ", stdout);
            fflush(stdout);
            if (!fgets(line, sizeof line, stdin)) return;
            depth = depth_of(line, depth);
            const size_t n = strlen(line);
            if (len + n < sizeof src) memcpy(src + len, line, n + 1), len += n;
        } while (depth > 0);
        if (!len || strspn(src, " \t\r\n") == len) continue;
        const s7_pointer r = s7_eval_c_string(sc, src);
        if (r != s7_unspecified(sc)) {
            char *t = s7_object_to_c_string(sc, r);
            puts(t);
            free(t);
        }
    }
}

int main(int argc, char **argv) {
    s7_scheme *sc = s7_init();
    fks_gen_init(sc);
    s7_define_function(sc, "fk-key", f_key, 0, 0, false, "(fk-key) (code mods hid) or #f");
    s7_define_function(sc, "fk-key-wait", f_key_wait, 0, 0, false, "(fk-key-wait) (code mods hid)");
    s7_define_function(sc, "fk-key-event", f_key_event, 0, 0, false, "(fk-key-event) (hid down mods) or #f");
    s7_define_function(sc, "fk-mouse", f_mouse, 0, 0, false, "(fk-mouse) (x y buttons wheel) or #f");
    s7_define_function(sc, "fk-gfx-info", f_gfx_info, 0, 0, false, "(fk-gfx-info) (w h bpp pitch psram doubled) or #f");
    s7_define_function(sc, "fk-rtc-get", f_rtc_get, 0, 0, false, "(fk-rtc-get) (year month day hour minute second) or #f");
    s7_define_function(sc, "fk-rtc-set", f_rtc_set, 6, 0, false, "(fk-rtc-set year month day hour minute second)");
    s7_define_function(sc, "fk-music-info", f_music_info, 0, 0, false, "(fk-music-info) (state position-ms length-ms)");
    s7_define_function(sc, "frank-error", f_error, 4, 0, false, "(frank-error type message file line)");
    s7_eval_c_string(sc, error_hook);
    s7_set_begin_hook(sc, begin_hook);
    if (argc > 1) {
        /* (command-line): the script and its arguments */
        s7_pointer l = s7_nil(sc);
        for (int i = argc - 1; i >= 1; i--) l = s7_cons(sc, s7_make_string(sc, argv[i]), l);
        s7_define_variable(sc, "*frank-argv*", l);
        s7_eval_c_string(sc, "(define (command-line) *frank-argv*)");
        if (!s7_load(sc, argv[1])) {
            printf("scheme: %s: no such file\n", argv[1]);
            return 2;
        }
    } else {
        repl(sc);
        failed = 0;   /* (the prompt's mistakes were its own) */
    }
    fflush(stdout);
    return failed ? 1 : 0;
}
