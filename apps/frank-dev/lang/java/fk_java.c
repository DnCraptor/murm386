/*
 * frank-dev — the board's API for Java: the package fk (fk.Gfx.line(...),
 * fk.Text.puts(...), fk.Fk.beep(...)), native methods of miniJVM. The plain
 * part is made from <fk.h> by lang/common/fkapi.py (fkj_gen.h, and the
 * classes in build-lang/java/fk); the methods with structs are here.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <fk.h>

#include "jvm/jvm.h"
#include "jvm/jvm_util.h"

/* a String argument as C text (u: destroyed after the call) */
static const char *fkj_str(Runtime *runtime, int slot, Utf8String **u) {
    Instance *j = localvar_getRefer(runtime->localvar, slot);
    if (!j) return NULL;
    *u = utf8_create();
    if (!*u) return NULL;
    jstring_2_utf8(j, *u, runtime);
    return utf8_cstr(*u);
}

/* a byte[] argument */
static const void *fkj_buf(Runtime *runtime, int slot) {
    Instance *a = localvar_getRefer(runtime->localvar, slot);
    return a ? jarray_body(a) : NULL;
}

#include "fkj_gen.h"

/* ---- by hand: the results as int[] ---- */

static s32 ints(Runtime *runtime, int n, const int *v) {
    Instance *a = jarray_create_by_type_index(runtime, n, DATATYPE_INT);
    if (!a) return exception_throw_out_of_memory(runtime);
    for (int i = 0; i < n; i++) ((s32 *) jarray_body(a))[i] = v[i];
    push_ref(runtime->stack, a);
    return 0;
}

/* {code, mods, hid}: code is the character (or an FK_KEY_) */
static s32 m_key(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_key_t k;
    if (!fk_key_get(&k)) {
        push_ref(runtime->stack, NULL);
        return 0;
    }
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(runtime, 3, v);
}
static s32 m_key_wait(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_key_t k;
    fflush(stdout);
    fk_key_wait(&k);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    return ints(runtime, 3, v);
}
/* {hid, down, mods} */
static s32 m_key_event(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_keyev_t e;
    if (!fk_key_event(&e)) {
        push_ref(runtime->stack, NULL);
        return 0;
    }
    const int v[3] = {e.hid, e.down, e.mods};
    return ints(runtime, 3, v);
}
/* {x, y, buttons, wheel} */
static s32 m_mouse(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) {
        push_ref(runtime->stack, NULL);
        return 0;
    }
    return ints(runtime, 4, v);
}
/* {w, h, bpp, pitch, psram, doubled}, or null in text */
static s32 m_gfx_info(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) {
        push_ref(runtime->stack, NULL);
        return 0;
    }
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    return ints(runtime, 6, v);
}
/* {year, month, day, hour, minute, second}, or null */
static s32 m_rtc_get(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_time_t t;
    if (fk_rtc_get(&t)) {
        push_ref(runtime->stack, NULL);
        return 0;
    }
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return ints(runtime, 6, v);
}
static s32 m_rtc_set(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    Instance *a = localvar_getRefer(runtime->localvar, 0);
    int v[6] = {0};
    for (int i = 0; a && i < 6 && i < jarray_length(a); i++) v[i] = ((s32 *) jarray_body(a))[i];
    const fk_time_t t = {v[0], v[1], v[2], v[3], v[4], v[5]};
    push_int(runtime->stack, fk_rtc_set(&t));
    return 0;
}
/* {state, position ms, length ms} */
static s32 m_music_info(Runtime *runtime, JClass *clazz) {
    (void)clazz;
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int) m.pos_ms, (int) m.len_ms};
    return ints(runtime, 3, v);
}

static java_native_method by_hand[] = {
    {"fk/Fk", "key", "()[I", m_key},
    {"fk/Fk", "keyWait", "()[I", m_key_wait},
    {"fk/Fk", "keyEvent", "()[I", m_key_event},
    {"fk/Fk", "mouse", "()[I", m_mouse},
    {"fk/Gfx", "info", "()[I", m_gfx_info},
    {"fk/Rtc", "get", "()[I", m_rtc_get},
    {"fk/Rtc", "set", "([I)I", m_rtc_set},
    {"fk/Music", "info", "()[I", m_music_info},
};

/* from jvm_init (jvm.c), with the JVM's own libraries */
void reg_frank_native_lib(MiniJVM *jvm) {
    native_reg_lib(jvm, fkj_gen_methods, sizeof fkj_gen_methods / sizeof fkj_gen_methods[0]);
    native_reg_lib(jvm, by_hand, sizeof by_hand / sizeof by_hand[0]);
}
