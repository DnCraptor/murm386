/*
 * frank-dev — the commander: two panels in the manner of Volkov
 * Commander and Norton Commander, a command line, the user screen behind them.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Screen: the panels take rows 0..H-3, the command line row H-2, the function
 * keys row H-1. Behind the panels is the user screen, where commands print;
 * Ctrl+O shows it. A panel: a double frame, a header row, the files in four
 * columns (name, size, date, time), a separator and an information row.
 */
/* Murm386 port. Panels operate on DOS paths. Commands go to FCOM. */
#include "fs.h"
#include "lang.h"
#include "run.h"
#include "ide.h"
#include "screen.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <dos_yield.h>
#include <native_process.h>
#include <io.h>

static native_dos_process_requirements requirements = {
    .struct_size = sizeof(native_dos_process_requirements),
    .native_stack_size = 32u * 1024u,
};
native_dos_process_requirements *__native_dos_process_requirements(void) {
    return &requirements;
}

/* colours (Volkov Commander's) */
#define A_PANEL   0x1B      /* cyan on blue: frame, files */
#define A_DIR     0x1F      /* white on blue: directories */
#define A_EXEC    0x1A      /* light green on blue: sources and programs */
#define A_HEAD    0x1E      /* yellow on blue: column titles */
#define A_MARK    0x1E      /* yellow on blue: selected files */
#define A_BAR     0x30      /* black on cyan: the cursor bar, the active title */
#define A_BARMARK 0x34      /* red on cyan: a selected file under the bar (yellow on cyan is hard to read) */
#define A_CMD     0x07      /* the command line */

typedef struct {
    char path[FSX_PATH];
    char *last[FSX_DRIVES];
    fsx_list_t l;
    int cur, top;
    fsx_sort_t sort;
} panel_t;

static panel_t P[2];
static int act;                     /* the active panel */
static bool panels_on = true;
static bool show_hidden;
static ui_line_t cmd;

#define HIST 16
static char hist[HIST][384];
static int hist_n, hist_pos;

/* ---- geometry ---- */
static int W, H;
static int px(int i) { return i ? W / 2 : 0; }
static int pw(int i) { return i ? W - W / 2 : W / 2; }
static int ph(void) { return H - 2; }
static int list_rows(void) { return ph() - 5; }          /* rows 2 .. ph-4 */
static int name_w(int i) { return pw(i) - 2 - 25; }      /* name | size(9) | date(8) | time(5) */

static bool is_exec(const char *name) {
    const char *d = last_dot(name);
    return d && (dev_file(name) || !strcasecmp(d,".com") || !strcasecmp(d,".exe") ||
                 !strcasecmp(d,".bat") || !strcasecmp(d,".cmd") || !strcasecmp(d,".elf"));
}

static fsx_entry_t *cur_entry(panel_t *p) { return p->l.n ? &p->l.e[p->cur] : NULL; }

static int marked(panel_t *p, uint64_t *bytes) {
    int n = 0;
    uint64_t b = 0;
    for (int i = 0; i < p->l.n; i++)
        if (p->l.e[i].mark) n++, b += p->l.e[i].size;
    if (bytes) *bytes = b;
    return n;
}

static void fmt_size(uint32_t s, char *out) {
    if (s < 1000000000u) snprintf(out, 10, "%9lu", (unsigned long)s);
    else snprintf(out, 10, "%8luK", (unsigned long)(s / 1024));
}

static void fmt_date(uint16_t d, char *out) {
    snprintf(out, 9, "%02u.%02u.%02u", d & 31, (d >> 5) & 15, ((d >> 9) + 1980) % 100);
}

static void fmt_time(uint16_t t, char *out) { snprintf(out, 6, "%02u:%02u", (t >> 11) % 24, (t >> 5) & 63); }

/* ---- drawing ---- */

