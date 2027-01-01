/*
 * frank-dev — Tcl: Jim Tcl (Steve Bennett's and its authors', third_party/jimtcl,
 * BSD-2) as a program on the card, its single-file build with the standard
 * extensions (files, glob, regexp, clock, array, the Tcl compatibility
 * procs; exec without processes fails):
 *
 *   tcl.elf script.tcl [args]    the script
 *   tcl.elf                      jimsh's prompt
 *
 * The board's API as commands: fk::gfx::line 0 0 319 239 15, fk::text::puts,
 * fk::beep 440 100, fk::key ({code mods hid} or {}), the constants as
 * $::fk::KEY_UP. An error tells the IDE its file and line.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define main jimsh_main
#include "jimsh0.c"
#undef main

#include <fk.h>

#include "fkt_gen.h"

/* from JimInvokeCommand, every 1024 commands: the board's turn every 5 ms */
void frank_jim_poll(void) {
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (now < next) return;
    next = now + 5000;
    fk_yield();
}

/* "FILE:LINE: Error: message" (jimsh's error message): the IDE goes there */
void frank_tcl_error(const char *msg) {
    char file[160], text[160];
    int line;
    if (sscanf(msg, "%159[^:]:%d: Error: %159[^\n]", file, &line, text) == 3) fk_error_at(file, line, text);
    else {
        snprintf(text, sizeof text, "%s", msg);
        char *nl = strchr(text, '\n');
        if (nl) *nl = 0;
        fk_error_at(NULL, 0, text);
    }
}

/* ---- by hand: the results as lists ---- */

static int ints(Jim_Interp *interp, int n, const int *v) {
    Jim_Obj *l = Jim_NewListObj(interp, NULL, 0);
    for (int i = 0; i < n; i++) Jim_ListAppendElement(interp, l, Jim_NewIntObj(interp, v[i]));
    Jim_SetResult(interp, l);
    return JIM_OK;
}

/* {code mods hid}, or {}: code is the character, or one of $::fk::KEY_... */
static int c_key(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_key_t k;
    if (!fk_key_get(&k)) return JIM_OK;
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(interp, 3, v);
}
static int c_key_wait(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_key_t k;
    fflush(stdout);
    fk_key_wait(&k);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(interp, 3, v);
}
/* {hid down mods}, or {} */
static int c_key_event(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_keyev_t e;
    if (!fk_key_event(&e)) return JIM_OK;
    const int v[3] = {e.hid, e.down, e.mods};
    return ints(interp, 3, v);
}
/* {x y buttons wheel}, or {} */
static int c_mouse(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) return JIM_OK;
    return ints(interp, 4, v);
}
/* {w h bpp pitch psram doubled}, or {} in text */
static int c_gfx_info(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return JIM_OK;
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    return ints(interp, 6, v);
}
/* {year month day hour minute second}, or {} */
static int c_rtc_get(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_time_t t;
    if (fk_rtc_get(&t)) return JIM_OK;
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return ints(interp, 6, v);
}
static int c_rtc_set(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    if (argc != 7) {
        Jim_WrongNumArgs(interp, 1, argv, "year month day hour minute second");
        return JIM_ERR;
    }
    jim_wide v[6];
    for (int i = 0; i < 6; i++)
        if (Jim_GetWide(interp, argv[i + 1], &v[i]) != JIM_OK) return JIM_ERR;
    const fk_time_t t = {(int) v[0], (int) v[1], (int) v[2], (int) v[3], (int) v[4], (int) v[5]};
    Jim_SetResultInt(interp, fk_rtc_set(&t));
    return JIM_OK;
}
/* {state position_ms length_ms} */
static int c_music_info(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    (void) argc, (void) argv;
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int) m.pos_ms, (int) m.len_ms};
    return ints(interp, 3, v);
}

/* from Jim_InitStaticExtensions */
int frank_tcl_init(Jim_Interp *interp) {
    fkt_gen_init(interp);
    Jim_CreateCommand(interp, "fk::key", c_key, NULL, NULL);
    Jim_CreateCommand(interp, "fk::key_wait", c_key_wait, NULL, NULL);
    Jim_CreateCommand(interp, "fk::key_event", c_key_event, NULL, NULL);
    Jim_CreateCommand(interp, "fk::mouse", c_mouse, NULL, NULL);
    Jim_CreateCommand(interp, "fk::gfx::info", c_gfx_info, NULL, NULL);
    Jim_CreateCommand(interp, "fk::rtc::get", c_rtc_get, NULL, NULL);
    Jim_CreateCommand(interp, "fk::rtc::set", c_rtc_set, NULL, NULL);
    Jim_CreateCommand(interp, "fk::music::info", c_music_info, NULL, NULL);
    return JIM_OK;
}

int main(int argc, char **argv) {
    char *v[64];
    int n = 0;
    v[n++] = "tcl";
    for (int i = 1; i < argc && n < 63; i++) v[n++] = argv[i];
    v[n] = NULL;
    return jimsh_main(n, v);
}
