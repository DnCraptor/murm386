/*
 * frank-dev — the text UI kit (see ui.h).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ui.h"

#include <stdlib.h>
#include <string.h>

#include "screen.h"

/*                               frame text  hot   sel   selhot input button btnsel title */
const ui_scheme_t UI_DIALOG = {0x70, 0x70, 0x74, 0x20, 0x2E, 0x30, 0x20, 0x2F, 0x7F};
const ui_scheme_t UI_ERROR  = {0x4F, 0x4F, 0x4E, 0x70, 0x74, 0x30, 0x70, 0x7F, 0x4F};
const ui_scheme_t UI_MENU   = {0x30, 0x30, 0x34, 0x0F, 0x0E, 0x30, 0x0F, 0x0F, 0x30};   /* dark colours on cyan: light ones are hard to read */

void ui_frame(int x, int y, int w, int h, uint8_t a, bool dbl, const char *title) {
    const uint32_t tl = dbl ? 0x2554 : 0x250C, tr = dbl ? 0x2557 : 0x2510, bl = dbl ? 0x255A : 0x2514,
                   br = dbl ? 0x255D : 0x2518, hz = dbl ? 0x2550 : 0x2500, vt = dbl ? 0x2551 : 0x2502;
    scr_put(x, y, tl, a);
    scr_fill(x + 1, y, w - 2, 1, hz, a);
    scr_put(x + w - 1, y, tr, a);
    for (int j = 1; j < h - 1; j++) {
        scr_put(x, y + j, vt, a);
        scr_put(x + w - 1, y + j, vt, a);
    }
    scr_put(x, y + h - 1, bl, a);
    scr_fill(x + 1, y + h - 1, w - 2, 1, hz, a);
    scr_put(x + w - 1, y + h - 1, br, a);
    if (title && *title) {
        int n = utf8_len(title);
        if (n > w - 4) n = w - 4;
        const int tx = x + (w - n) / 2;
        scr_put(tx - 1, y, ' ', a);
        scr_putsn(tx, y, title, n, a, false);
        scr_put(tx + n, y, ' ', a);
    }
}

static void darken(int x, int y) {
    if (x < 0 || y < 0 || x >= vid_cols() || y >= vid_rows()) return;
    uint32_t *c = &vid_cells()[y * vid_cols() + x];
    *c = VID_CELL(VID_CELL_GLYPH(*c), 0x08);
}

void ui_shadow(int x, int y, int w, int h) {
    for (int j = 1; j <= h; j++) darken(x + w, y + j), darken(x + w + 1, y + j);
    for (int i = 2; i < w + 2; i++) darken(x + i, y + h);
}

bool ui_win_open(ui_win_t *win, int x, int y, int w, int h, uint8_t attr, const char *title, bool dbl) {
    win->x = x, win->y = y, win->w = w, win->h = h;
    const int sw = w + 2, sh = h + 1, cols = vid_cols(), rows = vid_rows();
    win->saved = malloc((size_t)(sw * sh) * sizeof(uint32_t));
    if (win->saved)
        for (int j = 0; j < sh; j++)
            for (int i = 0; i < sw; i++) {
                const int xx = x + i, yy = y + j;
                win->saved[j * sw + i] = (xx < cols && yy < rows && xx >= 0 && yy >= 0) ? vid_cells()[yy * cols + xx] : 0;
            }
    scr_fill(x, y, w, h, ' ', attr);
    ui_frame(x + 1, y, w - 2, h, attr, dbl, title);
    ui_shadow(x, y, w, h);
    return win->saved != NULL;
}

bool ui_win_center(ui_win_t *win, int w, int h, uint8_t attr, const char *title, bool dbl) {
    if (w > vid_cols() - 2) w = vid_cols() - 2;
    return ui_win_open(win, (vid_cols() - w) / 2, (vid_rows() - h) / 2 - 1, w, h, attr, title, dbl);
}

