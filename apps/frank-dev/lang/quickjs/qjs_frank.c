/*
 * frank-dev — QuickJS (Bellard's, third_party/quickjs) as a program on the card:
 *
 *   quickjs.elf [script.js|.mjs [args]]    the script, or a prompt
 *
 * Its memory is the run's heap in PSRAM; its stack the run's (the limit read
 * from MSPLIM). Besides the language: print and console.*, setTimeout and
 * setInterval (run after the script, as an event loop), scriptArgs, a small
 * fs object for the card, and fk, the board's API (<fk.h>, as Lua's fk).
 * An error shows its stack and tells the IDE where (fk_error_at).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fk.h>

#include "quickjs.h"

static const char *script;
static JSRuntime *rt;

/* a buffer argument: an ArrayBuffer or a typed array */
static const void *fkj_buf(JSContext *ctx, JSValueConst v) {
    size_t size;
    uint8_t *p = JS_GetArrayBuffer(ctx, &size, v);
    if (p) return p;
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t off, len, bpe;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &off, &len, &bpe);
    if (JS_IsException(ab)) return NULL;
    p = JS_GetArrayBuffer(ctx, &size, ab);
    JS_FreeValue(ctx, ab);
    return p ? p + off : NULL;
}

static size_t fkj_buf_len(JSContext *ctx, JSValueConst v) {
    size_t size;
    if (JS_GetArrayBuffer(ctx, &size, v)) return size;
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t off, len, bpe;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &off, &len, &bpe);
    if (JS_IsException(ab)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return 0;
    }
    JS_FreeValue(ctx, ab);
    return len;
}

#include "fkj_gen.h"

#define FN(name) static JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
#define UNUSED (void)this_val, (void)argc, (void)argv

static JSValue int_array(JSContext *ctx, int n, const int *v) {
    JSValue a = JS_NewArray(ctx);
    for (int i = 0; i < n; i++) JS_SetPropertyUint32(ctx, a, (uint32_t)i, JS_NewInt32(ctx, v[i]));
    return a;
}

/* ---- fk, by hand ---- */

static JSValue key_obj(JSContext *ctx, const fk_key_t *k) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "code", JS_NewUint32(ctx, k->code));
    if (k->code >= 32 && k->code < 0x110000) {
        char u[5] = {0};
        const unsigned c = k->code;
        if (c < 0x80) u[0] = (char)c;
        else if (c < 0x800) u[0] = (char)(0xC0 | c >> 6), u[1] = (char)(0x80 | (c & 0x3F));
        else u[0] = (char)(0xE0 | c >> 12), u[1] = (char)(0x80 | ((c >> 6) & 0x3F)), u[2] = (char)(0x80 | (c & 0x3F));
        JS_SetPropertyStr(ctx, o, "char", JS_NewString(ctx, u));
    } else {
        JS_SetPropertyStr(ctx, o, "char", JS_NULL);
    }
    JS_SetPropertyStr(ctx, o, "mods", JS_NewInt32(ctx, k->mods));
    JS_SetPropertyStr(ctx, o, "hid", JS_NewInt32(ctx, k->hid));
    return o;
}