static void draw_entry(int i, int row, const fsx_entry_t *e, bool bar) {
    const int x = px(i) + 1, y = 2 + row, nw = name_w(i);
    uint8_t a = A_PANEL;
    if (e) {
        if (e->attr & AM_DIR) a = A_DIR;
        else if (is_exec(e->name)) a = A_EXEC;
        if (e->mark) a = A_MARK;
    }
    if (bar) a = e && e->mark ? A_BARMARK : A_BAR;
    const uint8_t sep = bar ? a : A_PANEL;
    if (!e) {
        scr_fill(x, y, nw, 1, ' ', a);
        scr_put(x + nw, y, 0x2502, sep);
        scr_fill(x + nw + 1, y, 9, 1, ' ', a);
        scr_put(x + nw + 10, y, 0x2502, sep);
        scr_fill(x + nw + 11, y, 8, 1, ' ', a);
        scr_put(x + nw + 19, y, 0x2502, sep);
        scr_fill(x + nw + 20, y, 5, 1, ' ', a);
        return;
    }
    scr_putsn(x, y, e->name, nw, a, true);
    if (e->width > nw) scr_put(x + nw - 1, y, '}', a);
    scr_put(x + nw, y, 0x2502, sep);
    char s[16];
    if (!strcmp(e->name, "..")) scr_puts(x + nw + 1, y, "►UP--DIR◄", a);
    else if (e->attr & AM_DIR) scr_puts(x + nw + 1, y, "►SUB-DIR◄", a);
    else fmt_size(e->size, s), scr_puts(x + nw + 1, y, s, a);
    scr_put(x + nw + 10, y, 0x2502, sep);
    if (e->date) fmt_date(e->date, s); else strcpy(s, "        ");
    scr_puts(x + nw + 11, y, s, a);
    scr_put(x + nw + 19, y, 0x2502, sep);
    if (e->date) fmt_time(e->time, s); else strcpy(s, "     ");
    scr_puts(x + nw + 20, y, s, a);
}

static void draw_panel(int i) {
    panel_t *p = &P[i];
    const int x = px(i), w = pw(i), h = ph(), nw = name_w(i);
    ui_frame(x, 0, w, h, A_PANEL, true, NULL);
    /* the column lines and their junctions */
    for (int y = 1; y < h - 3; y++) {
        scr_fill(x + 1, y, w - 2, 1, ' ', A_PANEL);
        scr_put(x + 1 + nw, y, 0x2502, A_PANEL);
        scr_put(x + 1 + nw + 10, y, 0x2502, A_PANEL);
        scr_put(x + 1 + nw + 19, y, 0x2502, A_PANEL);
    }
    scr_put(x + 1 + nw, 0, 0x2564, A_PANEL);
    scr_put(x + 1 + nw + 10, 0, 0x2564, A_PANEL);
    scr_put(x + 1 + nw + 19, 0, 0x2564, A_PANEL);
    scr_put(x, h - 3, 0x255F, A_PANEL);
    scr_fill(x + 1, h - 3, w - 2, 1, 0x2500, A_PANEL);
    scr_put(x + w - 1, h - 3, 0x2562, A_PANEL);
    scr_put(x + 1 + nw, h - 3, 0x2534, A_PANEL);
    scr_put(x + 1 + nw + 10, h - 3, 0x2534, A_PANEL);
    scr_put(x + 1 + nw + 19, h - 3, 0x2534, A_PANEL);
    scr_puts(x + 1 + (nw - 4) / 2, 1, "Name", A_HEAD);
    scr_puts(x + 1 + nw + 3, 1, "Size", A_HEAD);
    scr_puts(x + 1 + nw + 13, 1, "Date", A_HEAD);
    scr_puts(x + 1 + nw + 20, 1, "Time", A_HEAD);
    /* the title: the path, highlighted on the active panel */
    const char *t = p->path;
    int tl = utf8_len(t);
    const char *ts = t;
    if (tl > w - 4) ts = t + utf8_offset(t, tl - (w - 4)), tl = w - 4;
    const int tx = x + (w - tl) / 2;
    const uint8_t ta = i == act ? A_BAR : A_PANEL;
    scr_put(tx - 1, 0, ' ', ta);
    scr_puts(tx, 0, ts, ta);
    scr_put(tx + tl, 0, ' ', ta);
    /* the files */
    const int rows = list_rows();
    for (int r = 0; r < rows; r++) {
        const int k = p->top + r;
        draw_entry(i, r, k < p->l.n ? &p->l.e[k] : NULL, i == act && k == p->cur && k < p->l.n);
    }
    /* the information row */
    const int iy = h - 2;
    scr_fill(x + 1, iy, w - 2, 1, ' ', A_PANEL);
    uint64_t bytes;
    const int nm = marked(p, &bytes);
    char s[96];
    if (nm) {
        snprintf(s, sizeof s, "%llu bytes in %d selected file%s", (unsigned long long)bytes, nm, nm == 1 ? "" : "s");
        const int sl = utf8_len(s);
        scr_putsn(x + 1 + (w - 2 - sl > 0 ? (w - 2 - sl) / 2 : 0), iy, s, w - 2, A_MARK, false);
    } else if (cur_entry(p)) {
        const fsx_entry_t *e = cur_entry(p);
        scr_putsn(x + 1, iy, e->name, nw, A_PANEL, false);
        char z[16];
        if (!strcmp(e->name, "..")) strcpy(z, "►UP--DIR◄");
        else if (e->attr & AM_DIR) strcpy(z, "►SUB-DIR◄");
        else fmt_size(e->size, z);
        scr_puts(x + 1 + nw + 1, iy, z, A_PANEL);
        if (e->date) {
            fmt_date(e->date, z), scr_puts(x + 1 + nw + 11, iy, z, A_PANEL);
            fmt_time(e->time, z), scr_puts(x + 1 + nw + 20, iy, z, A_PANEL);
        }
    }
}

