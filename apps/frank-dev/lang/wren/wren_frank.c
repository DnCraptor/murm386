/*
 * frank-dev — Wren (Robert Nystrom's, third_party/wren, MIT) as a program on
 * the card:
 *
 *   wren.elf [script.wren [args]]    the script, or a prompt
 *
 * System.print to the screen; import "x" reads x.wren from the script's
 * directory, then /frankdev/lang/wren; import "fk" is the board's API as
 * classes of static methods: Gfx.line(0, 0, 319, 239, 15), Text.put(...),
 * Fk.beep(440, 100), Fk.key() ([code, char, mods, hid] or null), Fk.KEY_UP...
 * An error tells the IDE its line (fk_error_at).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#include "wren.h"

static const char *script;
static int failed;

static const void *fkw_buf(WrenVM *vm, int slot) {
    int n;
    return wrenGetSlotBytes(vm, slot, &n);
}

#include "fkw_gen.h"

/* ---- by hand ---- */

static void list_ints(WrenVM *vm, int n, const int *v) {
    wrenEnsureSlots(vm, 2);
    wrenSetSlotNewList(vm, 0);
    for (int i = 0; i < n; i++) {
        wrenSetSlotDouble(vm, 1, v[i]);
        wrenInsertInList(vm, 0, -1, 1);
    }
}

static void key_list(WrenVM *vm, const fk_key_t *k) {
    wrenEnsureSlots(vm, 2);
    wrenSetSlotNewList(vm, 0);
    wrenSetSlotDouble(vm, 1, k->code);
    wrenInsertInList(vm, 0, -1, 1);
    if (k->code >= 32 && k->code < 0x110000) {
        char u[5] = {0};
        const unsigned c = k->code;
        if (c < 0x80) u[0] = (char)c;
        else if (c < 0x800) u[0] = (char)(0xC0 | c >> 6), u[1] = (char)(0x80 | (c & 0x3F));
        else u[0] = (char)(0xE0 | c >> 12), u[1] = (char)(0x80 | ((c >> 6) & 0x3F)), u[2] = (char)(0x80 | (c & 0x3F));
        wrenSetSlotString(vm, 1, u);
    } else {
        wrenSetSlotNull(vm, 1);
    }
    wrenInsertInList(vm, 0, -1, 1);
    wrenSetSlotDouble(vm, 1, k->mods);
    wrenInsertInList(vm, 0, -1, 1);
    wrenSetSlotDouble(vm, 1, k->hid);
    wrenInsertInList(vm, 0, -1, 1);
}

static void m_key(WrenVM *vm) {
    fk_key_t k;
    if (fk_key_get(&k)) key_list(vm, &k);
    else wrenSetSlotNull(vm, 0);
}
static void m_key_wait(WrenVM *vm) {
    fk_key_t k;
    fflush(stdout);
    fk_key_wait(&k);
    key_list(vm, &k);
}
static void m_key_event(WrenVM *vm) {
    fk_keyev_t e;
    if (!fk_key_event(&e)) {
        wrenSetSlotNull(vm, 0);
        return;
    }
    const int v[3] = {e.hid, e.down, e.mods};
    list_ints(vm, 3, v);
}
static void m_mouse(WrenVM *vm) {
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) wrenSetSlotNull(vm, 0);
    else list_ints(vm, 4, v);
}
static void m_gfx_info(WrenVM *vm) {
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) {
        wrenSetSlotNull(vm, 0);
        return;
    }
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    list_ints(vm, 6, v);
}
static void m_rtc_get(WrenVM *vm) {
    fk_time_t t;
    if (fk_rtc_get(&t)) {
        wrenSetSlotNull(vm, 0);
        return;
    }
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    list_ints(vm, 6, v);
}
static void m_rtc_set(WrenVM *vm) {
    int v[6] = {0};
    wrenEnsureSlots(vm, 3);
    for (int i = 0; i < 6 && i < wrenGetListCount(vm, 1); i++) {
        wrenGetListElement(vm, 1, i, 2);
        v[i] = (int)wrenGetSlotDouble(vm, 2);
    }
    fk_time_t t = {v[0], v[1], v[2], v[3], v[4], v[5]};
    wrenSetSlotDouble(vm, 0, fk_rtc_set(&t));
}
static void m_music_info(WrenVM *vm) {
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int)m.pos_ms, (int)m.len_ms};
    list_ints(vm, 3, v);
}

static const fkw_method_t by_hand[] = {
    {"Fk", "key()", m_key},          {"Fk", "keyWait()", m_key_wait}, {"Fk", "keyEvent()", m_key_event},
    {"Fk", "mouse()", m_mouse},      {"Gfx", "info()", m_gfx_info},   {"Rtc", "get()", m_rtc_get},
    {"Rtc", "set(_)", m_rtc_set},    {"Music", "info()", m_music_info}};

static WrenForeignMethodFn bind_method(WrenVM *vm, const char *module, const char *cls, bool is_static,
                                       const char *sig) {
    (void)vm;
    if (strcmp(module, "fk") || !is_static) return NULL;
    for (unsigned i = 0; i < sizeof fkw_methods / sizeof fkw_methods[0]; i++)
        if (!strcmp(fkw_methods[i].cls, cls) && !strcmp(fkw_methods[i].sig, sig)) return fkw_methods[i].fn;
    for (unsigned i = 0; i < sizeof by_hand / sizeof by_hand[0]; i++)
        if (!strcmp(by_hand[i].cls, cls) && !strcmp(by_hand[i].sig, sig)) return by_hand[i].fn;
    return NULL;
}