/* fk.key(): {code, char, mods, hid} or null */
FN(fkj_key) {
    UNUSED;
    fk_key_t k;
    return fk_key_get(&k) ? key_obj(ctx, &k) : JS_NULL;
}
FN(fkj_key_wait) {
    UNUSED;
    fk_key_t k;
    fk_key_wait(&k);
    return key_obj(ctx, &k);
}
/* fk.key_event(): [hid, down, mods] or null */
FN(fkj_key_event) {
    UNUSED;
    fk_keyev_t e;
    if (!fk_key_event(&e)) return JS_NULL;
    const int v[3] = {e.hid, e.down, e.mods};
    return int_array(ctx, 3, v);
}
/* fk.mouse(): [dx, dy, wheel, buttons] or null */
FN(fkj_mouse) {
    UNUSED;
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) return JS_NULL;
    return int_array(ctx, 4, v);
}
/* fk.gfx.info(): {w, h, bpp, pitch, psram, doubled} or null */
FN(fkj_gfx_info) {
    UNUSED;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return JS_NULL;
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "w", JS_NewInt32(ctx, i.w));
    JS_SetPropertyStr(ctx, o, "h", JS_NewInt32(ctx, i.h));
    JS_SetPropertyStr(ctx, o, "bpp", JS_NewInt32(ctx, i.bpp));
    JS_SetPropertyStr(ctx, o, "pitch", JS_NewInt32(ctx, i.pitch));
    JS_SetPropertyStr(ctx, o, "psram", JS_NewBool(ctx, i.psram));
    JS_SetPropertyStr(ctx, o, "doubled", JS_NewBool(ctx, i.doubled));
    return o;
}
/* fk.gfx.fb(): the buffer drawn on as an ArrayBuffer (new Uint8Array(fk.gfx.fb())) */
FN(fkj_gfx_fb) {
    UNUSED;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return JS_NULL;
    return JS_NewArrayBuffer(ctx, fk_gfx_buffer(), (size_t)(i.pitch * i.h), NULL, NULL, 0);
}
FN(fkj_rtc_get) {
    UNUSED;
    fk_time_t t;
    if (fk_rtc_get(&t)) return JS_NULL;
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return int_array(ctx, 6, v);
}
FN(fkj_rtc_set) {
    UNUSED;
    int v[6] = {0};
    for (int i = 0; i < 6; i++) {
        JSValue e = JS_GetPropertyUint32(ctx, argv[0], (uint32_t)i);
        JS_ToInt32(ctx, &v[i], e);
        JS_FreeValue(ctx, e);
    }
    fk_time_t t = {v[0], v[1], v[2], v[3], v[4], v[5]};
    return JS_NewInt32(ctx, fk_rtc_set(&t));
}
FN(fkj_music_info) {
    UNUSED;
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int)m.pos_ms, (int)m.len_ms};
    return int_array(ctx, 3, v);
}
/* fk.audio.write(int16array of stereo frames): the frames written */
FN(fkj_audio_write) {
    UNUSED;
    const void *p = fkj_buf(ctx, argv[0]);
    if (!p) return JS_EXCEPTION;
    return JS_NewUint32(ctx, fk_audio_write(p, (unsigned)(fkj_buf_len(ctx, argv[0]) / 4)));
}
FN(fkj_net_status) {
    UNUSED;
    fk_net_t n;
    const int on = fk_net_status(&n);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "ready", JS_NewBool(ctx, n.ready));
    JS_SetPropertyStr(ctx, o, "online", JS_NewBool(ctx, on));
    JS_SetPropertyStr(ctx, o, "ssid", JS_NewString(ctx, n.ssid));
    JS_SetPropertyStr(ctx, o, "ip", JS_NewString(ctx, n.ip));
    JS_SetPropertyStr(ctx, o, "rssi", JS_NewInt32(ctx, n.rssi));
    return o;
}
FN(fkj_dns) {
    UNUSED;
    const char *h = JS_ToCString(ctx, argv[0]);
    if (!h) return JS_EXCEPTION;
    char ip[16];
    const int r = fk_dns(h, ip);
    JS_FreeCString(ctx, h);
    return r ? JS_NULL : JS_NewString(ctx, ip);
}
/* fk.net.http_get(url[, cap]): {status, body} (body a string) or null */
FN(fkj_http_get) {
    UNUSED;
    int32_t cap = 65536;
    if (argc > 1) JS_ToInt32(ctx, &cap, argv[1]);
    const char *u = JS_ToCString(ctx, argv[0]);
    if (!u) return JS_EXCEPTION;
    char *buf = malloc((size_t)cap + 1);
    int status = 0;
    const int n = buf ? fk_http_get(u, buf, cap, &status) : -1;
    JS_FreeCString(ctx, u);
    if (n < 0) {
        free(buf);
        return JS_NULL;
    }
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "status", JS_NewInt32(ctx, status));
    JS_SetPropertyStr(ctx, o, "body", JS_NewStringLen(ctx, buf, (size_t)n));
    free(buf);
    return o;
}