void ui_win_close(ui_win_t *win) {
    if (!win->saved) return;
    const int sw = win->w + 2, sh = win->h + 1, cols = vid_cols(), rows = vid_rows();
    for (int j = 0; j < sh; j++)
        for (int i = 0; i < sw; i++) {
            const int xx = win->x + i, yy = win->y + j;
            if (xx >= 0 && yy >= 0 && xx < cols && yy < rows) vid_cells()[yy * cols + xx] = win->saved[j * sw + i];
        }
    free(win->saved);
    win->saved = NULL;
}

/* ---- the input line ---- */

void ui_line_init(ui_line_t *l, const char *utf8, int max) {
    memset(l, 0, sizeof *l);
    l->max = max < 1 || max > UI_LINE_MAX ? UI_LINE_MAX : max;
    ui_line_set(l, utf8 ? utf8 : "");
}

void ui_line_set(ui_line_t *l, const char *utf8) {
    l->len = 0;
    uint32_t cp;
    while (l->len < l->max && (cp = utf8_next(&utf8)) != 0) l->cp[l->len++] = cp;
    l->pos = l->len;
    l->scroll = 0;
}

void ui_line_get(const ui_line_t *l, char *out, int cap) {
    int o = 0;
    for (int i = 0; i < l->len; i++) {
        char u[4];
        const int k = utf8_put(l->cp[i], u);
        if (o + k > cap - 1) break;
        memcpy(out + o, u, (size_t)k);
        o += k;
    }
    out[o] = 0;
}

static void insert_cp(ui_line_t *l, uint32_t cp) {
    if (l->overwrite && l->pos < l->len) {
        l->cp[l->pos++] = cp;
        return;
    }
    if (l->len >= l->max) return;
    memmove(&l->cp[l->pos + 1], &l->cp[l->pos], (size_t)(l->len - l->pos) * sizeof l->cp[0]);
    l->cp[l->pos++] = cp;
    l->len++;
}

void ui_line_insert(ui_line_t *l, const char *utf8) {
    uint32_t cp;
    while ((cp = utf8_next(&utf8)) != 0) insert_cp(l, cp);
}

bool ui_line_key(ui_line_t *l, const kbd_key_t *k) {
    const bool fresh = l->fresh;
    l->fresh = false;
    if (k->mods & (KMOD_CTRL | KMOD_ALT)) {
        if ((k->mods & KMOD_CTRL) && k->code == 'y') return l->len = l->pos = 0, true;
        if ((k->mods & KMOD_CTRL) && k->code == KEY_LEFT) {
            while (l->pos > 0 && l->cp[l->pos - 1] == ' ') l->pos--;
            while (l->pos > 0 && l->cp[l->pos - 1] != ' ') l->pos--;
            return true;
        }
        if ((k->mods & KMOD_CTRL) && k->code == KEY_RIGHT) {
            while (l->pos < l->len && l->cp[l->pos] != ' ') l->pos++;
            while (l->pos < l->len && l->cp[l->pos] == ' ') l->pos++;
            return true;
        }
        return false;
    }
    switch (k->code) {
        case KEY_LEFT: if (l->pos > 0) l->pos--; return true;
        case KEY_RIGHT: if (l->pos < l->len) l->pos++; return true;
        case KEY_HOME: l->pos = 0; return true;
        case KEY_END: l->pos = l->len; return true;
        case KEY_INS: l->overwrite = !l->overwrite; return true;
        case KEY_BS:
            if (l->pos > 0) {
                memmove(&l->cp[l->pos - 1], &l->cp[l->pos], (size_t)(l->len - l->pos) * sizeof l->cp[0]);
                l->pos--, l->len--;
            }
            return true;
        case KEY_DEL:
            if (l->pos < l->len) {
                memmove(&l->cp[l->pos], &l->cp[l->pos + 1], (size_t)(l->len - l->pos - 1) * sizeof l->cp[0]);
                l->len--;
            }
            return true;
        default:
            if (KEY_IS_CHAR(k->code)) {
                if (fresh) l->len = l->pos = 0;
                insert_cp(l, k->code);
                return true;
            }
            return false;
    }
}

