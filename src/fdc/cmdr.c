/*
 * frank-dev — the commander: two panels in the manner of Volkov
 * Commander and Norton Commander, a command line, the user screen behind them.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Murm386 port: panels operate on DOS paths, commands go to FCOM. The look, the
 * menus, the keys and the texts are those of Volkov Commander 4.05, Copyright
 * 1991-2000 Vsevolod V. Volkov: see COPYING.VC.
 *
 * Screen: the panels, the command line, the function keys. Behind the panels is
 * the user screen, where commands print; Ctrl+O shows it.
 */
#include "rt.h"
#include "fs.h"
#include "find.h"
#include "lang.h"
#include "run.h"
#include "ide.h"
#include "screen.h"
#include "ui.h"

/* colours (Volkov Commander's) */
#define A_PANEL   0x1B      /* cyan on blue: frame, files */
#define A_HEAD    0x1E      /* yellow on blue: column titles */
#define A_MARK    0x1E      /* yellow on blue: selected files */
#define A_BAR     0x30      /* black on cyan: the cursor bar, the active title */
#define A_BARMARK 0x3E      /* yellow on cyan: a selected file under the bar */
#define A_CMD     0x07      /* the command line */

typedef enum { BRIEF, FULL, INFO } view_t;

typedef struct {
    char path[FSX_PATH];
    char *last[FSX_DRIVES];
    fsx_list_t l;
    int cur, top;
    fsx_sort_t sort;
    view_t view, files;         /* files: the view to go back to from INFO */
    bool shown;
    char filter[40];            /* empty: all files */
    struct { bool known; uint32_t total, unused; char label[12]; } disk;
} panel_t;

#define HIST 16
struct cmdr_state {
    panel_t P[2];
    int act;                    /* the active panel */
    bool panels_on;
    struct { bool hidden, prompt, keybar, mini, clock, menubar, down, esc; } opt;
    ui_line_t cmd;
    char hist[HIST][384];
    int hist_n, hist_pos;
    int W, H;
    uint8_t bar_mods;           /* the keys that the key bar is for */
    int menu, item[5];          /* the last pull-down menu, and the line in each */
    char mask[40], find_mask[64], find_text[64];
    char home[PROGRAM_PATH];    /* where FDC.INI, FDC.MNU and FDC.EXT are */
    bool quit;
    bool leave;                 /* a program starts when FDC has left */
    char lang_drive;
    char *todo;                 /* lines of the user menu that are still to run */
    char at[2][256];            /* back from a program: the names under the cursors */
};
#define S ((struct cmdr_state *)fdc_block[FDC_CMDR])
#define P (S->P)
#define act (S->act)
#define panels_on (S->panels_on)
#define opt (S->opt)
#define cmd (S->cmd)
#define hist (S->hist)
#define hist_n (S->hist_n)
#define hist_pos (S->hist_pos)
#define W (S->W)
#define H (S->H)
FDC_STATE(struct cmdr_state, FDC_CMDR);

/* ---- geometry ---- */
enum { NAME_W = 12 };                       /* name | size 9 | date 8 | time 6 */
static int px(int i) { return i ? W / 2 : 0; }
static int py(void) { return opt.menubar; }
static int pw(void) { return W / 2; }
static int cmd_row(void) { return H - 1 - opt.keybar; }
static int ph(void) { return cmd_row() - py(); }
static int list_rows(void) { return ph() - (opt.mini ? 5 : 3); }
static int columns(const panel_t *p) { return p->view == BRIEF ? 3 : 1; }
static int page(const panel_t *p) { return list_rows() * columns(p); }
static bool on_screen(int i) { return panels_on && P[i].shown; }

static bool is_exec(const char *name) {
    const char *d = last_dot(name);
    return d && (dev_file(name) || !strcasecmp(d,".com") || !strcasecmp(d,".exe") ||
                 !strcasecmp(d,".bat") || !strcasecmp(d,".cmd") || !strcasecmp(d,".elf") ||
                 !strcasecmp(d,".app"));
}

static fsx_entry_t *cur_entry(panel_t *p) { return p->l.n ? &p->l.e[p->cur] : NULL; }
static bool is_up(const fsx_entry_t *e) { return !strcmp(e->name, ".."); }

static int marked(panel_t *p, uint64_t *bytes) {
    int n = 0;
    uint64_t b = 0;
    for (int i = 0; i < p->l.n; i++)
        if (p->l.e[i].mark) n++, b += p->l.e[i].size;
    if (bytes) *bytes = b;
    return n;
}

/* 1,234,567 */
static char *commas(uint64_t v, char out[28]) {
    char t[28];
    int n = 0, o = 0;
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) {
        out[o++] = t[--n];
        if (n && n % 3 == 0) out[o++] = ',';
    }
    out[o] = 0;
    return out;
}

/* ---- drawing ---- */

/* Does the name fit into the columns for eight letters and three? */
static bool fits(const char *name) {
    const char *dot = strchr(name, '.');
    if (strchr(name, ' ')) return false;
    if (!dot) return utf8_len(name) <= 8;
    return dot != name && dot - name == utf8_offset(name, utf8_len(name) - utf8_len(dot)) &&
           utf8_len(name) - utf8_len(dot) <= 8 && utf8_len(dot) <= 4 && !strchr(dot + 1, '.');
}

/* " name    ext": small letters for files, the extension in its column. A long
 * name as it is, and } if that is not all of it. */
static void draw_name(int x, int y, const fsx_entry_t *e, int w, uint8_t a) {
    scr_fill(x, y, w, 1, ' ', a);
    if (is_up(e)) { scr_puts(x, y, "..", a); return; }
    const char *s = e->name, *dot = last_dot(s);
    int n = 0;
    uint32_t c;
    if (!fits(s)) {
        while (n < w && (c = utf8_next(&s)) != 0) scr_put(x + n++, y, c, a);
        if (*s) scr_put(x + w - 1, y, '}', a);
        return;
    }
    char plain[40];
    dos_decode(e->alias, plain);
    const bool small = !(e->attr & AM_DIR) && !strcmp(plain, s);    /* no letters of its own */
    while (n < 8 && s != dot && (c = utf8_next(&s)) != 0) scr_put(x + n++, y, small ? fold(c) : c, a);
    if (e->attr & 6) scr_put(x + 8, y, 0x2591, a);          /* hidden or system */
    if (!dot) return;
    for (n = 9, s = dot + 1; n < NAME_W && (c = utf8_next(&s)) != 0; n++) scr_put(x + n, y, small ? fold(c) : c, a);
}

/* size, date and time: 25 columns; the size alone: 9 */
static void draw_rest(int x, int y, const fsx_entry_t *e, bool size_only, uint8_t a) {
    char s[48];
    if ((e->attr & AM_DIR) && !e->sized) strcpy(s, is_up(e) ? "►UP--DIR◄" : "►SUB-DIR◄");
    else if (e->size < 1000000000u) snprintf(s, sizeof s, "%9lu", (unsigned long)e->size);
    else snprintf(s, sizeof s, "%8luK", (unsigned long)(e->size / 1024));
    scr_puts(x, y, s, a);
    if (!e->date || size_only) return;
    snprintf(s, sizeof s, "%2u.%02u.%02u", e->date & 31, (e->date >> 5) & 15, ((e->date >> 9) + 1980) % 100);
    scr_puts(x + 10, y, s, a);
    snprintf(s, sizeof s, "%3u:%02u", (e->time >> 11) % 24, (e->time >> 5) & 63);
    scr_puts(x + 19, y, s, a);
}

static void title(int i, const char *t) {
    const int w = pw(), most = w - 6;
    int n = utf8_len(t);
    if (n > most) t += utf8_offset(t, n - most), n = most;
    const int x = px(i) + (w - n) / 2;
    const uint8_t a = i == act && P[i].view != INFO ? A_BAR : A_PANEL;
    scr_put(x - 1, py(), ' ', a);
    scr_puts(x, py(), t, a);
    scr_put(x + n, py(), ' ', a);
}

static void centre(int i, int row, const char *s) {
    const int n = utf8_len(s), w = pw() - 2;
    scr_putsn(px(i) + 1 + (n < w ? (w - n) / 2 : 0), py() + row, s, w, A_PANEL, false);
}

static void line_across(int i, int row) {
    const int x = px(i), w = pw(), y = py() + row;
    scr_put(x, y, 0x255F, A_PANEL);
    scr_fill(x + 1, y, w - 2, 1, 0x2500, A_PANEL);
    scr_put(x + w - 1, y, 0x2562, A_PANEL);
}

static void draw_info(int i) {
    panel_t *p = &P[i], *o = &P[i ^ 1];     /* about the other one */
    const int d = fsx_drive(o->path);
    char n[28], s[FSX_PATH + 64];
    if (!p->disk.known) {
        p->disk.known = true;
        p->disk.label[0] = 0;
        if (!fsx_space(d, &p->disk.total, &p->disk.unused)) p->disk.total = p->disk.unused = 0;
        fsx_label(d, p->disk.label);
    }
    title(i, "Info");
    centre(i, 1, "Frank DEV Commander");
    centre(i, 2, "in the firmware of murm386");
    line_across(i, 3);
    regs_t r = {0};
    fdc_int(0x12, &r);
    snprintf(s, sizeof s, "%s bytes memory", commas((uint64_t)r.ax * 1024, n));
    centre(i, 4, s);
    r = (regs_t){.ax = 0x4800, .bx = 0xffff};
    fdc_int(0x21, &r);
    snprintf(s, sizeof s, "%s bytes free", commas((uint64_t)r.bx * 16, n));
    centre(i, 5, s);
    line_across(i, 6);
    if (p->disk.total) {
        snprintf(s, sizeof s, "%s K total on drive %c:", commas(p->disk.total, n), 'A' + d);
        centre(i, 7, s);
        snprintf(s, sizeof s, "%s K free on drive %c:", commas(p->disk.unused, n), 'A' + d);
        centre(i, 8, s);
    }
    uint64_t bytes = 0;
    int files = 0, dirs = 0;
    for (int k = 0; k < o->l.n; k++) {
        const fsx_entry_t *e = &o->l.e[k];
        if (is_up(e)) continue;
        if (e->attr & AM_DIR) dirs++;
        else files++, bytes += e->size;
    }
    snprintf(s, sizeof s, "%d file%s and %d director%s use", files, files == 1 ? "" : "s", dirs, dirs == 1 ? "y" : "ies");
    centre(i, 9, s);
    snprintf(s, sizeof s, "%s bytes in", commas(bytes, n));
    centre(i, 10, s);
    const int len = utf8_len(o->path), most = pw() - 4;
    centre(i, 11, len > most ? o->path + utf8_offset(o->path, len - most) : o->path);
    line_across(i, 12);
    char label[40];
    dos_decode(p->disk.label, label);
    if (*label) snprintf(s, sizeof s, "Volume label: %s", label);
    else strcpy(s, "The volume has no label");
    centre(i, 13, s);
}