static void prompt(char *out, int cap) {
    snprintf(out, (size_t)cap, "%s>", P[act].path);
}

static void draw_cmdline(void) {
    char pr[FSX_PATH + 8];
    prompt(pr, sizeof pr);
    int pl = utf8_len(pr);
    const char *ps = pr;
    if (pl > W / 2) ps = pr + utf8_offset(pr, pl - W / 2), pl = W / 2;
    scr_fill(0, H - 2, W, 1, ' ', A_CMD);
    scr_puts(0, H - 2, ps, A_CMD);
    scr_puts(W - 3, H - 2, "FDC", 0x17);
    ui_line_draw(&cmd, pl, H - 2, W - pl - 4, A_CMD, true);
}

static const char *const keys_main[10] = {"Help", "Menu", "View", "Edit", "Copy", "RenMov", "Mkdir", "Delete", "PullDn", "Quit"};

static void draw_clock(void) {
    if (!panels_on) return;
    union REGS r = {0};
    r.h.ah = 0x2c;
    int386(0x21,&r,&r);
    char s[8];
    snprintf(s,sizeof s,"%02u:%02u",r.h.ch,r.h.cl);
    scr_puts(W - 6,0,s,A_BAR);
}

static void draw_all(void) {
    W = vid_cols(), H = vid_rows();
    if (panels_on) {
        draw_panel(0);
        draw_panel(1);
        draw_clock();
    }
    draw_cmdline();
    ui_keybar(H - 1, keys_main);
}

static void show_panels(bool on) {
    if (!on) screen_user(false);
    panels_on = on;
    draw_all();
}

/* ---- panel contents ---- */

static void fix_cursor(panel_t *p) {
    if (p->cur >= p->l.n) p->cur = p->l.n - 1;
    if (p->cur < 0) p->cur = 0;
    const int rows = list_rows();
    if (p->cur < p->top) p->top = p->cur;
    if (p->cur >= p->top + rows) p->top = p->cur - rows + 1;
    if (p->top < 0) p->top = 0;
}

static void find_name(panel_t *p, const char *name) {
    for (int i = 0; i < p->l.n; i++)
        if (!strcasecmp(p->l.e[i].name, name)) {
            p->cur = i;
            break;
        }
    fix_cursor(p);
}

static void reread(panel_t *p, const char *keep) {
    char k[FSX_PATH] = "";
    if (keep) strncpy(k, keep, sizeof k - 1);
    else if (cur_entry(p)) strncpy(k, cur_entry(p)->name, sizeof k - 1);
    FRESULT r = fsx_list_read(&p->l, p->path, show_hidden);
    if (r != FR_OK && (r == 3 || r == 15 || r == 21)) {
        p->path[3] = 0;
        r = fsx_list_read(&p->l,p->path,show_hidden);
    }
    if (r) ui_msg(&UI_ERROR, p->path, fsx_error(r), "OK");
    fsx_list_sort(&p->l, p->sort);
    p->cur = 0;
    if (k[0]) find_name(p, k);
    fix_cursor(p);
}

