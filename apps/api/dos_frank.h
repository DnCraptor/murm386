#ifndef MURM386_DOS_FRANK_H
#define MURM386_DOS_FRANK_H
/* Native DOS API extension, originally FRANK Dev (fk.h).
 * API signatures follow frank-dev, Copyright (c) 2026 Mikhail Matveev
 * <xtreme@rh1.tech>. Only implemented services are listed here.
 * Native code keeps its own CRT, malloc/free and exit(). */
#include <stdint.h>
#include <stddef.h>
#include "dos_api_version.h"

/* Public ARM ABI must not inherit packed DOS/on-disk structure settings.
 * Preserve the includer's packing; 8 also preserves host pointer alignment. */
#pragma pack(push, 8)

typedef struct { unsigned code; unsigned char mods, hid, pad[2]; } dos_frank_key;
typedef struct { unsigned char hid, down, mods, pad; } dos_frank_key_event;
typedef struct { void *fb; int w, h, bpp, pitch, psram, doubled; } dos_frank_gfx_info;
typedef struct { int year, mon, day, hour, min, sec; } dos_frank_time;
enum {
    DOS_FRANK_KEY_UP=0x110000, DOS_FRANK_KEY_DOWN, DOS_FRANK_KEY_LEFT,
    DOS_FRANK_KEY_RIGHT, DOS_FRANK_KEY_HOME, DOS_FRANK_KEY_END,
    DOS_FRANK_KEY_PGUP, DOS_FRANK_KEY_PGDN, DOS_FRANK_KEY_INS, DOS_FRANK_KEY_DEL,
    DOS_FRANK_KEY_F1, DOS_FRANK_KEY_F2, DOS_FRANK_KEY_F3, DOS_FRANK_KEY_F4,
    DOS_FRANK_KEY_F5, DOS_FRANK_KEY_F6, DOS_FRANK_KEY_F7, DOS_FRANK_KEY_F8,
    DOS_FRANK_KEY_F9, DOS_FRANK_KEY_F10, DOS_FRANK_KEY_F11, DOS_FRANK_KEY_F12,
    DOS_FRANK_KEY_BREAK, DOS_FRANK_KEY_PRTSC
};
enum { DOS_FRANK_MOD_SHIFT=1, DOS_FRANK_MOD_CTRL=2, DOS_FRANK_MOD_ALT=4, DOS_FRANK_MOD_GUI=8 };
enum { DOS_FRANK_PAD_UP=1, DOS_FRANK_PAD_DOWN=2, DOS_FRANK_PAD_LEFT=4,
       DOS_FRANK_PAD_RIGHT=8, DOS_FRANK_PAD_A=0x10, DOS_FRANK_PAD_B=0x20,
       DOS_FRANK_PAD_X=0x40, DOS_FRANK_PAD_Y=0x80, DOS_FRANK_PAD_L1=0x100,
       DOS_FRANK_PAD_R1=0x200, DOS_FRANK_PAD_START=0x1000, DOS_FRANK_PAD_SELECT=0x2000 };

/* Append-only block. X(return type, name, parameters).
 * Graphics use FRANK layout: high bits first for packed pixels, BGR555
 * for 16 bpp. Text uses Unicode code points and PC-style attributes. */
