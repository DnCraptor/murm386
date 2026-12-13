/*
 * frank-dev — the file dialog (ui.h ui_file_dialog): a name line over the
 * directory's list, in the manner of Turbo Pascal's Open and Save As.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include "fs.h"
#include "screen.h"
#include "ui.h"

bool ui_file_dialog(const char *title, char *path, int cap, bool save) {
    char dir[FSX_PATH], name[FSX_PATH] = "";
    strncpy(dir, path && *path ? path : "/", sizeof dir - 1);
    dir[sizeof dir - 1] = 0;
    if (!fsx_is_dir(dir)) {                     /* a file: its directory, its name in the line */
        strncpy(name, fsx_name(dir), sizeof name - 1);
        fsx_parent(dir);
    }
    const int W = vid_cols(), H = vid_rows();
    const int w = W > 80 ? 70 : 60, h = H > 30 ? 26 : 21;
    ui_win_t win;
    ui_win_center(&win, w, h, UI_DIALOG.frame, title, true);
    const int x0 = win.x + 3, iw = w - 6;
    const int list_y = win.y + 5, list_h = h - 8;
    static ui_line_t line;
    ui_line_init(&line, name, UI_LINE_MAX);
    line.fresh = true;                          /* the first key typed replaces the suggested name */
    fsx_list_t l = {0};
    int cur = 0, top = 0, focus = save ? 0 : 1;
    bool ok = false, reread = true;
    for (;;) {
        if (reread) {
            fsx_list_read(&l, dir, false);
            fsx_list_sort(&l, FSX_BY_NAME);
            cur = top = 0;
            if (name[0])
                for (int i = 0; i < l.n; i++)
                    if (!strcmp(l.e[i].name, name)) cur = i;
            reread = false;
        }
        if (cur >= l.n) cur = l.n - 1;
        if (cur < 0) cur = 0;
        if (cur < top) top = cur;
        if (cur >= top + list_h) top = cur - list_h + 1;
        /* draw */
        scr_puts(x0, win.y + 2, "Name", focus == 0 ? UI_DIALOG.hot : UI_DIALOG.text);
        ui_line_draw(&line, x0 + 5, win.y + 2, iw - 5, UI_DIALOG.input, focus == 0);
        char d[FSX_PATH + 4];
        strcpy(d,dir);
        const int dl = utf8_len(d);
        scr_putsn(x0, win.y + 3, dl > iw ? d + utf8_offset(d, dl - iw) : d, iw, UI_DIALOG.text, true);
        scr_puts(x0, list_y - 1, "Files", focus == 1 ? UI_DIALOG.hot : UI_DIALOG.text);
        for (int r = 0; r < list_h; r++) {
            const int k = top + r;
            /* black on cyan; the bar white on blue in the list, black on grey out of it */
            const uint8_t a = k == cur ? (focus == 1 ? 0x1F : 0x70) : 0x30;
            scr_fill(x0, list_y + r, iw, 1, ' ', 0x30);
            if (k >= l.n) continue;
            const fsx_entry_t *e = &l.e[k];
            scr_fill(x0, list_y + r, iw, 1, ' ', a);
            const int used = e->width;
            scr_putsn(x0 + 1, list_y + r, e->name, iw - 12, a, false);
            if (e->attr & AM_DIR) scr_put(x0 + 1 + used, list_y + r, '\\', a);
            else {
                char sz[16];
                snprintf(sz, sizeof sz, "%10lu", (unsigned long)e->size);
                scr_puts(x0 + iw - 11, list_y + r, sz, a);
            }
        }
        scr_putsn(x0, win.y + h - 2, "Tab: name/list   Enter: open   Esc: cancel", iw, UI_DIALOG.text, true);
        if (focus == 1) vid_cursor(0, 0, false);

        kbd_key_t k;
        sys_key(&k, -1);
        if (k.code == KEY_ESC) break;
        if (k.code == KEY_TAB) {
            focus ^= 1;
            continue;
        }
        if (focus == 1) {
            const fsx_entry_t *e = l.n ? &l.e[cur] : NULL;
            switch (k.code) {
                case KEY_UP: cur--; break;
                case KEY_DOWN: cur++; break;
                case KEY_PGUP: cur -= list_h - 1; break;
                case KEY_PGDN: cur += list_h - 1; break;
                case KEY_HOME: cur = 0; break;
                case KEY_END: cur = l.n - 1; break;
                case KEY_ENTER:
                    if (!e) break;
                    if (e->attr & AM_DIR) {
                        char nd[FSX_PATH];
                        if (!strcmp(e->name, "..")) strncpy(name, fsx_name(dir), sizeof name - 1);
                        else name[0] = 0;
                        if (!fsx_join(dir, e->name, nd)) { ui_msg(&UI_ERROR,title,"Invalid DOS path","OK"); continue; }
                        strcpy(dir, nd);
                        reread = true;
                    } else {
                        if (!fsx_join(dir, e->name, name)) { ui_msg(&UI_ERROR,title,"Invalid DOS path","OK"); continue; }
                        strncpy(path, name, (size_t)cap - 1);
                        path[cap - 1] = 0;
                        ok = true;
                    }
                    break;
                default:
                    if (KEY_IS_CHAR(k.code) && !(k.mods & (KMOD_CTRL | KMOD_ALT))) {
                        focus = 0;                  /* typing goes to the name */
                        line.fresh = true;
                        ui_line_key(&line, &k);
                    }
            }
            if (ok) break;
            /* moving through the list puts the file under the bar in the name line */
            if (focus == 1 && l.n && k.code != KEY_ENTER) {
                const int c = cur < 0 ? 0 : cur >= l.n ? l.n - 1 : cur;
                if (!(l.e[c].attr & AM_DIR)) ui_line_set(&line, l.e[c].name);
            }
            continue;
        }
        /* the name line */
        if (k.code == KEY_ENTER) {
            char text[FSX_PATH], full[FSX_PATH];
            ui_line_get(&line, text, sizeof text);
            if (!text[0]) continue;
            if (!fsx_join(dir, text, full)) { ui_msg(&UI_ERROR,title,"Invalid DOS path","OK"); continue; }
            if (fsx_is_dir(full)) {
                strcpy(dir, full);
                ui_line_set(&line, "");
                name[0] = 0;
                reread = true;
                continue;
            }
            if (!save && !fsx_exists(full)) {
                ui_msg(&UI_ERROR, title, "No such file", "OK");
                continue;
            }
            strncpy(path, full, (size_t)cap - 1);
            path[cap - 1] = 0;
            ok = true;
            break;
        }
        if (k.code == KEY_DOWN || k.code == KEY_UP) {
            focus = 1;
            continue;
        }
        ui_line_key(&line, &k);
    }
    fsx_list_free(&l);
    vid_cursor(0, 0, false);
    ui_win_close(&win);
    return ok;
}
