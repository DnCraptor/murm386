/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "kbd.h"
#include "text.h"
#include <stddef.h>

#define VID_CELL(c,a) ((unsigned)(c) | ((unsigned)(a)<<8))
#define VID_CELL_GLYPH(v) ((v)&255)
int vid_cols(void);
int vid_rows(void);
uint32_t *vid_cells(void);
void vid_cursor(int x, int y, bool visible);
void scr_put(int x, int y, uint32_t c, uint8_t attr);
void scr_fill(int x, int y, int w, int h, uint32_t c, uint8_t attr);
void scr_putsn(int x, int y, const char *s, int width, uint8_t attr, bool pad);
int scr_puts(int x, int y, const char *s, uint8_t attr);
void screen_capture(void);
void screen_user(bool full);
void screen_lines(void);
void sys_poll(void);
bool sys_key(kbd_key_t *key, int ms);
bool dos_encode(const char *utf, char *dest, size_t cap);
void dos_decode(const char *src, char *utf);
void cmdr_view(const char *path);