static void reread_both(void) {
    reread(&P[0], NULL);
    reread(&P[1], NULL);
}

static void enter_dir(panel_t *p, const char *name) {
    char np[FSX_PATH], back[FSX_PATH] = "";
    if (!strcmp(name, "..")) strncpy(back, fsx_name(p->path), sizeof back - 1);
    if (!fsx_join(p->path, name, np)) {
        ui_msg(&UI_ERROR, "Directory",fsx_error(FR_INVALID_NAME),"OK");
        return;
    }
    if (!fsx_is_dir(np)) return;
    strcpy(p->path, np);
    p->top = 0;
    reread(p, back[0] ? back : "..");
}

/* ---- drives ---- */

static void drive_menu(int i) {
    panel_t *p = &P[i];
    int cur = fsx_drive(p->path);
    char paths[FSX_PATH], items[160] = "";
    int drives[FSX_DRIVES], n = 0, selected = 0;
    for (int j=0; j<FSX_DRIVES; j++) {
        if (!fs_cwd(j,paths)) continue;
        if (j == cur) selected = n;
        drives[n++] = j;
        char item[] = "|~A:";
        item[2] += j;
        strcat(items,item+(n == 1));
    }
    if (!n) return;
    int s;
    if (n+3 > H) {
        char letter[4] = {(char)('A'+cur),0};
        if (!ui_input("Drive","Drive letter",letter,sizeof letter) || !*letter) return;
        s = 0;
        while (s<n && drives[s] != (letter[0]|32)-'a') s++;
        if (s == n) return;
    } else s = ui_menu(i ? "Right" : "Left",items,px(i)+2,1,selected);
    if (s < 0) return;
    int drive = drives[s];
    if (!p->last[cur]) p->last[cur] = malloc(FSX_PATH);
    if (p->last[cur]) strcpy(p->last[cur],p->path);
    if (p->last[drive] && fsx_is_dir(p->last[drive])) strcpy(p->path,p->last[drive]);
    else if (!fs_cwd(drive,p->path)) return;
    p->cur = p->top = 0;
    reread(p,"");
}

/* ---- operations ---- */

typedef struct {
    ui_progress_t pg;
    const char *title;
    uint32_t last_us;
} op_ctx_t;

static bool op_progress(void *c, const char *src, uint64_t done, uint64_t size) {
    op_ctx_t *o = c;
    const uint32_t now = dos_yield();
    if (now - o->last_us < 100000u && done != size) return true;
    o->last_us = now;
    char l2[64];
    if (size) snprintf(l2, sizeof l2, "%llu of %llu KB", (unsigned long long)(done / 1024), (unsigned long long)(size / 1024));
    else l2[0] = 0;
    return ui_progress_update(&o->pg, src, l2, size ? (int)(done * 1000 / size) : 0);
}

static int op_exists(void *c, const char *dst) {
    (void)c;
    char m[FSX_PATH + 32];
    snprintf(m, sizeof m, "The file already exists:\n%s", dst);
    const int a = ui_msg(&UI_ERROR, "Warning", m, "Overwrite|All|Skip|Cancel");
    return a < 0 ? 3 : a;
}

static void error_box(const char *what, const char *path, FRESULT r) {
    char m[FSX_PATH + 96];
    snprintf(m, sizeof m, "%s\n%s\n%s", what, path, fsx_error(r));
    ui_msg(&UI_ERROR, "Error", m, "OK");
}

/* the files an operation works on: the marked ones, or the one under the bar */
static int target_count(panel_t *p) {
    int n = marked(p,NULL);
    if (!n && cur_entry(p) && strcmp(cur_entry(p)->name,"..")) n = 1;
    return n;
}

static int first_target(panel_t *p) {
    for (int i=0; i<p->l.n; i++) if (p->l.e[i].mark) return i;
    return p->cur;
}