static const JSCFunctionListEntry fk_gfx[] = {FKJ_GFX JS_CFUNC_DEF("info", 0, fkj_gfx_info),
                                              JS_CFUNC_DEF("fb", 0, fkj_gfx_fb)};
static const JSCFunctionListEntry fk_text[] = {FKJ_TEXT};
static const JSCFunctionListEntry fk_audio[] = {FKJ_AUDIO JS_CFUNC_DEF("write", 1, fkj_audio_write)};
static const JSCFunctionListEntry fk_music[] = {FKJ_MUSIC JS_CFUNC_DEF("info", 0, fkj_music_info)};
static const JSCFunctionListEntry fk_sound[] = {FKJ_SOUND};
static const JSCFunctionListEntry fk_gpio[] = {FKJ_GPIO};
static const JSCFunctionListEntry fk_pwm[] = {FKJ_PWM};
static const JSCFunctionListEntry fk_i2c[] = {FKJ_I2C};
static const JSCFunctionListEntry fk_spi[] = {FKJ_SPI};
static const JSCFunctionListEntry fk_tape[] = {FKJ_TAPE};
static const JSCFunctionListEntry fk_image[] = {FKJ_IMAGE};
static const JSCFunctionListEntry fk_rtc[] = {JS_CFUNC_DEF("get", 0, fkj_rtc_get), JS_CFUNC_DEF("set", 1, fkj_rtc_set)};
static const JSCFunctionListEntry fk_net[] = {FKJ_NET JS_CFUNC_DEF("status", 0, fkj_net_status),
                                              JS_CFUNC_DEF("dns", 1, fkj_dns), JS_CFUNC_DEF("http_get", 2, fkj_http_get)};
#define SUB(n) JS_OBJECT_DEF(#n, fk_##n, sizeof fk_##n / sizeof fk_##n[0], JS_PROP_CONFIGURABLE)
static const JSCFunctionListEntry fk_top[] = {
    FKJ_TOP FKJ_CONST JS_CFUNC_DEF("key", 0, fkj_key), JS_CFUNC_DEF("key_wait", 0, fkj_key_wait),
    JS_CFUNC_DEF("key_event", 0, fkj_key_event), JS_CFUNC_DEF("mouse", 0, fkj_mouse), SUB(gfx), SUB(text),
    SUB(audio), SUB(music), SUB(sound), SUB(gpio), SUB(pwm), SUB(i2c), SUB(spi), SUB(tape), SUB(image), SUB(rtc),
    SUB(net)};

/* ---- print, console, fs ---- */

static void print_values(JSContext *ctx, int argc, JSValueConst *argv) {
    for (int i = 0; i < argc; i++) {
        if (i) putchar(' ');
        const char *s = JS_ToCString(ctx, argv[i]);
        if (s) {
            fputs(s, stdout);
            JS_FreeCString(ctx, s);
        }
    }
    putchar('\n');
}
FN(js_print) {
    (void)this_val;
    print_values(ctx, argc, argv);
    return JS_UNDEFINED;
}

