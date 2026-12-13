#ifndef MURM386_FRANK_TEXT_H
#define MURM386_FRANK_TEXT_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

uintptr_t frank_text_lookup(const char *name);
int frank_text_run(int (*body)(void *), void *opaque);
/* Shared Unicode decoding for the text and graphics glyph renderers. */
const uint8_t *frank_unicode_rows(uint32_t cp);
typedef struct {
    uint32_t value, min;
    uint8_t left;
} FrankUtf8;
int frank_utf_feed(FrankUtf8 *u, uint8_t b, uint32_t *cp);
uint32_t frank_text_next_utf8(const char **s);
/* -1: not a VGA console, use the normal FDOS write path. Otherwise bytes
 * consumed from the caller (UTF-8, before any CR/LF conversion). */
long frank_text_console_write(int handle, const unsigned char *src, size_t n);

/* BIOS/FDOS backends. Surface is validated before any VRAM access. */
typedef struct {
    unsigned cols, rows, page, mode;
    unsigned x, y;
    uint32_t base;
    uint16_t shape;
} FrankTextSurface;
bool frank_bios_text_surface(FrankTextSurface *s);
void frank_bios_text_span(const FrankTextSurface *s, int x, int y, int n,
                          uint8_t glyph, uint8_t attr);
void frank_bios_text_scroll(const FrankTextSurface *s, int x, int y, int w, int h, uint8_t attr);
void frank_bios_text_cursor(const FrankTextSurface *s, int x, int y);
void frank_bios_text_shape(uint16_t shape);
bool frank_bios_text_color(unsigned index, unsigned rgb, uint32_t *saved);
void frank_bios_text_restore_color(uint32_t saved);
bool frank_fd_is_console(int handle);
unsigned frank_fd_text_codepage(void);
void frank_fd_text_column(unsigned col);
void frank_fd_text_service(int handle);
#endif