static void draw_panel(int i) {
    panel_t *p = &P[i];
    const int x = px(i), y0 = py(), w = pw(), h = ph();
    scr_fill(x + 1, y0 + 1, w - 2, h - 2, ' ', A_PANEL);
    ui_frame(x, y0, w, h, A_PANEL, true, NULL);
    if (p->view == INFO) { draw_info(i); return; }
    static const int lines_brief[] = {13, 26}, lines_full[] = {13, 23, 32};
    const int *lines = p->view == BRIEF ? lines_brief : lines_full, nl = p->view == BRIEF ? 2 : 3;
    const int rows = list_rows(), below = y0 + 2 + rows;
    if (opt.mini) line_across(i, 2 + rows);
    for (int k = 0; k < nl; k++) {
        scr_put(x + lines[k], y0, 0x2564, A_PANEL);
        scr_fill(x + lines[k], y0 + 1, 1, rows + 1, 0x2502, A_PANEL);
        scr_put(x + lines[k], below, opt.mini ? 0x2534 : 0x2567, A_PANEL);
    }
    if (p->view == BRIEF) for (int k = 0; k < 3; k++) scr_puts(x + 5 + 13 * k, y0 + 1, "Name", A_HEAD);
    else {
        scr_puts(x + 5, y0 + 1, "Name", A_HEAD);
        scr_puts(x + 17, y0 + 1, "Size", A_HEAD);
        scr_puts(x + 26, y0 + 1, "Date", A_HEAD);
        scr_puts(x + 34, y0 + 1, "Time", A_HEAD);
    }
    if (*p->filter) {
        char t[FSX_PATH + 48];
        snprintf(t, sizeof t, "%s%s%s", p->path, fsx_is_root(p->path) ? "" : "\\", p->filter);
        title(i, t);
    } else title(i, p->path);
    for (int r = 0, n = page(p); r < n; r++) {
        const int k = p->top + r;
        if (k >= p->l.n) break;
        const fsx_entry_t *e = &p->l.e[k];
        const bool bar = i == act && k == p->cur;
        const uint8_t a = bar ? (e->mark ? A_BARMARK : A_BAR) : e->mark ? A_MARK : A_PANEL;
        const int cx = x + 1 + 13 * (r / rows), cy = y0 + 2 + r % rows;
        if (p->view == FULL) {
            scr_fill(cx, cy, w - 2, 1, ' ', a);
            for (int c = 0; c < nl; c++) scr_put(x + lines[c], cy, 0x2502, a);
            draw_rest(cx + 13, cy, e, false, a);
        }
        draw_name(cx, cy, e, NAME_W, a);
    }
    if (!opt.mini) return;
    const int iy = below + 1;
    uint64_t bytes;
    const int nm = marked(p, &bytes);
    if (nm) {
        char s[96], n[28];
        snprintf(s, sizeof s, "%s bytes in %d selected file%s", commas(bytes, n), nm, nm == 1 ? "" : "s");
        const int sl = utf8_len(s);
        scr_putsn(x + 1 + (w - 2 - sl > 0 ? (w - 2 - sl) / 2 : 0), iy, s, w - 2, A_MARK, false);
    } else if (cur_entry(p)) {
        /* A long name takes the place of the time, the date and the size */
        const fsx_entry_t *e = cur_entry(p);
        const int len = fits(e->name) || is_up(e) ? NAME_W : e->width, all = w - 2;
        const int room = len <= NAME_W ? NAME_W : len <= all - 10 ? all - 10 : all;
        if (room < all) {
            draw_rest(x + 2 + room, iy, e, room > NAME_W, A_PANEL);
        }
        draw_name(x + 1, iy, e, room, A_PANEL);
    }
}

static void draw_cmdline(void) {
    char pr[FSX_PATH + 8];
    if (opt.prompt) snprintf(pr, sizeof pr, "%s>", P[act].path);
    else snprintf(pr, sizeof pr, "%c>", P[act].path[0]);
    int pl = utf8_len(pr);
    const char *ps = pr;
    if (pl > W / 2) ps = pr + utf8_offset(pr, pl - W / 2), pl = W / 2;
    scr_fill(0, cmd_row(), W, 1, ' ', A_CMD);
    scr_puts(0, cmd_row(), ps, A_CMD);
    ui_line_draw(&cmd, pl, cmd_row(), W - pl, A_CMD, true);
}

static void draw_keybar(void) {
    static const char *const keys[4][10] = {
        {"Help", "Menu", "View", "Edit", "Copy", "RenMov", "Mkdir", "Delete", "PullDn", "Quit"},
        {NULL, "Main", "View..", "Edit..", "Copy", "RenMov", "Mkdir", "Delete", "SavSet", "PullDn"},
        {"Left", "Right", NULL, NULL, "Copy", "RenMov", NULL, "Delete", NULL, NULL},
        {"Left", "Right", "Text", NULL, "Memory", "DirSiz", "Find", "Histry", "EGA Ln", "Tree"}};
    const uint8_t m = S->bar_mods;
    if (opt.keybar) ui_keybar(H - 1, keys[m & KMOD_ALT ? 3 : m & KMOD_CTRL ? 2 : m & KMOD_SHIFT ? 1 : 0]);
}

static void draw_clock(void) {
    if (!opt.clock || !panels_on) return;
    regs_t r = {.ax = 0x2c00};
    fdc_int(0x21,&r);
    char s[8];
    snprintf(s,sizeof s,"%2u:%02u",hi(r.cx),lo(r.cx));
    scr_puts(W - 5,0,s,A_BAR);
}

static const char *const menu_names[5] = {"Left", "Files", "Commands", "Options", "Right"};
static const uint8_t menu_at[5] = {4, 12, 21, 33, 44};

static void draw_menubar(int open) {
    scr_fill(0, 0, W, 1, ' ', A_BAR);
    for (int m = 0; m < 5; m++) {
        const int n = (int)strlen(menu_names[m]);
        if (m == open) scr_fill(menu_at[m] - 1, 0, n + 2, 1, ' ', 0x0F);
        scr_puts(menu_at[m], 0, menu_names[m], m == open ? 0x0F : A_BAR);
    }
}

static void draw_all(void) {
    W = vid_cols(), H = vid_rows();
    if (!on_screen(0) || !on_screen(1)) screen_user(false);
    for (int i = 0; i < 2; i++) if (on_screen(i)) draw_panel(i);
    if (opt.menubar) draw_menubar(-1);
    draw_clock();
    draw_cmdline();
    draw_keybar();
}

/* ---- panel contents ---- */

static void fix_cursor(panel_t *p) {
    if (p->cur >= p->l.n) p->cur = p->l.n - 1;
    if (p->cur < 0) p->cur = 0;
    const int n = page(p);
    if (p->cur < p->top) p->top = p->cur;
    if (p->cur >= p->top + n) p->top = p->cur - n + 1;
    if (p->top > p->l.n - n) p->top = p->l.n - n;
    if (p->top < 0) p->top = 0;
}

/* Left and Right in three columns as VC has them: in the first and the last
 * one the cursor stays where it is and the files move, by a column. */
static void column(panel_t *p, bool right) {
    const int rows = list_rows(), last = p->l.n - 1, n = page(p);
    const int from_top = p->cur - p->top;
    if (right) {
        p->cur = p->cur + rows < last ? p->cur + rows : last;
        if (from_top < n - rows) return;
        p->top = p->top + rows < last ? p->top + rows : last;
        if (last - p->top + 1 < n && p->top) p->cur = p->top = last;    /* less than a screen: End */
        return;
    }
    p->cur = p->cur > rows ? p->cur - rows : 0;
    if (from_top >= rows) return;
    p->top -= rows;
    if (p->top < 0) p->cur = p->top = 0;                                /* Home */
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
    fsx_list_t old = p->l;                  /* what was selected, for Ctrl+M */
    memset(&p->l, 0, sizeof p->l);
    FRESULT r = fsx_list_read(&p->l, p->path, opt.hidden);
    if (r != FR_OK && (r == 3 || r == 15 || r == 21)) {
        p->path[3] = 0;
        r = fsx_list_read(&p->l,p->path,opt.hidden);
    }
    if (r) ui_msg(&UI_ERROR, p->path, fsx_error(r), "OK");
    if (*p->filter) {
        int n = 0;
        for (int i = 0; i < p->l.n; i++)
            if ((p->l.e[i].attr & AM_DIR) || wild(p->filter, p->l.e[i].name)) p->l.e[n++] = p->l.e[i];
        p->l.n = n;
    }
    for (int i = 0; i < old.n; i++)
        for (int j = 0; (old.e[i].mark || old.e[i].was) && j < p->l.n; j++)
            if (!strcasecmp(old.e[i].name, p->l.e[j].name)) { p->l.e[j].was = 1; break; }
    fsx_list_free(&old);
    fsx_list_sort(&p->l, p->sort);
    P[0].disk.known = P[1].disk.known = false;
    if (k[0]) find_name(p, k);
    fix_cursor(p);
}

static void reread_both(void) {
    reread(&P[0], NULL);
    reread(&P[1], NULL);
}

static void go_to(panel_t *p, const char *path, const char *name) {
    strcpy(p->path, path);
    p->cur = p->top = 0;
    fsx_list_free(&p->l);
    reread(p, name);
}

static void enter_dir(panel_t *p, const char *name) {
    char np[FSX_PATH], back[FSX_PATH] = "";
    if (!strcmp(name, "..")) strncpy(back, fsx_name(p->path), sizeof back - 1);
    if (!fsx_join(p->path, name, np)) {
        ui_msg(&UI_ERROR, "Directory",fsx_error(FR_INVALID_NAME),"OK");
        return;
    }
    if (!fsx_is_dir(np)) return;
    go_to(p, np, back[0] ? back : "..");
}