/* fs.read(path): the file as a string, or null */
FN(fs_read) {
    UNUSED;
    const char *p = JS_ToCString(ctx, argv[0]);
    if (!p) return JS_EXCEPTION;
    FILE *f = fopen(p, "rb");
    JS_FreeCString(ctx, p);
    if (!f) return JS_NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    const size_t got = b ? fread(b, 1, (size_t)n, f) : 0;
    fclose(f);
    if (!b) return JS_ThrowOutOfMemory(ctx);
    JSValue s = JS_NewStringLen(ctx, b, got);
    free(b);
    return s;
}
/* fs.write(path, string[, append]): true, or false */
FN(fs_write) {
    (void)this_val;
    const char *p = JS_ToCString(ctx, argv[0]);
    size_t len;
    const char *s = JS_ToCStringLen(ctx, &len, argv[1]);
    const int app = argc > 2 && JS_ToBool(ctx, argv[2]);
    FILE *f = p && s ? fopen(p, app ? "ab" : "wb") : NULL;
    const bool ok = f && fwrite(s, 1, len, f) == len;
    if (f) fclose(f);
    JS_FreeCString(ctx, p);
    JS_FreeCString(ctx, s);
    return JS_NewBool(ctx, ok);
}
FN(fs_list) {
    (void)this_val;
    const char *p = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    DIR *d = opendir(p ? p : ".");
    if (p) JS_FreeCString(ctx, p);
    if (!d) return JS_NULL;
    JSValue a = JS_NewArray(ctx);
    uint32_t i = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) JS_SetPropertyUint32(ctx, a, i++, JS_NewString(ctx, e->d_name));
    closedir(d);
    return a;
}
FN(fs_remove) {
    UNUSED;
    const char *p = JS_ToCString(ctx, argv[0]);
    const int r = p ? remove(p) : -1;
    JS_FreeCString(ctx, p);
    return JS_NewBool(ctx, r == 0);
}
FN(fs_mkdir) {
    UNUSED;
    const char *p = JS_ToCString(ctx, argv[0]);
    const int r = p ? mkdir(p, 0777) : -1;
    JS_FreeCString(ctx, p);
    return JS_NewBool(ctx, r == 0);
}
FN(fs_exists) {
    UNUSED;
    const char *p = JS_ToCString(ctx, argv[0]);
    struct stat st;
    const int r = p ? stat(p, &st) : -1;
    JS_FreeCString(ctx, p);
    return JS_NewBool(ctx, r == 0);
}
FN(fs_cwd) {
    UNUSED;
    char b[256];
    return JS_NewString(ctx, getcwd(b, sizeof b) ? b : "/");
}
FN(fs_chdir) {
    UNUSED;
    const char *p = JS_ToCString(ctx, argv[0]);
    const int r = p ? chdir(p) : -1;
    JS_FreeCString(ctx, p);
    return JS_NewBool(ctx, r == 0);
}
static const JSCFunctionListEntry fs_funcs[] = {
    JS_CFUNC_DEF("read", 1, fs_read),     JS_CFUNC_DEF("write", 3, fs_write),   JS_CFUNC_DEF("list", 1, fs_list),
    JS_CFUNC_DEF("remove", 1, fs_remove), JS_CFUNC_DEF("mkdir", 1, fs_mkdir),   JS_CFUNC_DEF("exists", 1, fs_exists),
    JS_CFUNC_DEF("cwd", 0, fs_cwd),       JS_CFUNC_DEF("chdir", 1, fs_chdir)};

/* ---- timers: setTimeout, setInterval, run after the script ---- */

#define MAX_TIMERS 32
typedef struct {
    int id;
    JSValue fn;
    unsigned long long due;
    unsigned period;            /* 0: once */
} timer_t_;
static timer_t_ timers[MAX_TIMERS];
static int next_id = 1;

static JSValue add_timer(JSContext *ctx, int argc, JSValueConst *argv, bool repeat) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "a function, please");
    int32_t ms = 0;
    if (argc > 1) JS_ToInt32(ctx, &ms, argv[1]);
    if (ms < 0) ms = 0;
    for (int i = 0; i < MAX_TIMERS; i++)
        if (!timers[i].id) {
            timers[i] = (timer_t_){next_id++, JS_DupValue(ctx, argv[0]), fk_time_us() + (unsigned)ms * 1000ull,
                                   repeat ? (unsigned)(ms ? ms : 1) : 0};
            return JS_NewInt32(ctx, timers[i].id);
        }
    return JS_ThrowRangeError(ctx, "too many timers");
}
FN(js_set_timeout) {
    (void)this_val;
    return add_timer(ctx, argc, argv, false);
}
FN(js_set_interval) {
    (void)this_val;
    return add_timer(ctx, argc, argv, true);
}
FN(js_clear_timer) {
    UNUSED;
    int32_t id = 0;
    JS_ToInt32(ctx, &id, argv[0]);
    for (int i = 0; i < MAX_TIMERS; i++)
        if (timers[i].id == id && id) {
            JS_FreeValue(ctx, timers[i].fn);
            timers[i].id = 0;
        }
    return JS_UNDEFINED;
}