/* ---- output, errors, modules ---- */

static void write_fn(WrenVM *vm, const char *text) {
    (void)vm;
    fputs(text, stdout);
}

static void error_fn(WrenVM *vm, WrenErrorType type, const char *module, int line, const char *msg) {
    (void)vm;
    static char runtime_msg[160];
    switch (type) {
        case WREN_ERROR_COMPILE:
            printf("[%s line %d] %s\n", module, line, msg);
            if (!failed && script) fk_error_at(module && strcmp(module, "main") ? module : script, line, msg);
            failed = 1;
            break;
        case WREN_ERROR_RUNTIME:
            printf("%s\n", msg);
            snprintf(runtime_msg, sizeof runtime_msg, "%s", msg);
            break;
        case WREN_ERROR_STACK_TRACE:
            printf("[%s line %d] in %s\n", module, line, msg);
            /* the innermost frame of the script */
            if (!failed && script) {
                fk_error_at(module && strcmp(module, "main") ? module : script, line, runtime_msg);
                failed = 1;
            }
            break;
    }
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b) b[fread(b, 1, (size_t)n, f)] = 0;
    fclose(f);
    return b;
}

static void load_done(WrenVM *vm, const char *name, WrenLoadModuleResult r) {
    (void)vm, (void)name;
    if (r.source && r.userData) free((void *)r.source);
}

static WrenLoadModuleResult load_module(WrenVM *vm, const char *name) {
    (void)vm;
    WrenLoadModuleResult r = {0};
    if (!strcmp(name, "fk")) {
        r.source = fkw_source_gen;
        return r;
    }
    char path[300];
    snprintf(path, sizeof path, "%s.wren", name);
    char *src = read_file(path);
    if (!src) {
        snprintf(path, sizeof path, "/frankdev/lang/wren/%s.wren", name);
        src = read_file(path);
    }
    r.source = src;
    r.onComplete = load_done;
    r.userData = src;
    return r;
}

/* every so often from the VM: the board kept alive, Ctrl+C seen */
static int fuel;
static void interrupt(void) {
    if (++fuel & 1023) return;
    fk_yield();
}

/* ---- the prompt: lines until the braces close ---- */

static int read_line(char *buf, int cap) {
    int n = 0;
    fflush(stdout);
    for (;;) {
        fk_key_t k;
        fk_key_wait(&k);
        const unsigned c = k.code;
        if (c == FK_KEY_ENTER) {
            putchar('\n');
            buf[n] = 0;
            return n;
        }
        if ((k.mods & FK_MOD_CTRL) && (c == 'd' || c == 'D') && !n) return -1;
        if (c == FK_KEY_BS) {
            if (n) {
                do n--;
                while (n && (buf[n] & 0xC0) == 0x80);
                fputs("\b \b", stdout);
            }
        } else if (c >= 32 && c < 0x110000 && n < cap - 5) {
            char u[5] = {0};
            int m = 0;
            if (c < 0x80) u[m++] = (char)c;
            else if (c < 0x800) u[m++] = (char)(0xC0 | c >> 6), u[m++] = (char)(0x80 | (c & 0x3F));
            else u[m++] = (char)(0xE0 | c >> 12), u[m++] = (char)(0x80 | ((c >> 6) & 0x3F)), u[m++] = (char)(0x80 | (c & 0x3F));
            memcpy(buf + n, u, (size_t)m);
            n += m;
            fputs(u, stdout);
        }
        fflush(stdout);
    }
}

static void repl(WrenVM *vm) {
    printf("Wren %s for frank-dev: import \"fk\" for Gfx, Text, Fk; Ctrl+D ends.\n", WREN_VERSION_STRING);
    static char src[4096], line[256];
    for (;;) {
        size_t len = 0;
        int depth = 0;
        do {
            fputs(len ? "| " : "> ", stdout);
            const int n = read_line(line, sizeof line);
            if (n < 0) return;
            for (int i = 0; i < n; i++) depth += line[i] == '{' ? 1 : line[i] == '}' ? -1 : 0;
            if (len + (size_t)n + 2 < sizeof src) {
                memcpy(src + len, line, (size_t)n);
                len += (size_t)n;
                src[len++] = '\n';
                src[len] = 0;
            }
        } while (depth > 0);
        failed = 0;
        wrenInterpret(vm, "main", src);
    }
}

int main(int argc, char **argv) {
    WrenConfiguration cfg;
    wrenInitConfiguration(&cfg);
    cfg.writeFn = write_fn;
    cfg.errorFn = error_fn;
    cfg.loadModuleFn = load_module;
    cfg.bindForeignMethodFn = bind_method;
    cfg.initialHeapSize = 4u << 20;
    cfg.minHeapSize = 1u << 20;
    WrenVM *vm = wrenNewVM(&cfg);
    int r = 0;
    if (argc > 1) {
        script = argv[1];
        char *src = read_file(script);
        if (!src) {
            printf("wren: %s: no such file\n", script);
            r = 2;
        } else {
            const WrenInterpretResult res = wrenInterpret(vm, script, src);
            free(src);
            r = res == WREN_RESULT_SUCCESS ? 0 : res == WREN_RESULT_COMPILE_ERROR ? 65 : 70;
        }
    } else {
        repl(vm);
    }
    fflush(stdout);
    wrenFreeVM(vm);
    (void)interrupt;
    return r;
}