/* a file or a directory by its path */
static void show_path(panel_t *p, char *path) {
    char dir[FSX_PATH];
    strcpy(dir, path);
    if (!fsx_is_root(dir)) fsx_parent(dir);
    go_to(p, dir, fsx_name(path));
}

/* ---- what is shown ---- */

static void fix_active(void) {
    if ((!P[act].shown || P[act].view == INFO) && P[act ^ 1].shown && P[act ^ 1].view != INFO) act ^= 1;
}

static void set_view(int i, view_t v) {
    panel_t *p = &P[i];
    if (v == INFO && p->view != INFO) {
        panel_t *o = &P[i ^ 1];             /* there has to be one with files */
        o->shown = true;
        if (o->view == INFO) o->view = o->files;
    }
    if (v != INFO) p->files = v;
    p->view = v;
    p->shown = panels_on = true;
    fix_active();
    fix_cursor(p);
}

static void toggle_panel(int i) {
    if (!panels_on) P[i].shown = panels_on = true, P[i ^ 1].shown = false;
    else P[i].shown = !P[i].shown;
    if (P[i].shown && !P[i ^ 1].shown && P[i].view == INFO) P[i].view = P[i].files;
    if (!P[0].shown && !P[1].shown) panels_on = false, P[i].shown = true;
    if (P[i ^ 1].shown && !P[i].shown && P[i ^ 1].view == INFO) P[i ^ 1].view = P[i ^ 1].files;
    fix_active();
}

static void swap_panels(void) {
    panel_t *t = malloc(sizeof *t);
    if (!t) return;
    *t = P[0], P[0] = P[1], P[1] = *t;
    free(t);
    act ^= 1;
    fix_active();
}

/* ---- drives ---- */