/* ---- errors ---- */

/* the line in the script out of "at f (/path/x.js:12:5)" or "/path/x.js:12" */
static int line_in(const char *stack, const char *file) {
    if (!stack || !file) return 0;
    const size_t n = strlen(file);
    for (const char *p = stack; (p = strstr(p, file)) != NULL; p += n)
        if (p[n] == ':') return atoi(p + n + 1);
    return 0;
}

static void dump_error(JSContext *ctx, JSValueConst e) {
    const char *msg = JS_ToCString(ctx, e);
    printf("%s\n", msg ? msg : "(an error)");
    const char *st = NULL;
    JSValue stack = JS_UNDEFINED;
    if (JS_IsError(ctx, e)) {
        stack = JS_GetPropertyStr(ctx, e, "stack");
        if (!JS_IsUndefined(stack)) {
            st = JS_ToCString(ctx, stack);
            if (st) printf("%s", st);
        }
    }
    if (script) fk_error_at(script, line_in(st, script), msg ? msg : "error");
    if (st) JS_FreeCString(ctx, st);
    JS_FreeValue(ctx, stack);
    if (msg) JS_FreeCString(ctx, msg);
}

static int exception(JSContext *ctx) {
    JSValue e = JS_GetException(ctx);
    dump_error(ctx, e);
    JS_FreeValue(ctx, e);
    return 1;
}

/* promises' jobs; a rejected one left unhandled is an error */
static int run_jobs(JSContext *ctx) {
    JSContext *c;
    int r;
    while ((r = JS_ExecutePendingJob(rt, &c)) != 0)
        if (r < 0) return exception(c);
    (void)ctx;
    return 0;
}

static int event_loop(JSContext *ctx) {
    for (;;) {
        if (run_jobs(ctx)) return 1;
        int k = -1;
        for (int i = 0; i < MAX_TIMERS; i++)
            if (timers[i].id && (k < 0 || timers[i].due < timers[k].due)) k = i;
        if (k < 0) return 0;
        while (fk_time_us() < timers[k].due) fk_yield();
        JSValue fn = JS_DupValue(ctx, timers[k].fn);
        if (timers[k].period) {
            timers[k].due += timers[k].period * 1000ull;
        } else {
            JS_FreeValue(ctx, timers[k].fn);
            timers[k].id = 0;
        }
        JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 0, NULL);
        JS_FreeValue(ctx, fn);
        if (JS_IsException(r)) return exception(ctx);
        JS_FreeValue(ctx, r);
    }
}

/* every so often from the interpreter: the board kept alive */
static int interrupt(JSRuntime *r, void *opaque) {
    (void)r, (void)opaque;
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (now >= next) {
        next = now + 10000;
        fk_yield();
    }
    return fk_break_requested();
}

/* ---- modules from the card ---- */

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b) {
        *len = fread(b, 1, (size_t)n, f);
        b[*len] = 0;
    }
    fclose(f);
    return b;
}

static JSModuleDef *load_module(JSContext *ctx, const char *name, void *opaque) {
    (void)opaque;
    size_t len;
    char *src = read_file(name, &len);
    if (!src) {
        JS_ThrowReferenceError(ctx, "could not load module '%s'", name);
        return NULL;
    }
    JSValue fn = JS_Eval(ctx, src, len, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(fn)) return NULL;
    JSModuleDef *m = JS_VALUE_GET_PTR(fn);
    JS_FreeValue(ctx, fn);
    return m;
}

/* ---- the run ---- */

static int is_module(const char *path, const char *src) {
    const char *d = strrchr(path, '.');
    if (d && !strcmp(d, ".mjs")) return 1;
    for (const char *p = src; *p; p++) {
        if ((p == src || p[-1] == '\n') && (!strncmp(p, "import ", 7) || !strncmp(p, "export ", 7))) return 1;
    }
    return 0;
}