static void copy_move(bool move) {
    panel_t *p = &P[act], *o = &P[act ^ 1];
    const int n = target_count(p), first = first_target(p);
    if (!n) return;
    char dest[FSX_PATH + 4], q[FSX_PATH + 64];
    strcpy(dest,o->path);
    if (n == 1) snprintf(q, sizeof q, "%s \"%s\" to:", move ? "Rename or move" : "Copy", p->l.e[first].name);
    else snprintf(q, sizeof q, "%s %d files to:", move ? "Move" : "Copy", n);
    if (!ui_input(move ? "Rename/Move" : "Copy", q, dest, sizeof dest) || !dest[0]) return;
    char dpath[FSX_PATH];
    if (!fsx_join(p->path, dest, dpath)) { error_box("Cannot use", dest, FR_INVALID_NAME); return; }
    const bool into_dir = fsx_is_dir(dpath);
    if (!into_dir && n > 1) {
        error_box("Not a directory:", dpath, FR_NO_PATH);
        return;
    }
    op_ctx_t c = {.title = move ? "Move" : "Copy"};
    fsx_op_t op = {.progress = op_progress, .exists = op_exists, .ctx = &c};
    ui_progress_open(&c.pg, c.title);
    char last[FSX_PATH] = "";
    for (int i = first; i < p->l.n; i++) {
        if (i != first && !p->l.e[i].mark) continue;
        fsx_entry_t *e = &p->l.e[i];
        char src[FSX_PATH], dst[FSX_PATH];
        if (!fsx_join(p->path,e->name,src) || (into_dir && !fsx_join(dpath,e->name,dst))) {
            ui_progress_close(&c.pg);
            error_box("Cannot use",e->name,FR_INVALID_NAME);
            goto done;
        }
        if (!into_dir) strcpy(dst,dpath);
        if (!strcasecmp(src,dst)) continue;
        const FRESULT r = move ? fsx_move(&op, src, dst) : fsx_copy(&op, src, dst);
        if (r != FR_OK) {
            ui_progress_close(&c.pg);
            if (!op.cancelled) error_box(move ? "Cannot move" : "Cannot copy", src, r);
            goto done;
        }
        e->mark = 0;
        strcpy(last, fsx_name(dst));
    }
    ui_progress_close(&c.pg);
done:
    reread(p, NULL);
    reread(o, last[0] ? last : NULL);
}

static void delete_files(void) {
    panel_t *p = &P[act];
    const int n = target_count(p), first = first_target(p);
    if (!n) return;
    char q[FSX_PATH + 64];
    if (n == 1) snprintf(q, sizeof q, "Delete \"%s\"%s?", p->l.e[first].name, (p->l.e[first].attr & AM_DIR) ? " and everything in it" : "");
    else snprintf(q, sizeof q, "Delete %d files?", n);
    if (ui_msg(&UI_ERROR, "Delete", q, "Delete|Cancel") != 0) return;
    op_ctx_t c = {.title = "Delete"};
    fsx_op_t op = {.progress = op_progress, .ctx = &c};
    ui_progress_open(&c.pg, "Delete");
    const int keep = p->cur;
    for (int i = first; i < p->l.n; i++) {
        if (i != first && !p->l.e[i].mark) continue;
        char path[FSX_PATH];
        if (!fsx_join(p->path, p->l.e[i].name, path)) {
            ui_progress_close(&c.pg);
            error_box("Invalid name",p->l.e[i].name,FR_INVALID_NAME);
            reread_both();
            return;
        }
        const FRESULT r = fsx_delete(&op, path);
        if (r != FR_OK) {
            ui_progress_close(&c.pg);
            if (!op.cancelled) error_box("Cannot delete", path, r);
            reread_both();
            return;
        }
    }
    ui_progress_close(&c.pg);
    reread(p, "");
    p->cur = keep;
    fix_cursor(p);
    reread(&P[act ^ 1], NULL);
}