#define DOS_FRANK_API_FIELDS(X) \
    X(void, fk_yield, (void)) \
    X(int, fk_break_requested, (void)) \
    X(unsigned long long, fk_time_us, (void)) \
    X(void, fk_sleep_ms, (unsigned ms)) \
    X(void, fk_error_at, (const char *file, int line, const char *msg)) \
    X(void *, fk_sym, (const char *name)) \
    X(int, fk_key_get, (dos_frank_key *k)) \
    X(void, fk_key_wait, (dos_frank_key *k)) \
    X(int, fk_key_event, (dos_frank_key_event *e)) \
    X(int, fk_mouse, (int *dx, int *dy, int *wheel, int *buttons)) \
    X(unsigned, fk_pad, (int n)) \
    X(int, fk_text_cols, (void)) \
    X(int, fk_text_rows, (void)) \
    X(void, fk_text_put, (int x, int y, unsigned cp, int attr)) \
    X(int, fk_text_puts, (int x, int y, const char *s, int attr)) \
    X(void, fk_text_fill, (int x, int y, int w, int h, unsigned cp, int attr)) \
    X(void, fk_text_attr, (int attr)) \
    X(void, fk_text_goto, (int x, int y)) \
    X(void, fk_text_where, (int *x, int *y)) \
    X(void, fk_text_window, (int x, int y, int w, int h)) \
    X(void, fk_text_at, (int x, int y)) \
    X(void, fk_text_clear, (int attr)) \
    X(void, fk_text_cursor, (int on)) \
    X(void, fk_color, (int index, unsigned rgb)) \
    X(void *, fk_gfx_open, (int w, int h, int bpp)) \
    X(void, fk_gfx_close, (void)) \
    X(int, fk_gfx_info, (dos_frank_gfx_info *i)) \
    X(void *, fk_gfx_double, (void)) \
    X(void *, fk_gfx_flip, (void)) \
    X(void *, fk_gfx_buffer, (void)) \
    X(void, fk_gfx_palette, (int index, unsigned rgb)) \
    X(unsigned, fk_gfx_palette_get, (int index)) \
    X(void, fk_gfx_vsync, (void)) \
    X(unsigned, fk_frame_count, (void)) \
    X(void, fk_gfx_pace, (void)) \
    X(unsigned char *, fk_gfx_mode, (int w, int h)) \
    X(void, fk_gfx_clear, (int c)) \
    X(void, fk_gfx_pixel, (int x, int y, int c)) \
    X(int, fk_gfx_get, (int x, int y)) \
    X(void, fk_gfx_line, (int x0, int y0, int x1, int y1, int c)) \
    X(void, fk_gfx_rect, (int x, int y, int w, int h, int c)) \
    X(void, fk_gfx_fill, (int x, int y, int w, int h, int c)) \
    X(void, fk_gfx_circle, (int cx, int cy, int r, int c)) \
    X(void, fk_gfx_disc, (int cx, int cy, int r, int c)) \
    X(void, fk_gfx_blit, (int x, int y, int w, int h, const void *src, int pitch, int key)) \
    X(int, fk_gfx_text, (int x, int y, const char *s, int fg, int bg)) \
    X(void, fk_gfx_warp_h, (const void *src, int pitch, const short *dx, const short *sy, int key)) \
    X(void, fk_gfx_warp_v, (const void *src, int pitch, const short *dy, int key)) \
    X(void, fk_gfx_affine, (const void *src, int sw, int sh, int pitch, const int *m, int key, int wrap)) \
    X(void, fk_gfx_rotozoom, (const void *src, int sw, int sh, int pitch, int sx, int sy, int deg, int zoom, int cx, int cy, int key, int wrap)) \
    X(void, fk_gfx_span, (const void *src, int sw, int sh, int pitch, int y0, int n, const int *rows, int key, int wrap)) \
    X(int, fk_audio_open, (unsigned rate)) \
    X(unsigned, fk_audio_write, (const short *lr, unsigned frames)) \
    X(unsigned, fk_audio_free, (void)) \
    X(void, fk_audio_close, (void)) \
    X(void, fk_audio_volume, (unsigned v)) \
    X(void, fk_beep, (unsigned hz, unsigned ms)) \
    X(int, fk_rtc_get, (dos_frank_time *t)) \
    X(int, fk_rtc_set, (const dos_frank_time *t)) \
    X(void, fk_thread_yield, (void)) \
    X(int, fk_thread_self, (void)) \
    X(int, fk_thread_alive, (int thread)) \
    X(void, fk_thread_join, (int thread))

typedef struct dos_frank_api {
    uint32_t version, size;
#define DOS_FRANK_FIELD(r,n,a) r (*n)a;
    DOS_FRANK_API_FIELDS(DOS_FRANK_FIELD)
#undef DOS_FRANK_FIELD
} dos_frank_api;
#pragma pack(pop)

#ifndef DOS_OS_API_SYS_TABLE_BASE
#define DOS_OS_API_SYS_TABLE_BASE ((void *)(0x10100000ul))
#endif
/* API v26, slot 124. NULL on unsupported builds or outside an opted-in
 * native child. Request DOS_COMPAT_STACK_SIZE or more using the normal
 * process requirements. Core0 thread context only; not valid after exit. */
static inline const dos_frank_api *dos_frank(void)
{
    const unsigned long *table=(const unsigned long *)DOS_OS_API_SYS_TABLE_BASE;
    typedef const dos_frank_api *(*get_fn)(void);
    get_fn get=(get_fn)(uintptr_t)table[124];
    return get ? get() : NULL;
}
#endif