static int eval_buf(JSContext *ctx, const char *src, size_t len, const char *name, int flags, bool show) {
    JSValue v = JS_Eval(ctx, src, len, name, flags);
    if (JS_IsException(v)) return exception(ctx);
    if ((flags & JS_EVAL_TYPE_MASK) == JS_EVAL_TYPE_MODULE) {
        /* a module's evaluation is a promise */
        if (run_jobs(ctx)) {
            JS_FreeValue(ctx, v);
            return 1;
        }
        if (JS_PromiseState(ctx, v) == JS_PROMISE_REJECTED) {
            JSValue e = JS_PromiseResult(ctx, v);
            dump_error(ctx, e);
            JS_FreeValue(ctx, e);
            JS_FreeValue(ctx, v);
            return 1;
        }
    } else if (show && !JS_IsUndefined(v)) {
        JSValue s = JS_UNDEFINED;
        if (JS_IsObject(v) && !JS_IsFunction(ctx, v)) s = JS_JSONStringify(ctx, v, JS_UNDEFINED, JS_UNDEFINED);
        const char *t = JS_ToCString(ctx, JS_IsString(s) ? s : v);
        if (t) {
            printf(JS_IsString(v) ? "\"%s\"\n" : "%s\n", t);
            JS_FreeCString(ctx, t);
        }
        JS_FreeValue(ctx, s);
    }
    JS_FreeValue(ctx, v);
    return 0;
}

/* the prompt: a line edited at its end, Up and Down for the history */
#define HIST 32
static char *hist[HIST];
static int nhist;

static int read_line(const char *prompt, char *buf, int cap) {
    int n = 0, h = nhist;
    buf[0] = 0;
    printf("%s", prompt);
    fflush(stdout);
    for (;;) {
        fk_key_t k;
        fk_key_wait(&k);
        const unsigned c = k.code;
        if (c == FK_KEY_ENTER) {
            printf("\n");
            return n;
        }
        if ((k.mods & FK_MOD_CTRL) && (c == 'd' || c == 'D') && n == 0) return -1;
        if (c == FK_KEY_BS) {
            if (n) {
                do n--;
                while (n && (buf[n] & 0xC0) == 0x80);
                buf[n] = 0;
                printf("\b \b");
            }
        } else if (c == FK_KEY_UP || c == FK_KEY_DOWN) {
            const int nh = c == FK_KEY_UP ? h - 1 : h + 1;
            if (nh < 0 || nh > nhist) continue;
            h = nh;
            while (n) {
                do n--;
                while (n && (buf[n] & 0xC0) == 0x80);
                printf("\b \b");
            }
            snprintf(buf, (size_t)cap, "%s", h < nhist ? hist[h] : "");
            n = (int)strlen(buf);
            printf("%s", buf);
        } else if (c >= 32 && c < 0x110000 && n < cap - 5) {
            char u[5] = {0};
            int m = 0;
            if (c < 0x80) u[m++] = (char)c;
            else if (c < 0x800) u[m++] = (char)(0xC0 | c >> 6), u[m++] = (char)(0x80 | (c & 0x3F));
            else u[m++] = (char)(0xE0 | c >> 12), u[m++] = (char)(0x80 | ((c >> 6) & 0x3F)), u[m++] = (char)(0x80 | (c & 0x3F));
            memcpy(buf + n, u, (size_t)m + 1);
            n += m;
            printf("%s", u);
        }
        fflush(stdout);
    }
}