void ui_line_draw(ui_line_t *l, int x, int y, int w, uint8_t attr, bool cursor) {
    if (l->pos < l->scroll) l->scroll = l->pos;
    if (l->pos >= l->scroll + w) l->scroll = l->pos - w + 1;
    for (int i = 0; i < w; i++) {
        const int k = l->scroll + i;
        scr_put(x + i, y, k < l->len ? l->cp[k] : ' ', attr);
    }
    if (cursor) vid_cursor(x + l->pos - l->scroll, y, true);
}

/* ---- message box ---- */

static int count_items(const char *s, char sep) {
    int n = 1;
    for (; *s; s++) n += *s == sep;
    return n;
}

/* item i of a sep-separated list, copied; returns its width in characters */
static int item(const char *s, char sep, int i, char *out, int cap) {
    while (i > 0 && *s)
        if (*s++ == sep) i--;
    int n = 0;
    while (*s && *s != sep && n < cap - 1) out[n++] = *s++;
    out[n] = 0;
    return utf8_len(out);
}

static uint32_t lower(uint32_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0x0410 && c <= 0x042F) return c + 32;
    return c;
}

static void draw_buttons(const ui_scheme_t *s, const char *buttons, int nb, int sel, int x, int w, int y) {
    int total = 0;
    char b[48];
    for (int i = 0; i < nb; i++) total += item(buttons, '|', i, b, sizeof b) + 4 + (i ? 2 : 0);
    int bx = x + (w - total) / 2;
    const uint8_t sh = (uint8_t)(s->text & 0xF0);
    for (int i = 0; i < nb; i++) {
        const int n = item(buttons, '|', i, b, sizeof b);
        const uint8_t a = i == sel ? s->button_sel : s->button;
        scr_put(bx, y, ' ', a);
        scr_put(bx + 1, y, i == sel ? 0x25BA : ' ', a);
        scr_puts(bx + 2, y, b, a);
        scr_put(bx + 2 + n, y, i == sel ? 0x25C4 : ' ', a);
        scr_put(bx + 3 + n, y, ' ', a);
        scr_put(bx + 4 + n, y, 0x2584, sh);                     /* the button's shadow */
        for (int k = 1; k < n + 5; k++) scr_put(bx + k, y + 1, 0x2580, sh);
        bx += n + 6;
    }
}

int ui_msg(const ui_scheme_t *s, const char *title, const char *text, const char *buttons) {
    const int nl = count_items(text, '\n'), nb = count_items(buttons, '|');
    int w = utf8_len(title) + 8;
    char line[256];
    for (int i = 0; i < nl; i++) {
        const int n = item(text, '\n', i, line, sizeof line);
        if (n + 8 > w) w = n + 8;
    }
    int bw = 0;
    for (int i = 0; i < nb; i++) bw += item(buttons, '|', i, line, sizeof line) + 6;
    if (bw + 6 > w) w = bw + 6;
    const int h = nl + 6;
    ui_win_t win;
    ui_win_center(&win, w, h, s->frame, title, true);
    w = win.w;
    for (int i = 0; i < nl; i++) {
        const int n = item(text, '\n', i, line, sizeof line);
        scr_putsn(win.x + (w - n) / 2 > win.x + 2 ? win.x + (w - n) / 2 : win.x + 2, win.y + 2 + i, line, w - 4, s->text,
                  false);
    }
    vid_cursor(0, 0, false);
    int sel = 0;
    for (;;) {
        draw_buttons(s, buttons, nb, sel, win.x, w, win.y + h - 3);
        kbd_key_t k;
        sys_key(&k, -1);
        if (k.code == KEY_ESC) { sel = -1; break; }
        if (k.code == KEY_ENTER || k.code == ' ') break;
        if (k.code == KEY_LEFT || (k.code == KEY_TAB && (k.mods & KMOD_SHIFT))) sel = (sel + nb - 1) % nb;
        else if (k.code == KEY_RIGHT || k.code == KEY_TAB) sel = (sel + 1) % nb;
        else if (KEY_IS_CHAR(k.code)) {
            int hit = -1;      /* the first letter of a button chooses it */
            for (int i = 0; i < nb && hit < 0; i++) {
                item(buttons, '|', i, line, sizeof line);
                const char *p = line;
                if (lower(utf8_next(&p)) == lower(k.code)) hit = i;
            }
            if (hit >= 0) { sel = hit; break; }
        }
    }
    ui_win_close(&win);
    return sel;
}