static void drive_menu(int i) {
    panel_t *p = &P[i];
    const int cur = fsx_drive(p->path);
    char cwd[FSX_PATH], ask[32];
    int drives[FSX_DRIVES], n = 0, sel = 0;
    for (int j=0; j<FSX_DRIVES; j++) {
        if (!fs_cwd(j,cwd)) continue;
        if (j == cur) sel = n;
        drives[n++] = j;
    }
    if (!n) return;
    /* the letters are as far apart as there is place for */
    const int step = n > 14 ? 1 : n > 9 ? 2 : n > 7 ? 3 : 4;
    const int row_w = step*(n-1)+1, w = row_w+8 > 28 ? row_w+8 : 28;
    snprintf(ask,sizeof ask,"Choose %s drive:",i ? "right" : "left");
    ui_win_t win;
    ui_win_open(&win,px(i)+(pw()-w)/2,5,w,5,UI_DIALOG.frame,"Drive letter",true);
    scr_puts(win.x+(w-(int)strlen(ask))/2,win.y+1,ask,UI_DIALOG.text);
    vid_cursor(0,0,false);
    const int x = win.x+(w-row_w)/2, y = win.y+3;
    bool ok = false;
    for (;;) {
        scr_fill(win.x+2,y,w-4,1,' ',UI_DIALOG.text);
        for (int j=0; j<n; j++) {
            if (j == sel && step > 2) scr_fill(x+j*step-1,y,3,1,' ',UI_DIALOG.sel);
            scr_put(x+j*step,y,(uint32_t)('A'+drives[j]),j == sel ? UI_DIALOG.sel : UI_DIALOG.text);
        }
        kbd_key_t k;
        sys_key(&k,-1);
        if (k.code == KEY_LEFT || k.code == KEY_UP) sel = (sel+n-1)%n;
        else if (k.code == KEY_RIGHT || k.code == KEY_DOWN || k.code == KEY_TAB || k.code == ' ') sel = (sel+1)%n;
        else if (k.code == KEY_HOME) sel = 0;
        else if (k.code == KEY_END) sel = n-1;
        else if (k.code == KEY_ENTER) { ok = true; break; }
        else if (k.code == KEY_ESC || k.code == KEY_F10 || k.code == KEY_RCLICK) break;
        else if (k.code == KEY_CLICK && k.y == y) {
            for (int j=0; j<n; j++) if (k.x >= x+j*step-(step > 2) && k.x <= x+j*step+(step > 2)) sel = j, ok = true;
            if (ok) break;
        } else if (KEY_IS_CHAR(k.code)) {
            for (int j=0; j<n; j++) if (fold(k.code) == (uint32_t)('a'+drives[j])) sel = j, ok = true;
            if (ok) break;
        }
    }
    ui_win_close(&win);
    if (!ok) return;
    const int drive = drives[sel];
    if (!p->last[cur]) p->last[cur] = malloc(FSX_PATH);
    if (p->last[cur]) strcpy(p->last[cur],p->path);
    if (drive != cur) {
        if (p->last[drive] && fsx_is_dir(p->last[drive])) strcpy(p->path,p->last[drive]);
        else if (!fs_cwd(drive,p->path)) return;
        p->cur = p->top = 0;
        fsx_list_free(&p->l);
    }
    if (p->view == INFO) p->view = p->files;
    p->shown = panels_on = true;
    reread(p,drive != cur ? "" : NULL);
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
    snprintf(m, sizeof m, "The following file exists\n%s\nDo you wish to write over the old file?", dst);
    const int a = ui_msg(&UI_ERROR, "Error", m, "Overwrite|All|Skip|Cancel");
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

/* one: only the file under the cursor, whatever is marked */
static void copy_move(bool move, bool one) {
    panel_t *p = &P[act], *o = &P[act ^ 1];
    const int n = one ? cur_entry(p) && !is_up(cur_entry(p)) : target_count(p);
    const int first = one ? p->cur : first_target(p);
    if (!n) return;
    char dest[FSX_PATH + 4] = "", q[FSX_PATH + 64], dpath[FSX_PATH];
    if (on_screen(act ^ 1) && o->view != INFO) strcpy(dest, o->path);
    if (n == 1) snprintf(q, sizeof q, "%s \"%s\" to", move ? "Rename or move" : "Copy", p->l.e[first].name);
    else snprintf(q, sizeof q, "%s %d files to", move ? "Rename or move" : "Copy", n);
    for (;;) {
        const int a = ui_ask(move ? "Rename" : "Copy", q, dest, sizeof dest, move ? "Rename/Move|F10-Tree|Cancel" : "Copy|F10-Tree|Cancel");
        if (a < 0) return;
        if (!a) break;
        if (!fsx_join(p->path, dest, dpath)) strcpy(dpath, p->path);
        if (find_tree(dpath)) strcpy(dest, dpath);
    }
    if (!dest[0]) return;
    if (!fsx_join(p->path, dest, dpath)) { error_box("Cannot use", dest, FR_INVALID_NAME); return; }
    char own[FSX_PATH];                     /* a directory gets other small and capital letters */
    const bool letters = move && n == 1 && fsx_join(p->path, p->l.e[first].name, own) && !strcasecmp(own, dpath);
    const bool into_dir = !letters && fsx_is_dir(dpath);
    if (!into_dir && n > 1) {
        error_box("Not a directory:", dpath, FR_NO_PATH);
        return;
    }
    op_ctx_t c = {.title = move ? "Move" : "Copy"};
    fsx_op_t op = {.progress = op_progress, .exists = op_exists, .ctx = &c};
    ui_progress_open(&c.pg, c.title);
    char last[FSX_PATH] = "";
    for (int i = first; i < p->l.n; i++) {
        if (i != first && (one || !p->l.e[i].mark)) continue;
        fsx_entry_t *e = &p->l.e[i];
        char src[FSX_PATH], dst[FSX_PATH];
        if (!fsx_join(p->path,e->name,src) || (into_dir && !fsx_join(dpath,e->name,dst))) {
            ui_progress_close(&c.pg);
            error_box("Cannot use",e->name,FR_INVALID_NAME);
            goto done;
        }
        if (!into_dir) strcpy(dst,dpath);
        if (letters ? !strcmp(src,dst) : !strcasecmp(src,dst)) continue;
        const FRESULT r = move ? fsx_move(&op, src, dst) : fsx_copy(&op, src, dst);
        if (r != FR_OK) {
            ui_progress_close(&c.pg);
            if (!op.cancelled) error_box(move ? "Cannot move" : "Cannot copy", src, r);
            goto done;
        }
        e->mark = 0, e->was = 1;
        strcpy(last, fsx_name(dst));
    }
    ui_progress_close(&c.pg);
done:
    reread(p, move && !into_dir && last[0] ? last : NULL);
    reread(o, NULL);
}

/* Is there anything in the directory? */
static bool has_files(const char *path) {
    fsx_list_t l = {0};
    bool any = false;
    if (fsx_list_read(&l, path, true) == FR_OK)
        for (int i = 0; i < l.n; i++) if (!is_up(&l.e[i])) any = true;
    fsx_list_free(&l);
    return any;
}

static void delete_files(bool one) {
    panel_t *p = &P[act];
    const int n = one ? cur_entry(p) && !is_up(cur_entry(p)) : target_count(p);
    const int first = one ? p->cur : first_target(p);
    if (!n) return;
    char q[FSX_PATH + 96];
    if (n == 1) snprintf(q, sizeof q, "Do you wish to delete\n%s", p->l.e[first].name);
    else snprintf(q, sizeof q, "Do you wish to delete\n%d files", n);
    if (ui_msg(&UI_DIALOG, "Delete", q, "Delete|Cancel") != 0) return;
    op_ctx_t c = {.title = "Delete"};
    fsx_op_t op = {.progress = op_progress, .ctx = &c};
    bool all = false;
    const int keep = p->cur;
    for (int i = first; i < p->l.n; i++) {
        const fsx_entry_t *e = &p->l.e[i];
        if (i != first && (one || !e->mark)) continue;
        char path[FSX_PATH];
        FRESULT r = FR_INVALID_NAME;
        if (fsx_join(p->path, e->name, path)) {
            if (!all && ((e->attr & AM_DIR) ? has_files(path) : (e->attr & 1) != 0)) {
                snprintf(q, sizeof q, "%s\n%s\nDo you wish to delete it?",
                         (e->attr & AM_DIR) ? "The following subdirectory is not empty" : "The following file is marked Read only",
                         path);
                const int a = ui_msg(&UI_ERROR, "Delete", q, "Delete|All|Skip|Cancel");
                if (a == 2) continue;
                if (a < 0 || a == 3) break;
                all = a == 1;
            }
            if (!(e->attr & AM_DIR) && (e->attr & 1)) fsx_attr(path, e->attr & ~1);
            ui_progress_open(&c.pg, "Delete");
            r = fsx_delete(&op, path);
            ui_progress_close(&c.pg);
        }
        if (r != FR_OK) {
            if (!op.cancelled) error_box("Cannot delete", e->name, r);
            break;
        }
    }
    reread(p, "");
    p->cur = keep;
    fix_cursor(p);
    reread(&P[act ^ 1], NULL);
}

static void make_dir(void) {
    panel_t *p = &P[act];
    char name[FSX_PATH] = "";
    if (!ui_input("Make directory", "Create the directory", name, sizeof name) || !name[0]) return;
    char path[FSX_PATH];
    if (!fsx_join(p->path, name, path)) { error_box("Cannot create", name, FR_INVALID_NAME); return; }
    const FRESULT r = fsx_mkdir(path);
    if (r != FR_OK) error_box("Cannot create", path, r);
    reread(p, fsx_name(path));
    reread(&P[act ^ 1], NULL);
}

static void attributes(void) {
    static const struct { const char *name; uint8_t bit; } row[] = {{"Read only", 1}, {"Archive", 32}, {"Hidden", 2}, {"System", 4}};
    panel_t *p = &P[act];
    const int n = target_count(p), first = first_target(p);
    if (!n) return;
    int state[4], sel = 0;                  /* 2: as it is in each file */
    for (int j = 0; j < 4; j++) state[j] = n > 1 ? 2 : (p->l.e[first].attr & row[j].bit) != 0;
    char s[64];
    if (n == 1) snprintf(s, sizeof s, "Change file attributes for %s", p->l.e[first].name);
    else snprintf(s, sizeof s, "Change file attributes for %d files", n);
    ui_win_t win;
    ui_win_center(&win, utf8_len(s) + 6 > 34 ? utf8_len(s) + 6 : 34, 9, UI_DIALOG.frame, "Attributes", true);
    scr_puts(win.x + 3, win.y + 1, s, UI_DIALOG.text);
    scr_puts(win.x + (win.w - 27) / 2, win.y + 7, "Space: change   Enter: set", UI_DIALOG.text);
    const int x = win.x + (win.w - 15) / 2;
    bool ok = false;
    for (;;) {
        for (int j = 0; j < 4; j++) {
            snprintf(s, sizeof s, " [%c] %-10s", state[j] == 2 ? '?' : state[j] ? 'x' : ' ', row[j].name);
            scr_puts(x, win.y + 2 + j + 0, s, j == sel ? UI_DIALOG.sel : UI_DIALOG.text);
        }
        vid_cursor(x + 2, win.y + 2 + sel, true);
        kbd_key_t k;
        sys_key(&k, -1);
        if (k.code == KEY_UP) sel = (sel + 3) % 4;
        else if (k.code == KEY_DOWN || k.code == KEY_TAB) sel = (sel + 1) % 4;
        else if (k.code == ' ' || (k.code == KEY_CLICK && k.y >= win.y + 2 && k.y < win.y + 6)) {
            if (k.code == KEY_CLICK) sel = k.y - win.y - 2;
            state[sel] = (state[sel] + 1) % (n > 1 ? 3 : 2);
        } else if (k.code == KEY_ENTER) { ok = true; break; }
        else if (k.code == KEY_ESC || k.code == KEY_F10 || k.code == KEY_RCLICK) break;
    }
    vid_cursor(0, 0, false);
    ui_win_close(&win);
    if (!ok) return;
    for (int i = first; i < p->l.n; i++) {
        fsx_entry_t *e = &p->l.e[i];
        if (i != first && !e->mark) continue;
        char path[FSX_PATH];
        int a = e->attr & 0x27;
        for (int j = 0; j < 4; j++) if (state[j] != 2) a = state[j] ? a | row[j].bit : a & ~row[j].bit;
        const int r = fsx_join(p->path, e->name, path) ? fsx_attr(path, a) : FR_INVALID_NAME;
        if (r) { error_box("Cannot change the attributes", e->name, r); break; }
        e->mark = 0;
    }
    reread_both();
}

static void view_current(bool text) {
    panel_t *p = &P[act];
    fsx_entry_t *e = cur_entry(p);
    if (!e || (e->attr & AM_DIR)) return;
    char path[FSX_PATH];
    if (!fsx_join(p->path,e->name,path)) error_box("Cannot open", e->name, FR_INVALID_NAME);
    else if (text) cmdr_view(path);
    else dev_view(path);
    W=vid_cols(); H=vid_rows();
}

static void edit(const char *path) {
    ide_edit(path && *path ? path : NULL,P[act].path);
    W=vid_cols(); H=vid_rows();
    reread_both();
}

static void edit_current(void) {
    fsx_entry_t *e = cur_entry(&P[act]);
    char path[FSX_PATH] = "";
    if (e && !(e->attr & AM_DIR) && !fsx_join(P[act].path,e->name,path)) error_box("Cannot edit",e->name,FR_INVALID_NAME);
    else edit(path);
}

/* Shift+F3 and Shift+F4 ask for the name */
static void ask_file(bool view) {
    fsx_entry_t *e = cur_entry(&P[act]);
    char name[FSX_PATH] = "", path[FSX_PATH];
    if (e && !(e->attr & AM_DIR)) strcpy(name, e->name);
    if (!ui_input(view ? "View" : "Edit", view ? "View the file" : "Edit the file", name, sizeof name) || !*name) return;
    if (!fsx_join(P[act].path, name, path)) error_box("Cannot open", name, FR_INVALID_NAME);
    else if (view) dev_view(path);
    else edit(path);
}

static void help(void) {
    ui_msg(&UI_MENU, "Help",
           "Tab, Ctrl-I the other panel  Ins         select                  \n"
           "Enter       open, run, view  Gray + - *  select, unselect, invert\n"
           "Ctrl-PgUp   one up           Ctrl-M      select them again       \n"
           "Ctrl-\\      to the root      Ctrl-Enter  name to the command line\n"
           "Alt-letters search a name    Ctrl-E, X   commands typed before   \n"
           "Ctrl-O, Esc both panels      Alt-F8      history of commands     \n"
           "Ctrl-F1, F2 left, right one  Ctrl-[, ]   left, right path        \n"
           "Ctrl-L      information      Ctrl-Y      clear the command line  \n"
           "Ctrl-U      swap the panels  Alt-F1, F2  left, right drive       \n"
           "Ctrl-R      read again       Alt-F3      view as text, not media \n"
           "Ctrl-F      filter           Alt-F6      sizes of directories    \n"
           "Ctrl-H      hidden files     Alt-F7      find a file             \n"
           "Ctrl-A      attributes       Alt-F9      25 or 50 lines          \n"
           "Ctrl-C      compare          Alt-F10     tree of directories     \n"
           "Ctrl-B      key bar          Shift-F9    save the setup          \n"
           "F9, Alt     menu             Shift-F10   the last menu           \n"
           "F2          user menu        Shift-F2    the main one, FDC.MNU   \n"
           "In the editor: F2 save, F9 make, Ctrl-F9 run, Alt-X back\n"
           "Commands of FDC: run, lang, edit, view, play",
           "OK");
}

static void select_mask(bool on) {
    if (!*S->mask) strcpy(S->mask, "*.*");
    if (!ui_input(on ? "Select" : "Unselect", on ? "Select the files" : "Unselect the files", S->mask, sizeof S->mask)) return;
    panel_t *p = &P[act];
    for (int i = 0; i < p->l.n; i++)
        if (!(p->l.e[i].attr & AM_DIR) && wild(S->mask, p->l.e[i].name)) p->l.e[i].mark = on;
}

static void invert(void) {
    panel_t *p = &P[act];
    for (int i = 0; i < p->l.n; i++) if (!(p->l.e[i].attr & AM_DIR)) p->l.e[i].mark ^= 1;
}

/* Select in each panel what the other has not, or has an older one of */
static void compare(void) {
    int n = 0;
    if (P[act ^ 1].view == INFO || !P[act ^ 1].shown) return;
    for (int i = 0; i < 2; i++) {
        panel_t *p = &P[i], *o = &P[i ^ 1];
        for (int k = 0; k < p->l.n; k++) {
            fsx_entry_t *e = &p->l.e[k];
            if (e->attr & AM_DIR) { e->mark = 0; continue; }
            e->mark = 1;
            for (int j = 0; j < o->l.n; j++) {
                const fsx_entry_t *f = &o->l.e[j];
                if ((f->attr & AM_DIR) || strcasecmp(e->name, f->name)) continue;
                e->mark = ((uint32_t)e->date << 16 | e->time) > ((uint32_t)f->date << 16 | f->time);
                break;
            }
            n += e->mark;
        }
    }
    if (!n) ui_msg(&UI_DIALOG, "Compare directories", "The two directories appear to be identical.", "OK");
}

static void filter(void) {
    panel_t *p = &P[act];
    char f[40];
    strcpy(f, *p->filter ? p->filter : "*.*");
    if (!ui_input("Filter", "Show the files (*.*: all of them)", f, sizeof f)) return;
    strcpy(p->filter, strcmp(f, "*.*") && strcmp(f, "*") ? f : "");
    reread(p, NULL);
}

static void memory(void) {
    char a[28], b[28], c[28], m[200];
    regs_t r = {0};
    fdc_int(0x12, &r);
    const uint32_t all = (uint32_t)r.ax * 1024;
    r = (regs_t){.ax = 0x4800, .bx = 0xffff};
    fdc_int(0x21, &r);
    snprintf(m, sizeof m,
             "Conventional memory     %10s bytes\n"
             "Largest free block      %10s bytes\n"
             "XMS for a program       %10s bytes",
             commas(all, a), commas((uint64_t)r.bx * 16, b), commas(fdc_memory_without(), c));
    ui_msg(&UI_DIALOG, "Memory information", m, "OK");
}

static void dir_sizes(void) {
    panel_t *p = &P[act];
    for (int i = 0; i < p->l.n; i++) {
        fsx_entry_t *e = &p->l.e[i];
        char path[FSX_PATH];
        uint64_t bytes;
        if (!(e->attr & AM_DIR) || is_up(e) || !fsx_join(p->path, e->name, path)) continue;
        if (!find_size(path, &bytes)) break;
        e->size = bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
        e->sized = 1;
    }
    if (p->sort == FSX_BY_SIZE) fsx_list_sort(&p->l, p->sort);
}

static void tree(void) {
    char path[FSX_PATH];
    strcpy(path, P[act].path);
    if (find_tree(path)) go_to(&P[act], path, "..");
}

static void find_file(void) {
    char path[FSX_PATH];
    strcpy(path, P[act].path);
    if (!*S->find_mask) strcpy(S->find_mask, "*.*");
    if (find_files(path, S->find_mask, sizeof S->find_mask, S->find_text, sizeof S->find_text, dev_view)) show_path(&P[act], path);
}

static void run_command(const char *line) {
    panel_t *p = &P[act];
    while (*line == ' ') line++;
    if (!*line) return;
    char native[123];
    if (!dos_encode(line,native,sizeof native)) {
        ui_msg(&UI_ERROR,"Command","Use at most 122 DOS characters (CP866).","OK");
        return;
    }
    if (!fs_chdir(p->path)) { error_box("Cannot change directory",p->path,3); return; }
    screen_user(true);
    char cwd[FSX_PATH];
    if (!dos_encode(p->path,cwd,sizeof cwd)) fs_native(p->path,cwd,sizeof cwd);
    fdc_printf("%s>%s\n",cwd,native);
    screen_capture();
    const int is = dev_dispatch(native,p->path);
    if (is == LEAVES || (is == NOT_MINE && fdc_leave_shell(native))) {
        S->leave = true;
        return;
    }
    W = vid_cols();
    H = vid_rows();
    draw_all();
    char next[FSX_PATH];
    if (fs_cwd(-1,next) && strcasecmp(next,p->path)) {
        strcpy(p->path,next);
        p->cur = p->top = 0;
    }
    reread_both();
}

/* typed, or from the history */
static void typed_command(const char *line) {
    if (!hist_n || strcmp(hist[(hist_n-1)%HIST],line)) {
        snprintf(hist[hist_n%HIST],sizeof hist[0],"%s",line);
        ++hist_n;
    }
    hist_pos = hist_n;
    run_command(line);
}

static void hist_line(void *ctx, int i, char *out, int cap) {
    snprintf(out,(size_t)cap,"%s",hist[(*(const int *)ctx+i)%HIST]);
}

static void history(void) {
    int from = hist_n > HIST ? hist_n-HIST : 0;
    const int n = hist_n-from;
    if (!n) return;
    kbd_key_t k;
    char line[sizeof hist[0]];
    int s = n-1;
    do s = ui_list("History",hist_line,&from,n,s,50,false,&k);
    while (s >= 0 && k.code != KEY_ENTER);
    if (s < 0) return;
    strcpy(line,hist[(from+s)%HIST]);
    if (k.mods & KMOD_CTRL) ui_line_set(&cmd,line);
    else typed_command(line);
}

/* ---- the user menu, and programs for extensions ---- */

/* A text file of up to 32 KB as UTF-8 with \n only, or NULL */
static char *load_text(const char *path) {
    const int f = fdc_open(path);
    if (f < 0) return NULL;
    char *raw = malloc(32769), *text = NULL;
    const int n = raw ? fdc_read(f,raw,32768) : -1;
    fdc_close(f);
    if (n >= 0) {
        int o = 0;
        for (int i=0; i<n && raw[i] != 26; i++) if (raw[i] && raw[i] != '\r') raw[o++] = raw[i];
        raw[o] = 0;
        if (utf8_valid((uint8_t *)raw,(uint32_t)o)) return raw;
        text = malloc((size_t)o*3+1);
        if (text) {
            char *t = text;
            for (int i=0; i<o; i++) t += utf8_put(cp866_to_uni((uint8_t)raw[i]),t);
            *t = 0;
        }
    }
    free(raw);
    return text;
}

/* !.! the file under the cursor, ! without its extension, !: its drive,
 * !\\ its directory, !! a !. By short names: the commands are for programs. */
static void substitute(const char *in, char *out, int cap) {
    panel_t *p = &P[act];
    char name[40] = "", native[PROGRAM_PATH], dir[FSX_PATH];
    if (cur_entry(p)) dos_decode(cur_entry(p)->alias,name);
    const char *const dot = last_dot(name);
    if (fs_native(p->path,native,sizeof native)) dos_decode(native,dir);
    else strcpy(dir,p->path);
    int o = 0;
    while (*in && o < cap-1) {
        const char *put = in;
        int n = 1, used = 1;
        if (*in == '!') {
            if (!strncmp(in,"!.!",3)) put = name, n = (int)strlen(name), used = 3;
            else if (in[1] == '!') used = 2;
            else if (in[1] == ':') put = dir, n = 2, used = 2;
            else if (in[1] == '\\') put = dir+2, n = (int)strlen(put), used = 2;
            else put = name, n = (int)(dot && dot != name ? (size_t)(dot-name) : strlen(name));
        }
        if (n > cap-1-o) n = cap-1-o;
        memcpy(out+o,put,(size_t)n);
        o += n;
        in += used;
        if (used == 2 && put == dir+2 && !fsx_is_root(dir) && o < cap-1) out[o++] = '\\';
    }
    out[o] = 0;
}

typedef struct { const char *key, *title, *body; } user_t;
enum { USER_ITEMS = 40 };

enum { TODO = 2048 };

static void user_line(void *ctx, int i, char *out, int cap) {
    const user_t *u = (const user_t *)ctx+i;
    snprintf(out,(size_t)cap,"%-3s  %s",u->key,u->title);
}

/* "K: title" and under it the commands, each after a blank */
static int user_parse(char *t, user_t *u) {
    int n = 0;
    bool body = false;
    while (*t) {
        char *line = t, *end = strchr(t,'\n');
        t = end ? end+1 : t+strlen(t);
        const bool indented = *line == ' ' || *line == '\t';
        if (indented && n && body) continue;        /* more of the same body */
        if (end) *end = 0;
        char *colon = strchr(line,':');
        if (*line == '\'' || *line == ';' || !colon || n == USER_ITEMS) { body = false; continue; }
        *colon++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        while (*colon == ' ' || *colon == '\t') colon++;
        u[n++] = (user_t){line,colon,t};
        body = true;
    }
    return n;
}

static void menu_path(bool main, const char *name, char *out) {
    if (!fsx_join(main ? S->home : P[act].path,name,out)) *out = 0;
}

static void user_menu(bool main) {
    static const char *const names[] = {"FDC.MNU","VC.MNU"};
    char path[FSX_PATH], *t = NULL;
    for (int i = main ? 2 : 0; !t && i < 4; i++) {
        menu_path(i >= 2,names[i&1],path);
        if (fdc_file(path)) t = load_text(path);
    }
    if (!t) {
        menu_path(true,names[0],path);
        char m[FSX_PATH+64];
        snprintf(m,sizeof m,"Could not find the menu file\n%s\nDo you wish to write it?",path);
        if (ui_msg(&UI_DIALOG,"User Menu",m,"Yes|No") == 0) edit(path);
        return;
    }
    user_t *u = calloc(USER_ITEMS,sizeof *u);
    const int n = u ? user_parse(t,u) : 0;
    int s = -1;
    if (n) {
        kbd_key_t k;
        s = 0;
        while ((s = ui_list("User Menu",user_line,u,n,s,0,false,&k)) >= 0 && k.code != KEY_ENTER) {
            char key[8] = "";
            if (k.code >= KEY_F1 && k.code <= KEY_F9) snprintf(key,sizeof key,"F%d",(int)(k.code-KEY_F1)+1);
            else if (KEY_IS_CHAR(k.code)) key[utf8_put(k.code,key)] = 0;
            int hit = 0;
            while (hit < n && strcasecmp(u[hit].key,key)) hit++;
            if (*key && hit < n) { s = hit; break; }
        }
    }
    if (s >= 0) {
        const char *b = u[s].body;
        char line[384], done[384];
        int all = 0;
        free(S->todo);
        S->todo = malloc(TODO);
        draw_all();
        while (*b == ' ' || *b == '\t') {
            int o = 0;
            while (*b == ' ' || *b == '\t') b++;
            while (*b && *b != '\n') { if (o < (int)sizeof line-1) line[o++] = *b; b++; }
            if (*b) b++;
            line[o] = 0;
            substitute(line,done,sizeof done);
            const int len = (int)strlen(done);
            if (!S->todo || all+len+2 > TODO) {
                free(S->todo);
                S->todo = NULL;
                ui_msg(&UI_ERROR,"User Menu","The commands are too long.","OK");
                break;
            }
            memcpy(S->todo+all,done,(size_t)len);
            S->todo[all+len] = '\n';
            S->todo[all += len+1] = 0;
        }
    }
    free(u);
    free(t);
}

/* FDC.EXT has lines like "txt: edit !.!" */
static bool by_extension(const char *name, char *out, int cap) {
    char path[FSX_PATH];
    const char *dot = last_dot(name);
    menu_path(true,"FDC.EXT",path);
    if (!dot || !fdc_file(path)) return false;
    char *t = load_text(path), *line = t;
    bool found = false;
    while (line && *line && !found) {
        char *end = strchr(line,'\n'), *colon = strchr(line,':');
        if (end) *end = 0;
        if (colon && *line != ';' && *line != '\'') {
            *colon++ = 0;
            while (*line == ' ' || *line == '.') line++;
            while (*colon == ' ' || *colon == '\t') colon++;
            if (*colon && !strcasecmp(line,dot+1)) substitute(colon,out,cap), found = true;
        }
        line = end ? end+1 : NULL;
    }
    free(t);
    return found;
}

/* ---- the setup: FDC.INI ---- */

static void ini_path(char *path) { menu_path(true,"FDC.INI",path); }

static void save_setup(void) {
    char path[FSX_PATH], s[2*FSX_PATH+160];
    ini_path(path);
    const int n = snprintf(s,sizeof s,
        "left=%d %d %d\r\nright=%d %d %d\r\nactive=%d\r\noptions=%d %d %d %d %d %d %d %d\r\n"
        "leftdir=%s\r\nrightdir=%s\r\n",
        P[0].view,P[0].sort,P[0].shown,P[1].view,P[1].sort,P[1].shown,act,
        opt.hidden,opt.prompt,opt.keybar,opt.mini,opt.clock,opt.menubar,opt.down,opt.esc,P[0].path,P[1].path);
    const int f = fdc_create(path);
    const bool ok = f >= 0 && fdc_write(f,s,n) == n;
    if (f >= 0) fdc_close(f);
    if (!ok) error_box("Cannot save the setup",path,112);
    else {
        snprintf(s,sizeof s,"The setup is in %s",path);
        ui_msg(&UI_DIALOG,"Save setup",s,"OK");
    }
}

/* numbers after the =; what is not there stays */
static void numbers(const char *s, int *v, int n) {
    for (int i=0; i<n; i++) {
        while (*s == ' ' || *s == '=') s++;
        if (*s < '0' || *s > '9') return;
        for (v[i] = 0; *s >= '0' && *s <= '9'; s++) v[i] = v[i]*10+*s-'0';
    }
}

static void load_setup(void) {
    char path[FSX_PATH];
    ini_path(path);
    char *t = fdc_file(path) ? load_text(path) : NULL;
    for (char *line = t; line && *line; ) {
        char *end = strchr(line,'\n'), *eq = strchr(line,'=');
        if (end) *end = 0;
        if (eq && (!end || eq < end)) {
            const int i = !strncmp(line,"right",5);
            panel_t *p = &P[i];
            if (!strncmp(line,"left=",5) || !strncmp(line,"right=",6)) {
                int v[3] = {p->view,p->sort,p->shown};
                numbers(eq,v,3);
                p->view = v[0] <= INFO ? (view_t)v[0] : BRIEF;
                if (p->view != INFO) p->files = p->view;
                p->sort = v[1] <= FSX_UNSORTED ? (fsx_sort_t)v[1] : FSX_BY_NAME;
                p->shown = v[2];
            } else if (!strncmp(line,"active=",7)) act = eq[1] == '1';
            else if (!strncmp(line,"options=",8)) {
                int v[8] = {opt.hidden,opt.prompt,opt.keybar,opt.mini,opt.clock,opt.menubar,opt.down,opt.esc};
                numbers(eq,v,8);
                opt.hidden = v[0], opt.prompt = v[1], opt.keybar = v[2], opt.mini = v[3];
                opt.clock = v[4], opt.menubar = v[5], opt.down = v[6], opt.esc = v[7];
            } else if (!strncmp(line,"leftdir=",8) || !strncmp(line,"rightdir=",9)) snprintf(p->path,sizeof p->path,"%s",eq+1);
        }
        line = end ? end+1 : NULL;
    }
    free(t);
    if (!P[0].shown && !P[1].shown) P[act].shown = true;
    if (P[0].view == INFO && P[1].view == INFO) P[act].view = P[act].files;
    fix_active();
    if (P[act].view == INFO) P[act].view = P[act].files;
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
    char line[384], alias[40];
    dos_decode(e->alias,alias);         /* programs start by their short names */
    if (shell_name(alias) && by_extension(e->name,line,sizeof line)) run_command(line);
    else if (is_exec(e->name) && shell_name(alias)) {
        snprintf(line,sizeof line,".\\%s",alias);
        run_command(line);
    } else view_current(false);
}

/* ---- the menus: items, and what they do ---- */
enum {
    M_LINE, M_BRIEF, M_FULL, M_INFO, M_ONOFF, M_NAME, M_EXT, M_TIME, M_SIZE, M_UNSORTED, M_REREAD, M_FILTER, M_DRIVE,
    M_HELP, M_USER, M_VIEW, M_EDIT, M_COPY, M_MOVE, M_MKDIR, M_DELETE, M_ATTR, M_SELECT, M_UNSELECT, M_INVERT, M_QUIT,
    M_TREE, M_FIND, M_HISTORY, M_SIZES, M_MEMORY, M_LINES, M_SWAP, M_PANELS, M_COMPARE, M_MENUFILE, M_EXTFILE, M_IDE,
    M_LANG, M_HIDDEN, M_PROMPT, M_KEYBAR, M_MINI, M_CLOCK, M_MENUBAR, M_DOWN, M_ESC, M_SAVE, M_MAIN, M_ASKVIEW,
    M_ASKEDIT, M_TEXT, M_LAST
};
typedef struct { const char *text; uint8_t does; } item_t;
#define LINE {"-", M_LINE}
static const item_t menu_panel[] = {
    {"~Brief", M_BRIEF}, {"~Full", M_FULL}, {"~Info\tCtrl-L", M_INFO}, {"~On/Off\tCtrl-F*", M_ONOFF}, LINE,
    {"~Name", M_NAME}, {"e~Xtension", M_EXT}, {"ti~Me", M_TIME}, {"~Size", M_SIZE}, {"~Unsorted", M_UNSORTED}, LINE,
    {"~Re-read\tCtrl-R", M_REREAD}, {"fi~Lter...\tCtrl-F", M_FILTER}, {"~Drive...\tAlt-F*", M_DRIVE}, {0}};
static const item_t menu_files[] = {
    {"~Help\tF1", M_HELP}, {"~User menu\tF2", M_USER}, {"~View\tF3", M_VIEW}, {"~Edit\tF4", M_EDIT},
    {"~Copy\tF5", M_COPY}, {"~Rename or move\tF6", M_MOVE}, {"~Make directory\tF7", M_MKDIR},
    {"~Delete\tF8", M_DELETE}, LINE, {"file ~Attributes\tCtrl-A", M_ATTR}, LINE,
    {"select ~Group\tGray +", M_SELECT}, {"u~Nselect group\tGray -", M_UNSELECT}, {"~Invert group\tGray *", M_INVERT},
    LINE, {"~Quit\tF10", M_QUIT}, {0}};
static const item_t menu_commands[] = {
    {"~Tree\tAlt-F10", M_TREE}, {"~Find file\tAlt-F7", M_FIND}, {"~History\tAlt-F8", M_HISTORY},
    {"~Directory sizes\tAlt-F6", M_SIZES}, {"memory ~Info\tAlt-F5", M_MEMORY}, {"~EGA lines\tAlt-F9", M_LINES}, LINE,
    {"~Swap panels\tCtrl-U", M_SWAP}, {"~Panels on/off\tCtrl-O", M_PANELS},
    {"~Compare directories\tCtrl-C", M_COMPARE}, LINE, {"~Menu file edit", M_MENUFILE},
    {"e~Xtension file edit", M_EXTFILE}, LINE, {"~New in the editor", M_IDE}, {"~Languages", M_LANG}, {0}};
static const item_t menu_options[] = {
    {"~Hidden files\tCtrl-H", M_HIDDEN}, {"~Path prompt", M_PROMPT}, {"~Key bar\tCtrl-B", M_KEYBAR},
    {"mi~Ni status", M_MINI}, {"c~Lock", M_CLOCK}, {"~Menu bar always visible", M_MENUBAR},
    {"~Ins moves down", M_DOWN}, {"~Esc turns panels on/off", M_ESC}, LINE, {"~Save setup\tShift-F9", M_SAVE}, {0}};
static const item_t *const menu_items[5] = {menu_panel, menu_files, menu_commands, menu_options, menu_panel};

static bool checked(int i, int does) {
    const panel_t *p = &P[i];
    switch (does) {
        case M_BRIEF: return p->view == BRIEF;
        case M_FULL: return p->view == FULL;
        case M_INFO: return p->view == INFO;
        case M_ONOFF: return on_screen(i);
        case M_NAME: case M_EXT: case M_TIME: case M_SIZE: case M_UNSORTED: return (int)p->sort == does - M_NAME;
        case M_FILTER: return *p->filter != 0;
        case M_HIDDEN: return opt.hidden;
        case M_PROMPT: return opt.prompt;
        case M_KEYBAR: return opt.keybar;
        case M_MINI: return opt.mini;
        case M_CLOCK: return opt.clock;
        case M_MENUBAR: return opt.menubar;
        case M_DOWN: return opt.down;
        case M_ESC: return opt.esc;
        default: return false;
    }
}

static void do_it(int does, int i);

static void pulldown(int m) {
    char items[768];
    for (;;) {
        int o = 0, n = 0;
        const int side = m == 4;
        draw_all();
        draw_menubar(m);
        for (const item_t *it = menu_items[m]; it->text; it++, n++) {
            if (n) items[o++] = '|';
            if (it->does != M_LINE) o += sprintf(items + o, "%s ", checked(side, it->does) ? "√" : " ");
            for (const char *t = it->text; *t; t++) items[o++] = *t == '*' ? (char)('1' + side) : *t;
            items[o] = 0;
        }
        /* "Gray *" is not the number of a panel */
        if (m == 1) { char *g = strstr(items, "Gray 1"); if (g) g[5] = '*'; }
        const int s = ui_menu(NULL, items, menu_at[m] - 4, 1, S->item[m]);
        if (s == UI_MENU_LEFT) m = (m + 4) % 5;
        else if (s == UI_MENU_RIGHT) m = (m + 1) % 5;
        else if (s <= UI_MENU_AT(0)) {
            const int x = UI_MENU_COLUMN(s);
            for (m = 4; m && x < menu_at[m] - 1; ) m--;
        } else {
            S->menu = m;
            if (s < 0) return;
            S->item[m] = s;
            draw_all();
            do_it(menu_items[m][s].does, m == 0 ? 0 : m == 4 ? 1 : act);
            return;
        }
    }
}

static void edit_named(const char *name) {
    char path[FSX_PATH];
    menu_path(true, name, path);
    edit(path);
}

static void do_it(int does, int i) {
    panel_t *p = &P[i];
    switch (does) {
        case M_BRIEF: set_view(i, BRIEF); break;
        case M_FULL: set_view(i, FULL); break;
        case M_INFO: set_view(i, p->view == INFO ? p->files : INFO); break;
        case M_ONOFF: toggle_panel(i); break;
        case M_NAME: case M_EXT: case M_TIME: case M_SIZE: case M_UNSORTED:
            p->sort = (fsx_sort_t)(does - M_NAME);
            if (p->sort == FSX_UNSORTED) reread(p, NULL);
            else if (cur_entry(p)) {        /* what is selected stays so */
                const char *name = cur_entry(p)->name;
                fsx_list_sort(&p->l, p->sort);
                find_name(p, name);
            }
            break;
        case M_REREAD: lang_init(S->lang_drive = p->path[0]); reread_both(); break;
        case M_FILTER: {
            const int was = act;
            act = i;
            filter();
            act = was;
            break;
        }
        case M_DRIVE: drive_menu(i); break;
        case M_HELP: help(); break;
        case M_USER: case M_MAIN: user_menu(does == M_MAIN); break;
        case M_VIEW: view_current(false); break;
        case M_TEXT: view_current(true); break;
        case M_EDIT: edit_current(); break;
        case M_ASKVIEW: case M_ASKEDIT: ask_file(does == M_ASKVIEW); break;
        case M_COPY: copy_move(false, false); break;
        case M_MOVE: copy_move(true, false); break;
        case M_MKDIR: make_dir(); break;
        case M_DELETE: delete_files(false); break;
        case M_ATTR: attributes(); break;
        case M_SELECT: case M_UNSELECT: select_mask(does == M_SELECT); break;
        case M_INVERT: invert(); break;
        case M_QUIT:
            S->quit = ui_msg(&UI_DIALOG, "Frank DEV Commander", "Do you want to quit\nthe Frank DEV Commander?", "Yes|No") == 0;
            break;
        case M_TREE: tree(); break;
        case M_FIND: find_file(); break;
        case M_HISTORY: history(); break;
        case M_SIZES: dir_sizes(); break;
        case M_MEMORY: memory(); break;
        case M_LINES: screen_lines(); W = vid_cols(), H = vid_rows(); break;
        case M_SWAP: swap_panels(); break;
        case M_PANELS: panels_on = !panels_on; break;
        case M_COMPARE: compare(); break;
        case M_MENUFILE: edit_named("FDC.MNU"); break;
        case M_EXTFILE: edit_named("FDC.EXT"); break;
        case M_IDE: edit(NULL); break;
        case M_LANG: run_command("lang"); break;
        case M_HIDDEN: opt.hidden = !opt.hidden; reread_both(); break;
        case M_PROMPT: opt.prompt = !opt.prompt; break;
        case M_KEYBAR: opt.keybar = !opt.keybar; break;
        case M_MINI: opt.mini = !opt.mini; break;
        case M_CLOCK: opt.clock = !opt.clock; break;
        case M_MENUBAR: opt.menubar = !opt.menubar; break;
        case M_DOWN: opt.down = !opt.down; break;
        case M_ESC: opt.esc = !opt.esc; break;
        case M_SAVE: save_setup(); break;
        case M_LAST: pulldown(S->menu); break;
        default: break;
    }
}

/* ---- Alt+letters: the name that starts so. Gives the key that ended it ---- */
static void search(kbd_key_t *k) {
    panel_t *p = &P[act];
    char what[40] = "";
    int n = 0;
    draw_all();
    const int x = px(act) + 8, y = py() + ph() - 1;
    for (;;) {
        if (KEY_IS_CHAR(k->code) && !(k->mods & KMOD_CTRL) && n < 30) {
            const int len = utf8_put(k->code, what + n);
            what[n + len] = 0;
            int s = 0;
            for (; s < p->l.n; s++) {
                const int i = (p->cur + s) % p->l.n;
                const char *a = p->l.e[i].name, *b = what;
                bool same = true;
                while (*b && same) same = fold(utf8_next(&a)) == fold(utf8_next(&b));
                if (same) { p->cur = i; break; }
            }
            if (s < p->l.n) n += len;
            what[n] = 0;
        } else if (k->code == KEY_BS) {
            while (n && ((uint8_t)what[--n] & 0xC0) == 0x80) {}
            what[n] = 0;
        } else break;
        fix_cursor(p);
        draw_all();
        scr_fill(x, y, 24, 3, ' ', UI_DIALOG.frame);
        ui_frame(x, y, 24, 3, UI_DIALOG.frame, true, NULL);
        scr_puts(x + 2, y + 1, "Search:", UI_DIALOG.text);
        scr_putsn(x + 10, y + 1, what, 12, UI_DIALOG.input, true);
        vid_cursor(x + 10 + utf8_len(what), y + 1, true);
        sys_key(k, -1);
    }
    if (k->code == KEY_ESC) k->code = 0;
}

/* A press of the mouse: true when it is all done */
static bool click(kbd_key_t *k) {
    if (opt.keybar && ui_keybar_key(H - 1, k)) return false;
    if (k->y == 0 && k->code != KEY_RCLICK) {
        int m = 4;
        while (m && k->x < menu_at[m] - 1) m--;
        pulldown(m);
        return true;
    }
    const int i = k->x >= W / 2, rows = list_rows(), r = k->y - py() - 2;
    panel_t *p = &P[i];
    if (!on_screen(i) || p->view == INFO) return true;
    act = i;
    if (r == -1 || r == rows) {             /* the titles and the line under: scroll */
        if (p->view == BRIEF) column(p, r == rows);
        else p->cur += r == rows ? 1 : -1;
    }
    if (r < 0 || r >= rows) return true;
    int col = p->view == BRIEF ? (k->x - px(i) - 1) / 13 : 0;
    if (col > 2) col = 2;
    const int at = p->top + col * rows + r;
    if (k->x == px(i) || at >= p->l.n) return true;
    p->cur = at;
    if (k->code == KEY_RCLICK && !is_up(&p->l.e[at])) p->l.e[at].mark ^= 1;
    if (k->code == KEY_DOUBLE) open_current();
    return true;
}

static void insert_path(int i) {
    char t[FSX_PATH + 2];
    snprintf(t, sizeof t, "%s%s", P[i].path, fsx_is_root(P[i].path) ? "" : "\\");
    ui_line_insert(&cmd, t);
}

static void key(kbd_key_t *k) {
    panel_t *p = &P[act];
    if (KEY_IS_CHAR(k->code) && (k->mods & KMOD_ALT) && on_screen(act)) search(k);
    if (k->code == KEY_CLICK || k->code == KEY_DOUBLE || k->code == KEY_RCLICK) {
        if (click(k)) return;
        p = &P[act];
    }
    const uint32_t c = k->code;
    const bool ctrl = k->mods & KMOD_CTRL, alt = k->mods & KMOD_ALT, shift = k->mods & KMOD_SHIFT;
    const bool empty = cmd.len == 0, files = on_screen(act);

    if (c >= KEY_F1 && c <= KEY_F10) {
        static const uint8_t plain[10] = {M_HELP, M_USER, M_VIEW, M_EDIT, M_COPY, M_MOVE, M_MKDIR, M_DELETE, M_LINE, M_QUIT};
        static const uint8_t with_shift[10] = {M_LINE, M_MAIN, M_ASKVIEW, M_ASKEDIT, M_COPY, M_MOVE, M_MKDIR, M_DELETE, M_SAVE, M_LAST};
        static const uint8_t with_alt[10] = {M_LINE, M_LINE, M_TEXT, M_LINE, M_MEMORY, M_SIZES, M_FIND, M_HISTORY, M_LINES, M_TREE};
        const int f = (int)(c - KEY_F1);
        if (alt && f < 2) drive_menu(f);
        else if (ctrl && f < 2) toggle_panel(f);
        else if (ctrl && (f == 4 || f == 5)) copy_move(f == 5, true);
        else if (ctrl && f == 7) delete_files(true);
        else if (ctrl) return;
        else if (!alt && !shift && f == 8) pulldown(act ? 4 : 0);
        else {
            const int does = alt ? with_alt[f] : shift ? with_shift[f] : plain[f];
            /* what works on a file needs one on the screen */
            if (!files && (does == M_VIEW || does == M_EDIT || does == M_COPY || does == M_MOVE || does == M_DELETE)) return;
            do_it(does, act);
        }
        return;
    }
    if (ctrl && KEY_IS_CHAR(c)) {
        switch (c) {
            case 'o': do_it(M_PANELS, act); return;
            case 'p': toggle_panel(act ^ 1); return;
            case 'u': do_it(M_SWAP, act); return;
            case 'b': do_it(M_KEYBAR, act); return;
            case 'r': do_it(M_REREAD, act); return;
            case 'f': filter(); return;
            case 'h': do_it(M_HIDDEN, act); return;
            case 'a': attributes(); return;
            case 'c': compare(); return;
            case 'l': do_it(M_INFO, act ^ 1); return;
            case 'z': tree(); return;
            case '\\': {
                char root[FSX_PATH];
                snprintf(root, sizeof root, "%.3s", p->path);
                go_to(p, root, "");
                return;
            }
            case '[': insert_path(0); return;
            case ']': insert_path(1); return;
            case 'i': if (on_screen(act ^ 1) && P[act ^ 1].view != INFO) act ^= 1; return;
            case 'm':                       /* the same files as before */
                for (int i = 0; i < p->l.n; i++) if (!is_up(&p->l.e[i])) p->l.e[i].mark = p->l.e[i].was;
                return;
            case 'e': case 'x':
                if (!hist_n) return;
                hist_pos += c == 'e' ? -1 : 1;
                if (hist_pos < hist_n - HIST) hist_pos = hist_n - HIST;
                if (hist_pos < 0) hist_pos = 0;
                if (hist_pos >= hist_n) {
                    hist_pos = hist_n;
                    ui_line_set(&cmd, "");
                } else ui_line_set(&cmd, hist[hist_pos % HIST]);
                return;
            default: break;
        }
    }
    if (c == KEY_ENTER && !ctrl) {
        if (!empty) {
            char line[UI_LINE_MAX * 4];
            ui_line_get(&cmd, line, sizeof line);
            ui_line_set(&cmd, "");
            typed_command(line);
        } else if (files) open_current();
    } else if (c == KEY_ESC) {
        if (!empty) ui_line_set(&cmd, "");
        else if (opt.esc) panels_on = !panels_on;
    } else if (!files) {
        if (c == KEY_UP || c == KEY_DOWN) {     /* without panels: the commands */
            kbd_key_t h = {.code = c == KEY_UP ? 'e' : 'x', .mods = KMOD_CTRL};
            key(&h);
        } else ui_line_key(&cmd, k);
    } else if (c == KEY_ENTER) {
        if (cur_entry(p)) {
            char t[FSX_PATH * 2 + 4];
            const char *name = cur_entry(p)->name, *q = strpbrk(name, " &;,=+()[]") ? "\"" : "";
            snprintf(t, sizeof t, "%s%s%s ", q, name, q);
            ui_line_insert(&cmd, t);
        }
    } else if (c == KEY_TAB) {
        if (on_screen(act ^ 1) && P[act ^ 1].view != INFO) act ^= 1;
    } else if (c == KEY_UP && !ctrl) p->cur--;
    else if (c == KEY_DOWN && !ctrl) p->cur++;
    else if (c == KEY_PGUP) {
        if (ctrl) { if (!fsx_is_root(p->path)) enter_dir(p, ".."); }
        else if (p->cur > p->top) p->cur = p->top;
        else p->cur -= page(p) - 1;
    } else if (c == KEY_PGDN) {
        if (ctrl) { if (cur_entry(p) && (cur_entry(p)->attr & AM_DIR)) enter_dir(p, cur_entry(p)->name); }
        else if (p->cur < p->top + page(p) - 1) p->cur = p->top + page(p) - 1;
        else p->cur += page(p) - 1;
    } else if ((c == KEY_HOME || c == KEY_END) && (empty || ctrl)) p->cur = c == KEY_HOME ? 0 : p->l.n - 1;
    else if ((c == KEY_LEFT || c == KEY_RIGHT) && empty && !ctrl) column(p, c == KEY_RIGHT);
    else if (c == KEY_INS && empty) {
        fsx_entry_t *e = cur_entry(p);
        if (e && !is_up(e)) e->mark ^= 1;
        if (opt.down) p->cur++;
    } else if (empty && (k->hid == 0x57 || k->hid == 0x56)) select_mask(k->hid == 0x57);    /* the gray + and - */
    else if (empty && k->hid == 0x55) invert();
    else if (c == KEY_DEL && empty) delete_files(false);
    else ui_line_key(&cmd, k);
}

/* ---- FDC leaves the memory to a program, and comes back ---- */

typedef struct { char *at, *end; bool save, full; } walk_t;

static void raw(walk_t *w, void *p, size_t n) {
    if (w->full || (size_t)(w->end-w->at) < n) { w->full = true; return; }
    memcpy(w->save ? w->at : p,w->save ? p : w->at,n);
    w->at += n;
}
#define RAW(w, x) raw(w,&(x),sizeof (x))

static void text(walk_t *w, char *s, size_t cap) {
    uint16_t n = (uint16_t)(w->save ? strlen(s) : 0);
    RAW(w,n);
    if (n >= cap) w->full = true;
    if (w->full) return;
    raw(w,s,n);
    s[n] = 0;
}
#define TEXT(w, x) text(w,x,sizeof (x))

/* Selected files: Ctrl+M selects them again */
static void marks(walk_t *w, panel_t *p) {
    char name[256*3];
    if (w->save) {
        char *const limit = w->at+1024;
        for (int i=0; i<p->l.n && w->at<limit; i++)
            if (p->l.e[i].mark || p->l.e[i].was) {
                snprintf(name,sizeof name,"%s",p->l.e[i].name);
                TEXT(w,name);
            }
        *name = 0;
        TEXT(w,name);
        return;
    }
    for (;;) {
        *name = 0;
        TEXT(w,name);
        if (w->full || !*name) return;
        fsx_entry_t *e = fsx_list_add(&p->l,name);
        if (!e) { w->full = true; return; }
        e->was = 1;
    }
}

static void walk(walk_t *w, int lines) {
    char line[UI_LINE_MAX*4];
    for (int i=0; i<2; i++) {
        panel_t *p = &P[i];
        TEXT(w,p->path);
        for (int d=0; d<FSX_DRIVES; d++) {
            bool has = p->last[d];
            RAW(w,has);
            if (!has) continue;
            if (!p->last[d] && !(p->last[d] = calloc(1,FSX_PATH))) { w->full = true; return; }
            text(w,p->last[d],FSX_PATH);
        }
        RAW(w,p->cur); RAW(w,p->top); RAW(w,p->sort); RAW(w,p->view); RAW(w,p->files); RAW(w,p->shown);
        TEXT(w,p->filter);
        if (w->save) snprintf(S->at[i],sizeof S->at[i],"%s",cur_entry(p) ? cur_entry(p)->name : "");
        TEXT(w,S->at[i]);
        marks(w,p);
    }
    RAW(w,act); RAW(w,panels_on); RAW(w,opt); RAW(w,S->menu); RAW(w,S->item); RAW(w,S->lang_drive);
    TEXT(w,S->mask); TEXT(w,S->find_mask); TEXT(w,S->find_text);
    if (w->save) ui_line_get(&cmd,line,sizeof line);
    TEXT(w,line);
    if (!w->save && !w->full) ui_line_init(&cmd,line,122);
    dev_back_t *b = dev_state();
    RAW(w,b->wait); RAW(w,b->start);
    TEXT(w,b->cwd); TEXT(w,b->tmp);
    bool has = S->todo;
    RAW(w,has);
    if (has && !S->todo && !(S->todo = calloc(1,TODO))) { w->full = true; return; }
    if (has) text(w,S->todo,TODO);
    RAW(w,lines);
    for (int i=0; i<lines && !w->full; i++) text(w,hist[w->save ? (hist_n-lines+i)%HIST : i],sizeof hist[0]);
    if (!w->save) hist_n = hist_pos = lines;
}

/* As much of the history as 1 KB has place for, and none if DOS memory is short */
static void keep_state(void) {
    enum { MOST = 12288 };
    char *b = malloc(MOST);
    int lines = 0;
    for (int n=0; lines<HIST && lines<hist_n; lines++)
        if ((n += (int)strlen(hist[(hist_n-1-lines)%HIST])+2) > 1024) break;
    bool ok = false;
    while (b && !ok) {
        walk_t w = {.at = b, .end = b+MOST, .save = true};
        walk(&w,lines);
        ok = !w.full && fdc_keep(b,(size_t)(w.at-b));
        if (!lines) break;
        lines = 0;
    }
    free(b);
}

static bool load_state(void) {
    enum { MOST = 12288 };
    char *b = malloc(MOST);
    const size_t n = b ? fdc_kept(b,MOST) : 0;
    walk_t w = {.at = b, .end = b+n};
    if (n) walk(&w,0);
    free(b);
    return n && !w.full;
}

/* What the user menu has still to run. True: FDC has to leave */
static bool run_todo(void) {
    while (S->todo && !S->leave) {
        char line[384], *end = strchr(S->todo,'\n');
        if (!end) {
            free(S->todo);
            S->todo = NULL;
            break;
        }
        snprintf(line,sizeof line,"%.*s",(int)(end-S->todo),S->todo);
        memmove(S->todo,end+1,strlen(end+1)+1);
        run_command(line);
    }
    return S->leave;
}

static int leave(void) {
    keep_state();               /* without the memory for it FDC starts anew after the program */
    return 0;
}

int fdc_main(void) {
    char start[FSX_PATH];
    opt.hidden = opt.prompt = opt.keybar = opt.mini = opt.clock = opt.down = opt.esc = true;
    panels_on = P[0].shown = P[1].shown = true;
    if (!fs_cwd(-1,start)) {
        fdc_puts("FDC: cannot access DOS current directory");
        return 1;
    }
    screen_capture();
    W = vid_cols();
    H = vid_rows();
    dev_init();
    strcpy(S->home,dev_dir());
    if (!fsx_is_dir(S->home)) S->home[3] = 0;
    load_setup();
    ui_line_init(&cmd,"",122);
    const bool back = load_state();
    bool waited = false;
    if (back) {
        waited = dev_back();
        W = vid_cols();
        H = vid_rows();
        if (!fs_cwd(-1,start)) strcpy(start,P[act].path);
        if (strcasecmp(start,P[act].path)) {
            strcpy(P[act].path,start);
            P[act].cur = P[act].top = 0;
            S->at[act][0] = 0;
            fsx_list_free(&P[act].l);
        }
    } else {
        S->lang_drive = start[0];
        strcpy(P[act].path,start);
    }
    if (!*P[act^1].path || !fsx_is_dir(P[act^1].path)) strcpy(P[act^1].path,start);
    lang_init(S->lang_drive);
    if (run_todo()) return leave();
    for (int i=0; i<2; i++) reread(&P[i],back && S->at[i][0] ? S->at[i] : back ? "" : NULL);
    draw_all();
    if (back && !waited && fdc_result()->error) error_box("Cannot start the program","",fdc_result()->error);
    uint32_t clock_at = 0;
    enum { NO_ALT, ALT_ALONE, ALT_USED } alt_is = NO_ALT;
    while (!S->quit) {
        kbd_key_t k;
        if (!sys_key(&k,30)) {
            const int mods = kbd_mods();
            if (mods != S->bar_mods) {
                S->bar_mods = (uint8_t)mods;
                draw_keybar();
            }
            /* Alt that was pressed and let go, and nothing else, is the menu */
            if (mods) alt_is = mods == KMOD_ALT && alt_is != ALT_USED ? ALT_ALONE : ALT_USED;
            else if (alt_is == ALT_USED) alt_is = NO_ALT;
            else if (alt_is == ALT_ALONE) {
                alt_is = NO_ALT;
                pulldown(act ? 4 : 0);
                if (S->leave || run_todo()) return leave();
                fix_cursor(&P[act]);
                draw_all();
            }
            const uint32_t now = dos_yield();
            if (now - clock_at > 500000u) {
                clock_at = now;
                draw_clock();
            }
            continue;
        }
        alt_is = ALT_USED;
        key(&k);
        if (S->leave || run_todo()) return leave();
        for (int i=0; i<2; i++) fix_cursor(&P[i]);
        draw_all();
    }
    screen_user(true);
    fs_chdir(P[act].path);
    for (int j=0; j<2; j++) {
        fsx_list_free(&P[j].l);
        for (int d=0; d<FSX_DRIVES; d++) free(P[j].last[d]);
    }
    lang_done();
    return 0;
}