static void repl(JSContext *ctx) {
    printf("QuickJS " CONFIG_VERSION " for frank-dev: the board's API is fk (fk.gfx, fk.text...). Ctrl+D ends.\n");
    static char src[4096], line[512];
    for (;;) {
        size_t len = 0;
        src[0] = 0;
        for (;;) {
            const int n = read_line(len ? "... " : "> ", line, sizeof line);
            if (n < 0) return;
            if (n && nhist < HIST && (!nhist || strcmp(hist[nhist - 1], line))) hist[nhist++] = strdup(line);
            if (len + (size_t)n + 2 >= sizeof src) break;
            memcpy(src + len, line, (size_t)n);
            len += (size_t)n;
            src[len++] = '\n';
            src[len] = 0;
            /* more lines while it is unfinished (a syntax error at its end) */
            JSValue f = JS_Eval(ctx, src, len, "<input>", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
            if (!JS_IsException(f)) {
                JS_FreeValue(ctx, f);
                break;
            }
            JSValue e = JS_GetException(ctx);
            const char *m = JS_ToCString(ctx, e);
            const bool more = m && (strstr(m, "unexpected end") || strstr(m, "expecting"));
            JS_FreeCString(ctx, m);
            JS_FreeValue(ctx, e);
            if (!more || !n) break;
        }
        eval_buf(ctx, src, len, "<input>", JS_EVAL_TYPE_GLOBAL, true);
        run_jobs(ctx);
    }
}

static int fk_version(void) { return 1; }

int main(int argc, char **argv) {
    rt = JS_NewRuntime();
    if (!rt) {
        printf("quickjs: no memory\n");
        return 1;
    }
    uintptr_t lim;
    __asm volatile("mrs %0, msplim" : "=r"(lim));
    char here;
    JS_SetMaxStackSize(rt, lim ? (size_t)(&here - (char *)lim) - 8192 : 48 * 1024);
    JS_SetInterruptHandler(rt, interrupt, NULL);
    JS_SetModuleLoaderFunc(rt, NULL, load_module, NULL);
    JSContext *ctx = JS_NewContext(rt);

    JSValue g = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, g, "print", JS_NewCFunction(ctx, js_print, "print", 1));
    JSValue con = JS_NewObject(ctx);
    static const char *const names[] = {"log", "info", "warn", "error", "debug"};
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++)
        JS_SetPropertyStr(ctx, con, names[i], JS_NewCFunction(ctx, js_print, names[i], 1));
    JS_SetPropertyStr(ctx, g, "console", con);
    JS_SetPropertyStr(ctx, g, "setTimeout", JS_NewCFunction(ctx, js_set_timeout, "setTimeout", 2));
    JS_SetPropertyStr(ctx, g, "setInterval", JS_NewCFunction(ctx, js_set_interval, "setInterval", 2));
    JS_SetPropertyStr(ctx, g, "clearTimeout", JS_NewCFunction(ctx, js_clear_timer, "clearTimeout", 1));
    JS_SetPropertyStr(ctx, g, "clearInterval", JS_NewCFunction(ctx, js_clear_timer, "clearInterval", 1));
    JSValue fs = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, fs, fs_funcs, sizeof fs_funcs / sizeof fs_funcs[0]);
    JS_SetPropertyStr(ctx, g, "fs", fs);
    JSValue fk = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, fk, fk_top, sizeof fk_top / sizeof fk_top[0]);
    JS_SetPropertyStr(ctx, fk, "version", JS_NewInt32(ctx, fk_version()));
    JS_SetPropertyStr(ctx, g, "fk", fk);
    JSValue args = JS_NewArray(ctx);
    for (int i = 1; i < argc; i++) JS_SetPropertyUint32(ctx, args, (uint32_t)(i - 1), JS_NewString(ctx, argv[i]));
    JS_SetPropertyStr(ctx, g, "scriptArgs", args);
    JS_FreeValue(ctx, g);

    int r = 0;
    if (argc > 1) {
        script = argv[1];
        size_t len;
        char *src = read_file(script, &len);
        if (!src) {
            printf("quickjs: %s: no such file\n", script);
            r = 2;
        } else {
            r = eval_buf(ctx, src, len, script, is_module(script, src) ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL, false);
            free(src);
            if (!r) r = event_loop(ctx);
        }
    } else {
        repl(ctx);
    }
    for (int i = 0; i < MAX_TIMERS; i++)
        if (timers[i].id) JS_FreeValue(ctx, timers[i].fn), timers[i].id = 0;
    fflush(stdout);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return r;
}
