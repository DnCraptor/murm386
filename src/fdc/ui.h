/*
 * frank-dev — the text UI kit: frames, shadows, windows that put back what
 * they covered, message boxes, input lines, list menus, a progress window.
 * Text is UTF-8.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "kbd.h"

/* colour schemes, PC attributes (background << 4 | foreground) */
typedef struct {
    uint8_t frame, text, hot, sel, sel_hot, input, button, button_sel, title;
} ui_scheme_t;
extern const ui_scheme_t UI_DIALOG;   /* black on grey, the usual dialog */
extern const ui_scheme_t UI_ERROR;    /* white on red */
extern const ui_scheme_t UI_MENU;     /* black on grey, menu bar and pull-downs */

/* frames: double or single lines, an optional title centred in the top line */
void ui_frame(int x, int y, int w, int h, uint8_t attr, bool dbl, const char *title);
/* the shadow under a window: the cells right of it and below it go dark grey */
void ui_shadow(int x, int y, int w, int h);

/* A window that keeps what it covered (and its shadow) and puts it back. */
typedef struct {
    int x, y, w, h;
    int ox, oy, ow, oh;     /* with the margin */
    uint32_t *saved;
} ui_win_t;
bool ui_win_open(ui_win_t *win, int x, int y, int w, int h, uint8_t attr, const char *title, bool dbl);
/* centred on the screen */
bool ui_win_center(ui_win_t *win, int w, int h, uint8_t attr, const char *title, bool dbl);
void ui_win_close(ui_win_t *win);

/* An editable line of text, scrolled inside w cells. */
#define UI_LINE_MAX 255
typedef struct {
    uint32_t cp[UI_LINE_MAX];
    int len, max;   /* max: the most characters it takes (<= UI_LINE_MAX) */
    int pos, scroll;
    bool overwrite;
    bool fresh;     /* the first character typed replaces the whole text */
} ui_line_t;
void ui_line_init(ui_line_t *l, const char *utf8, int max);
void ui_line_set(ui_line_t *l, const char *utf8);
/* the text as UTF-8 */
void ui_line_get(const ui_line_t *l, char *out, int cap);
/* insert text at the cursor */
void ui_line_insert(ui_line_t *l, const char *utf8);
/* true when the key was an editing key and was used */
bool ui_line_key(ui_line_t *l, const kbd_key_t *k);
void ui_line_draw(ui_line_t *l, int x, int y, int w, uint8_t attr, bool cursor);

/* A message: text with '\n' between lines, buttons "OK|Cancel". Returns the
 * button chosen (0..), or -1 for Esc. */
int ui_msg(const ui_scheme_t *s, const char *title, const char *text, const char *buttons);
/* A question with one input line; false for Esc. buf is UTF-8. */
bool ui_input(const char *title, const char *prompt, char *buf, int cap);
/* The same with buttons under the line: the number of the one that was chosen,
 * 0 for Enter in the line, -1 for the last one (Cancel) and Esc. F10 is the
 * second of three. */
int ui_ask(const char *title, const char *prompt, char *buf, int cap, const char *buttons);
/* A list of n lines that text() gives, with a line to type a name in (search).
 * Returns the line and the key: Enter, or one that the list does not know.
 * -1 for Esc. w: the width, 0 for that of the longest line. */
typedef void (*ui_text_fn)(void *ctx, int i, char *out, int cap);
int ui_list(const char *title, ui_text_fn text, void *ctx, int n, int sel, int w, bool search, kbd_key_t *key);
void ui_scrollbar(int x, int y, int h, int n, int top, uint8_t attr);
/* A list to choose from (items separated by '|', '-' a separator line, '~'
 * marks the hot letter: "~Name|~Extension|-|E~xit"); returns the index chosen,
 * -1 for Esc, UI_MENU_LEFT / UI_MENU_RIGHT for the arrows (a menu bar moves to
 * the next pull-down). An item after a tab ("~Save\tF2") shows right-aligned.
 * x, y < 0: centred. */
#define UI_MENU_LEFT (-2)
#define UI_MENU_RIGHT (-3)
/* the mouse was pressed over the menu, in this column of the bar */
#define UI_MENU_AT(x) (-100 - (int)(x))
#define UI_MENU_COLUMN(s) (-100 - (s))
int ui_menu(const char *title, const char *items, int x, int y, int sel);

/* A progress window: a title, two lines of text, a bar. Cancel with Esc. */
typedef struct {
    ui_win_t win;
    int w;
} ui_progress_t;
void ui_progress_open(ui_progress_t *p, const char *title);
/* frac 0..1000; returns false once Esc was pressed (and confirmed) */
bool ui_progress_update(ui_progress_t *p, const char *line1, const char *line2, int frac);
void ui_progress_close(ui_progress_t *p);

/* the bottom line of function keys: labels[i] for F1..F10 (NULL: empty) */
void ui_keybar(int y, const char *const labels[10]);
/* a click on it becomes the function key */
bool ui_keybar_key(int y, kbd_key_t *k);

bool ui_file_dialog(const char *title, char *path, int cap, bool save);