bool ui_input(const char *title, const char *prompt, char *buf, int cap) {
    const int w = vid_cols() > 80 ? 70 : 64, h = 7;
    ui_win_t win;
    ui_win_center(&win, w, h, UI_DIALOG.frame, title, true);
    scr_putsn(win.x + 3, win.y + 2, prompt, w - 6, UI_DIALOG.text, false);
    static ui_line_t l;
    ui_line_init(&l, buf, UI_LINE_MAX);
    l.fresh = true;
    bool ok = false;
    for (;;) {
        ui_line_draw(&l, win.x + 3, win.y + 3, w - 6, UI_DIALOG.input, true);
        kbd_key_t k;
        sys_key(&k, -1);
        if (k.code == KEY_ESC) break;
        if (k.code == KEY_ENTER) { ok = true; break; }
        ui_line_key(&l, &k);
    }
    if (ok) ui_line_get(&l, buf, cap);
    vid_cursor(0, 0, false);
    ui_win_close(&win);
    return ok;
}

/* ---- list menu ---- */

/* the item without its '~', and the character position of its hot letter */
static int strip_hot(const char *in, char *out, int cap, int *hotpos) {
    int n = 0, chars = 0;
    *hotpos = -1;
    for (; *in && n < cap - 1; in++) {
        if (*in == '~') {
            *hotpos = chars;
            continue;
        }
        if (((uint8_t)*in & 0xC0) != 0x80) chars++;
        out[n++] = *in;
    }
    out[n] = 0;
    return chars;
}

static uint32_t cp_at(const char *s, int i) {
    while (i-- > 0 && utf8_next(&s)) {}
    return utf8_next(&s);
}