static void make_dir(void) {
    panel_t *p = &P[act];
    char name[FSX_PATH] = "";
    if (!ui_input("Make directory", "Create the directory:", name, sizeof name) || !name[0]) return;
    char path[FSX_PATH];
    if (!fsx_join(p->path, name, path)) { error_box("Cannot create", name, FR_INVALID_NAME); return; }
    const FRESULT r = fsx_mkdir(path);
    if (r != FR_OK) error_box("Cannot create", path, r);
    reread(p, fsx_name(path));
    reread(&P[act ^ 1], NULL);
}

static void view_current(void) {
    panel_t *p = &P[act];
    fsx_entry_t *e = cur_entry(p);
    if (!e || (e->attr & AM_DIR)) return;
    char path[FSX_PATH];
    if (fsx_join(p->path,e->name,path)) dev_view(path);
    else error_box("Cannot open", e->name, FR_INVALID_NAME);
    W=vid_cols(); H=vid_rows();
    draw_all();
}

static void help(void) {
    ui_msg(&UI_DIALOG, "Help",
           "Tab: the other panel     Ins: select     + - *: select by mask\n"
           "Enter: open a directory, run a program, view a file\n"
           "F3 view  F4 edit  F5 copy  F6 rename/move  F7 mkdir  F8 delete\n"
           "F9 menu  F10 quit   Ctrl+O: the user screen   Ctrl+R: re-read\n"
           "Ctrl+F3..F6: sort by name, extension, time, size\n"
           "Ctrl+Enter: the name to the command line   Ctrl+E: history\n"
           "Alt+letter: jump to a name   Ctrl+H: hidden files\n"
           "Alt+F1, Alt+F2: left and right DOS drives\n"
           "F4 IDE: F2 save, F9 make, Ctrl+F9 run, Alt+X return\n"
           "Commands: run, lang, edit, view, play, or a DOS command",
           "OK");
}

/* select or unselect by a mask like "*.c" (case blind, * and ?) */
static uint32_t fold(uint32_t cp) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0x410 && cp <= 0x42f)) return cp+32;
    return cp == 0x401 ? 0x451 : cp;
}

static bool wild(const char *m, const char *s) {
    const char *star = NULL, *retry = NULL;
    if (!strcmp(m,"*.*")) return true;
    while (*s) {
        if (*m == '*') {
            star = ++m;
            retry = s;
            continue;
        }
        uint32_t pat = utf8_next(&m);
        uint32_t ch = utf8_next(&s);
        if (pat == '?' || fold(pat) == fold(ch)) continue;
        if (!star) return false;
        utf8_next(&retry);
        s = retry;
        m = star;
    }
    while (*m == '*') ++m;
    return !*m;
}

static void select_mask(bool on) {
    static char mask[64] = "*";
    if (!ui_input(on ? "Select" : "Unselect", "Files matching:", mask, sizeof mask)) return;
    panel_t *p = &P[act];
    for (int i = 0; i < p->l.n; i++)
        if (strcmp(p->l.e[i].name, "..") && !(p->l.e[i].attr & AM_DIR) && wild(mask, p->l.e[i].name)) p->l.e[i].mark = on;
}

static void run_command(const char *line);

static void pulldown(void) {
    panel_t *p = &P[act];
    const int s = ui_menu(act ? "Right" : "Left",
                          "Sort by ~name|Sort by ~extension|Sort by ~time|Sort by si~ze|~Unsorted|-|~Re-read|"
                          "~Hidden files on/off|-|~Drive...|-|New in ~IDE|~Languages",
                          px(act) + 2, 1, (int)p->sort);
    if (s == 11) run_command("edit");
    else if (s == 12) run_command("lang");
    else if (s == 9) drive_menu(act);
    else if (s >= 0 && s <= 4) {
        p->sort = (fsx_sort_t)s;
        reread(p, NULL);
    } else if (s == 6) reread(p, NULL);
    else if (s == 7) show_hidden = !show_hidden, reread_both();
}

