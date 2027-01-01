/*
 * frank-dev — MicroPython as a program on the card:
 *
 *   micropython.elf [script.py [args]]    the script, or the REPL
 *
 * The heap is as much PSRAM as there is up to 4 MB; the stack the run's,
 * whose bottom the processor's stack limit gives (MSPLIM). A script that
 * fails shows its traceback and tells the IDE where (fk_error_at).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#include "py/builtin.h"
#include "py/compile.h"
#include "py/gc.h"
#include "py/mperrno.h"
#include "py/runtime.h"
#include "py/stackctrl.h"
#include "shared/runtime/gchelper.h"
#include "shared/runtime/pyexec.h"

#define HEAP_MAX (4u << 20)
#define HEAP_MIN (128u << 10)

static const char *script;

void gc_collect(void) {
    gc_collect_start();
    gc_helper_collect_regs_and_stack();
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    printf("micropython: an exception with no handler (%p)\n", val);
    exit(1);
}

void NORETURN __fatal_error(const char *msg) {
    printf("micropython: %s\n", msg);
    exit(1);
    for (;;) {}
}

#ifndef NDEBUG
void MP_WEAK __assert_func(const char *file, int line, const char *func, const char *expr) {
    printf("Assertion '%s' failed, at file %s:%d\n", expr, file, line);
    __fatal_error("assertion failed");
}
#endif

/* the traceback, and its line in the script for the IDE */
static void report(mp_obj_t exc) {
    mp_obj_print_exception(&mp_plat_print, exc);
    size_t n, *v;
    mp_obj_exception_get_traceback(exc, &n, &v);
    int line = 0;
    const char *file = script;
    for (size_t i = 0; i + 2 < n; i += 3) {     /* the innermost entry first */
        const char *f = qstr_str((qstr)v[i]);
        if (script && !strcmp(f, script)) {
            line = (int)v[i + 1];
            break;
        }
        if (!line) line = (int)v[i + 1], file = f;
    }
    vstr_t msg;
    vstr_init(&msg, 64);
    mp_print_t pr;
    vstr_init_print(&msg, 64, &pr);
    mp_obj_print_helper(&pr, exc, PRINT_EXC);
    fk_error_at(file, line, vstr_null_terminated_str(&msg));
}

static int run_file(const char *path) {
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        mp_lexer_t *lex = mp_lexer_new_from_file(qstr_from_str(path));
        qstr src = lex->source_name;
        mp_parse_tree_t pt = mp_parse(lex, MP_PARSE_FILE_INPUT);
        mp_obj_t f = mp_compile(&pt, src, false);
        mp_call_function_0(f);
        nlr_pop();
        return 0;
    }
    mp_obj_t exc = MP_OBJ_FROM_PTR(nlr.ret_val);
    if (mp_obj_is_subclass_fast(MP_OBJ_FROM_PTR(mp_obj_get_type(exc)), MP_OBJ_FROM_PTR(&mp_type_SystemExit))) {
        mp_obj_t code = mp_obj_exception_get_value(exc);
        if (code == mp_const_none) return 0;
        if (mp_obj_is_int(code)) return (int)mp_obj_get_int(code);
        mp_obj_print(code, PRINT_STR);
        printf("\n");
        return 1;
    }
    report(exc);
    return 1;
}

int main(int argc, char **argv) {
    mp_stack_ctrl_init();
    uintptr_t lim;
    __asm volatile("mrs %0, msplim" : "=r"(lim));
    char here;
    mp_stack_set_limit(lim ? (mp_uint_t)(&here - (char *)lim) - 4096 : 48 * 1024);

    size_t size = HEAP_MAX;
    char *heap = NULL;
    while (size >= HEAP_MIN && !(heap = malloc(size))) size /= 2;
    if (!heap) {
        printf("micropython: no memory\n");
        return 1;
    }
    gc_init(heap, heap + size);
    mp_init();

    /* sys.path: the script's directory first, then the card's library */
    mp_obj_list_append(mp_sys_path, MP_OBJ_NEW_QSTR(MP_QSTR_));
    mp_obj_list_append(mp_sys_path, MP_OBJ_NEW_QSTR(qstr_from_str("/frankdev/lang/micropython/lib")));
    for (int i = 1; i < argc; i++) mp_obj_list_append(mp_sys_argv, mp_obj_new_str(argv[i], strlen(argv[i])));

    int r = 0;
    if (argc > 1) {
        script = argv[1];
        r = run_file(script);
    } else {
        pyexec_friendly_repl();
    }
    fflush(stdout);
    gc_sweep_all();
    mp_deinit();
    free(heap);
    return r;
}