int ui_menu(const char *title, const char *items, int x, int y, int sel) {
    const int n = count_items(items, '|');
    char it[96], clean[96];
    int w = utf8_len(title ? title : "") + 6, hp;
    for (int i = 0; i < n; i++) {
        item(items, '|', i, it, sizeof it);
        const int len = strip_hot(it, clean, sizeof clean, &hp) + (strchr(clean, '\t') ? 3 : 0);
        if (len + 8 > w) w = len + 8;
    }
    const int h = n + 2;
    if (x < 0) x = (vid_cols() - w) / 2;
    if (y < 0) y = (vid_rows() - h) / 2 - 1;
    ui_win_t win;
    ui_win_open(&win, x, y, w, h, UI_MENU.frame, title, false);
    vid_cursor(0, 0, false);
    if (sel < 0 || sel >= n) sel = 0;
    for (;;) {
        for (int i = 0; i < n; i++) {
            item(items, '|', i, it, sizeof it);
            const int yy = win.y + 1 + i;
            if (it[0] == '-' && !it[1]) {
                scr_put(win.x + 1, yy, 0x251C, UI_MENU.frame);
                scr_fill(win.x + 2, yy, w - 4, 1, 0x2500, UI_MENU.frame);
                scr_put(win.x + w - 2, yy, 0x2524, UI_MENU.frame);
                continue;
            }
            strip_hot(it, clean, sizeof clean, &hp);
            const uint8_t a = i == sel ? UI_MENU.sel : UI_MENU.text, ah = i == sel ? UI_MENU.sel_hot : UI_MENU.hot;
            scr_fill(win.x + 2, yy, w - 4, 1, ' ', a);
            char *tab = strchr(clean, '\t');
            if (tab) {                          /* "Save\tF2": the shortcut right-aligned */
                *tab = 0;
                scr_puts(win.x + w - 3 - utf8_len(tab + 1), yy, tab + 1, a);
            }
            scr_putsn(win.x + 3, yy, clean, w - 6, a, false);
            if (hp >= 0) scr_put(win.x + 3 + hp, yy, cp_at(clean, hp), ah);
        }
        kbd_key_t k;
        sys_key(&k, -1);
        const int dir = k.code == KEY_UP ? -1 : k.code == KEY_DOWN ? 1 : 0;
        if (dir) {
            do {
                sel = (sel + n + dir) % n;
                item(items, '|', sel, it, sizeof it);
            } while (it[0] == '-' && !it[1]);
            continue;
        }
        if (k.code == KEY_HOME) { sel = 0; continue; }
        if (k.code == KEY_END) { sel = n - 1; continue; }
        if (k.code == KEY_ESC) { sel = -1; break; }
        if (k.code == KEY_LEFT) { sel = UI_MENU_LEFT; break; }
        if (k.code == KEY_RIGHT) { sel = UI_MENU_RIGHT; break; }
        if (k.code == KEY_ENTER) break;
        if (KEY_IS_CHAR(k.code)) {
            int hit = -1;
            for (int i = 0; i < n && hit < 0; i++) {
                item(items, '|', i, it, sizeof it);
                strip_hot(it, clean, sizeof clean, &hp);
                if (hp >= 0 && lower(cp_at(clean, hp)) == lower(k.code)) hit = i;
            }
            if (hit >= 0) { sel = hit; break; }
        }
    }
    ui_win_close(&win);
    return sel;
}

/* ---- progress ---- */

void ui_progress_open(ui_progress_t *p, const char *title) {
    p->w = vid_cols() > 80 ? 64 : 58;
    ui_win_center(&p->win, p->w, 8, UI_DIALOG.frame, title, true);
    vid_cursor(0, 0, false);
}

static void progress_draw(ui_progress_t *p, const char *l1, const char *l2, int frac) {
    const int x = p->win.x + 3, w = p->w - 6, y = p->win.y + 2;
    scr_putsn(x, y, l1 ? l1 : "", w, UI_DIALOG.text, true);
    scr_putsn(x, y + 1, l2 ? l2 : "", w, UI_DIALOG.text, true);
    if (frac < 0) frac = 0;
    if (frac > 1000) frac = 1000;
    const int fill = frac * w / 1000;
    for (int i = 0; i < w; i++) scr_put(x + i, y + 3, i < fill ? 0x2588 : 0x2591, 0x71);
}

bool ui_progress_update(ui_progress_t *p, const char *l1, const char *l2, int frac) {
    progress_draw(p, l1, l2, frac);
    sys_poll();
    kbd_key_t k;
    while (kbd_get(&k))
        if (k.code == KEY_ESC && ui_msg(&UI_ERROR, "Cancel", "Stop the operation?", "Yes|No") == 0) return false;
    return true;
}

void ui_progress_close(ui_progress_t *p) { ui_win_close(&p->win); }

void ui_keybar(int y, const char *const labels[10]) {
    const int W = vid_cols();
    const int slot = W / 10;
    scr_fill(0, y, W, 1, ' ', 0x07);
    for (int i = 0; i < 10; i++) {
        const int x = i * slot;
        const char *num = i == 9 ? "10" : (const char[]){(char)('1' + i), 0};
        const int nn = i == 9 ? 2 : 1;
        scr_puts(x, y, num, 0x07);
        const int lw = (i == 9 ? W - x : slot) - nn - (i == 9 ? 0 : 1);
        scr_fill(x + nn, y, lw, 1, ' ', 0x30);
        if (labels[i]) scr_putsn(x + nn, y, labels[i], lw, 0x30, false);
    }
}