static void run_command(const char *line) {
    panel_t *p = &P[act];
    while (*line == ' ') line++;
    if (!*line) { draw_all(); return; }
    char native[123], cwd[128];
    if (!dos_encode(line,native,sizeof native) || !dos_encode(p->path,cwd,sizeof cwd)) {
        ui_msg(&UI_ERROR,"Command","Use at most 122 DOS characters (CP866).","OK");
        return;
    }
    if (!fs_chdir(p->path)) { error_box("Cannot change directory",p->path,3); return; }
    if (!hist_n || strcmp(hist[(hist_n-1)%HIST],line)) {
        strcpy(hist[hist_n%HIST],line);
        ++hist_n;
    }
    hist_pos = hist_n;
    screen_user(true);
    printf("%s>%s\n",cwd,native);
    fflush(stdout);
    screen_capture();
    int err = 0;
    if (!dev_dispatch(native,p->path)) {
        err = fs_shell(line);
        screen_capture();
    }
    W = vid_cols();
    H = vid_rows();
    if (!panels_on) screen_user(false);
    if (err) error_box("Cannot start COMMAND.COM",line,err);
    char next[FSX_PATH];
    if (fs_cwd(-1,next) && strcasecmp(next,p->path)) {
        strcpy(p->path,next);
        p->cur = p->top = 0;
    }
    reread_both();
    draw_all();
}

/* Do not expand panel filenames as shell expressions. */
static bool shell_name(const char *s) {
    for (; *s; s++) if (strchr("%&|<>\"",*s)) return false;
    return true;
}

static void open_current(void) {
    panel_t *p = &P[act];
    fsx_entry_t *e = cur_entry(p);
    if (!e) return;
    if (e->attr & AM_DIR) {
        enter_dir(p, e->name);
        return;
    }
    if (is_exec(e->name) && shell_name(e->name)) {
        char line[48];
        snprintf(line,sizeof line,".\\%s",e->name);
        run_command(line);
    } else view_current();
}

int main(int argc,char **argv) {
    dos_malloc_set_policy(DOS_MALLOC_POLICY_RETURN_NULL);
    if (!fs_init()) {
        puts("FDC: not enough conventional memory");
        return 1;
    }
    if (!fs_cwd(-1,P[0].path)) {
        fs_close();
        puts("FDC: cannot access DOS current directory");
        return 1;
    }
    dos_lock_term(true);
    screen_capture();
    W = vid_cols();
    H = vid_rows();
    strcpy(P[1].path,P[0].path);
    dev_init(argc ? argv[0] : NULL);
    lang_init(P[0].path[0]);
    ui_line_init(&cmd,"",122);
    reread_both();
    draw_all();
    for (;;) {
        kbd_key_t k;
        if (!sys_key(&k,500)) {
            draw_clock();
            continue;
        }
        panel_t *p = &P[act];
        const bool ctrl = k.mods & KMOD_CTRL, alt = k.mods & KMOD_ALT, shift = k.mods & KMOD_SHIFT;
        const bool cmd_empty = cmd.len == 0;
        const int rows = list_rows();
        (void)shift;

        if (ctrl && k.code == 'o') {
            show_panels(!panels_on);
            continue;
        }
        if (!panels_on && k.code != KEY_ENTER && !KEY_IS_CHAR(k.code) && k.code != KEY_F10 && k.code != KEY_BS && k.code != KEY_ESC &&
            k.code != KEY_LEFT && k.code != KEY_RIGHT && k.code != KEY_HOME && k.code != KEY_END && k.code != KEY_DEL) {
            /* panels hidden: only the command line and Ctrl+O */
            if (!(ctrl && (k.code == 'e' || k.code == 'x'))) continue;
        }

        if (ctrl && k.code == KEY_ENTER) {
            if (cur_entry(p)) {
                char t[FSX_PATH + 2];
                snprintf(t, sizeof t, "%s ", cur_entry(p)->name);
                ui_line_insert(&cmd, t);
            }
        } else if (k.code == KEY_ENTER) {
            if (!cmd_empty) {
                char line[UI_LINE_MAX * 4];
                ui_line_get(&cmd, line, sizeof line);
                ui_line_set(&cmd, "");
                run_command(line);
                continue;
            }
            if (panels_on) open_current();
        } else if (ctrl && (k.code == 'e' || k.code == 'x')) {
            if (hist_n) {
                hist_pos += k.code == 'e' ? -1 : 1;
                if (hist_pos < hist_n - HIST) hist_pos = hist_n - HIST;
                if (hist_pos < 0) hist_pos = 0;
                if (hist_pos >= hist_n) {
                    hist_pos = hist_n;
                    ui_line_set(&cmd, "");
                } else ui_line_set(&cmd, hist[hist_pos % HIST]);
            }
        } else if (k.code == KEY_ESC) {
            ui_line_set(&cmd, "");
        } else if (k.code == KEY_TAB) {
            act ^= 1;
        } else if (k.code == KEY_UP) {
            p->cur--;
        } else if (k.code == KEY_DOWN) {
            p->cur++;
        } else if (k.code == KEY_PGUP) {
            p->cur -= rows - 1;
        } else if (k.code == KEY_PGDN) {
            p->cur += rows - 1;
        } else if ((k.code == KEY_HOME || k.code == KEY_END) && (cmd_empty || ctrl)) {
            p->cur = k.code == KEY_HOME ? 0 : p->l.n - 1;
        } else if (k.code == KEY_INS && cmd_empty) {
            fsx_entry_t *e = cur_entry(p);
            if (e && strcmp(e->name, "..")) e->mark ^= 1;
            p->cur++;
        } else if (cmd_empty && (k.hid == 0x57 || k.hid == 0x56)) {     /* keypad + and - */
            select_mask(k.hid == 0x57);
        } else if (cmd_empty && k.hid == 0x55) {                        /* keypad *: invert */
            for (int i = 0; i < p->l.n; i++)
                if (strcmp(p->l.e[i].name, "..") && !(p->l.e[i].attr & AM_DIR)) p->l.e[i].mark ^= 1;
        } else if (ctrl && k.code >= KEY_F3 && k.code <= KEY_F6) {
            p->sort = (fsx_sort_t)(k.code - KEY_F3);
            reread(p, NULL);
        } else if (ctrl && k.code == 'r') {
            lang_init(p->path[0]);
            reread_both();
        } else if (ctrl && k.code == 'h') {
            show_hidden = !show_hidden;
            reread_both();
        } else if (alt && KEY_IS_CHAR(k.code)) {
            /* jump to the next name that starts with the letter */
            for (int s = 1; s <= p->l.n; s++) {
                const int i = (p->cur + s) % p->l.n;
                const char *n = p->l.e[i].name;
                const uint32_t c = utf8_next(&n);
                if (fold(c) == fold(k.code)) {
                    p->cur = i;
                    break;
                }
            }
        } else if (alt && (k.code == KEY_F1 || k.code == KEY_F2)) {
            drive_menu(k.code == KEY_F2);
        } else if (!ctrl && !alt && k.code == KEY_F1) {
            help();
        } else if (k.code == KEY_F2 || k.code == KEY_F9) {
            pulldown();
        } else if (k.code == KEY_F3) {
            view_current();
        } else if (k.code == KEY_F4) {
            fsx_entry_t *e = cur_entry(p);
            char path[FSX_PATH] = "";
            if (e && !(e->attr & AM_DIR) && !fsx_join(p->path,e->name,path)) {
                error_box("Cannot edit",e->name,FR_INVALID_NAME);
            } else {
                ide_edit(path[0] ? path : NULL,p->path);
                W=vid_cols(); H=vid_rows();
                reread_both();
            }
        } else if (k.code == KEY_F5) {
            copy_move(false);
        } else if (k.code == KEY_F6) {
            copy_move(true);
        } else if (k.code == KEY_F7) {
            make_dir();
        } else if (k.code == KEY_F8 || (k.code == KEY_DEL && cmd_empty)) {
            delete_files();
        } else if (k.code == KEY_F10) {
            if (ui_msg(&UI_DIALOG,"Frank DEV Commander","Return to DOS?","Yes|No") == 0) break;
        } else if (ui_line_key(&cmd, &k)) {
            /* the command line took it */
        }
        fix_cursor(p);
        draw_all();
    }
    screen_user(true);
    fs_chdir(P[act].path);
    for (int j=0; j<2; j++) {
        fsx_list_free(&P[j].l);
        for (int d=0; d<FSX_DRIVES; d++) free(P[j].last[d]);
    }
    lang_done();
    fs_close();
    dos_lock_term(false);
    return 0;
}
