/*
 * FDC: what goes through the directories of a disk: the tree, the size of a
 * directory, the search for files. The windows are as in Volkov Commander 4.05.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "rt.h"
#include "find.h"
#include "screen.h"
#include "ui.h"

enum { STOP, GO_ON, NOT_INTO };
typedef int (*walk_fn)(void *ctx, const char *path, const fsx_entry_t *e, int level);

/* Every entry under path, which is FSX_PATH bytes and comes back as it was.
 * False when it was stopped. A directory that cannot be read has nothing. */
static bool walk(char *path, int level, bool sorted, walk_fn each, void *ctx) {
    fsx_list_t l = {0};
    const size_t n = strlen(path);
    bool go = true;
    if (fsx_list_read(&l, path, true) != FR_OK) return true;
    if (sorted) fsx_list_sort(&l, FSX_BY_NAME);
    for (int i = 0; i < l.n && go; i++) {
        const fsx_entry_t *e = &l.e[i];
        if (!strcmp(e->name, "..")) continue;
        const int next = each(ctx, path, e, level);
        if (next == STOP) go = false;
        else if (next == GO_ON && (e->attr & AM_DIR) && n + strlen(e->name) + 2 < FSX_PATH) {
            strcpy(path + n, path[n - 1] == '\\' ? "" : "\\");
            strcat(path, e->name);
            go = walk(path, level + 1, sorted, each, ctx);
            path[n] = 0;
        }
    }
    fsx_list_free(&l);
    return go;
}

/* The window while it lasts; false once Esc was pressed */
typedef struct {
    ui_win_t win;
    bool open;
    uint32_t started, shown;
} wait_t;

static bool waiting(wait_t *w, const char *title, const char *what, const char *path) {
    const uint32_t now = dos_yield();
    if (!w->started) w->started = now | 1;
    if (now - w->shown < 150000u || now - w->started < 300000u) return true;
    w->shown = now;
    if (!w->open) {
        ui_win_center(&w->win, 50, 4, UI_DIALOG.frame, title, true);
        vid_cursor(0, 0, false);
        w->open = true;
    }
    const int width = w->win.w - 6, len = utf8_len(path);
    scr_putsn(w->win.x + 3, w->win.y + 1, what, width, UI_DIALOG.text, true);
    scr_putsn(w->win.x + 3, w->win.y + 2, len > width ? path + utf8_offset(path, len - width) : path, width,
              UI_DIALOG.text, true);
    sys_poll();
    kbd_key_t k;
    while (kbd_get(&k)) if (k.code == KEY_ESC) return false;
    return true;
}

static void waited(wait_t *w) { if (w->open) ui_win_close(&w->win); }

/* ---- the size of a directory */
typedef struct { wait_t w; uint64_t bytes; } size_ctx;

static int add_size(void *ctx, const char *path, const fsx_entry_t *e, int level) {
    size_ctx *c = ctx;
    (void)level;
    if (!(e->attr & AM_DIR)) c->bytes += e->size;
    return waiting(&c->w, "Directory sizes", "Reading the directory", path) ? GO_ON : STOP;
}

bool find_size(const char *dir, uint64_t *bytes) {
    size_ctx c = {0};
    char path[FSX_PATH];
    strcpy(path, dir);
    const bool ok = walk(path, 0, false, add_size, &c);
    waited(&c.w);
    *bytes = c.bytes;
    return ok;
}

/* ---- the tree */
enum { MAX_LEVEL = 30 };
typedef struct { const char *name; uint8_t level, last; uint32_t lines; } dir_t;
typedef struct { wait_t w; dir_t *d; int n, cap; bool full; fsx_names_t *names; } tree_ctx;

static int add_dir(void *ctx, const char *path, const fsx_entry_t *e, int level) {
    tree_ctx *c = ctx;
    if (!waiting(&c->w, "Choose Directory", "Reading directory tree...", path)) return STOP;
    if (!(e->attr & AM_DIR)) return GO_ON;
    if (c->n == c->cap) {
        const int cap = c->cap ? 2 * c->cap : 64;
        dir_t *d = realloc(c->d, (size_t)cap * sizeof *d);
        if (!d) { c->full = true; return STOP; }
        c->d = d, c->cap = cap;
    }
    dir_t *d = &c->d[c->n];
    memset(d, 0, sizeof *d);
    d->name = fsx_keep(&c->names, e->name);
    if (!d->name) { c->full = true; return STOP; }
    c->n++;
    d->level = (uint8_t)(level + 1);
    return level + 1 < MAX_LEVEL ? GO_ON : NOT_INTO;
}

static void tree_line(void *ctx, int i, char *out, int cap) {
    const tree_ctx *c = ctx;
    const dir_t *d = &c->d[i];
    int o = 0;
    for (int l = 1; l <= d->level && o < cap - 24; l++) {
        const char *s = l == d->level ? (d->last ? "└──" : "├──") : (d->lines >> l & 1) ? "│  " : "   ";
        strcpy(out + o, s);
        o += (int)strlen(s);
    }
    utf8_copy(out + o, cap - o, d->name, cap);
}

static void tree_path(const tree_ctx *c, int i, char *out, int cap) {
    const char *part[MAX_LEVEL + 1];
    int n = 0;
    for (int level = c->d[i].level; level > 0 && i > 0; i--)
        if (c->d[i].level == level) part[n++] = c->d[i].name, level--;
    snprintf(out, (size_t)cap, "%.3s", c->d[0].name);
    while (n--) {
        const size_t at = strlen(out);
        if (at + strlen(part[n]) + 2 > (size_t)cap) break;
        snprintf(out + at, (size_t)cap - at, "%s%s", at > 3 ? "\\" : "", part[n]);
    }
}

bool find_tree(char *path) {
    tree_ctx *c = calloc(1, sizeof *c);
    bool ok = false;
    if (!c) return false;
    c->d = calloc(64, sizeof *c->d);
    if (c->d) {
        char at[FSX_PATH];
        c->cap = 64, c->n = 1;
        snprintf(at, sizeof at, "%.3s", path);
        c->d[0].name = fsx_keep(&c->names, at);
        if (!c->d[0].name) c->d[0].name = "C:\\";
        walk(at, 0, true, add_dir, c);
        waited(&c->w);
        uint32_t more = 0;                  /* the levels that go on below */
        for (int i = c->n - 1; i > 0; i--) {
            dir_t *d = &c->d[i];
            d->last = !(more >> d->level & 1);
            d->lines = more;
            more = (more | 1u << d->level) & ((2u << d->level) - 1u);
        }
        int cur = 0;
        for (int i = 0; i < c->n; i++) {
            tree_path(c, i, at, sizeof at);
            if (!strcasecmp(at, path)) { cur = i; break; }
        }
        kbd_key_t k;
        do cur = ui_list("Choose Directory", tree_line, c, c->n, cur, 50, true, &k);
        while (cur >= 0 && k.code != KEY_ENTER);
        if (cur >= 0) tree_path(c, cur, path, FSX_PATH), ok = true;
    }
    fsx_forget(&c->names);
    free(c->d);
    free(c);
    return ok;
}

/* ---- files */
uint32_t fold(uint32_t cp) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0x410 && cp <= 0x42f)) return cp + 32;
    return cp == 0x401 ? 0x451 : cp;
}

static bool wild_one(const char *m, const char *end, const char *s) {
    const char *star = NULL, *retry = NULL;
    if (end - m == 3 && !memcmp(m, "*.*", 3)) return true;
    while (*s) {
        if (m < end && *m == '*') {
            star = ++m;
            retry = s;
            continue;
        }
        if (m < end) {
            const char *pm = m, *ps = s;
            const uint32_t pat = utf8_next(&pm), ch = utf8_next(&ps);
            if (pat == '?' || fold(pat) == fold(ch)) {
                m = pm;
                s = ps;
                continue;
            }
        }
        if (!star) return false;
        utf8_next(&retry);
        s = retry;
        m = star;
    }
    while (m < end && (*m == '*' || *m == '.' || *m == '?')) ++m;    /* "NAME.*" is NAME, too */
    return m >= end;
}

bool wild(const char *m, const char *s) {
    while (*m) {
        while (*m == ' ' || *m == ',' || *m == ';') m++;
        const char *end = m;
        while (*end && !strchr(" ,;", *end)) end++;
        if (end > m && wild_one(m, end, s)) return true;
        m = end;
    }
    return false;
}

typedef struct { const char *path; uint32_t size; uint16_t date, time; } hit_t;
typedef struct {
    wait_t w;
    const char *mask;
    uint8_t text[64];           /* in CP866 and small letters */
    int text_n;
    uint8_t *buffer;
    hit_t *h;
    int n, cap;
    fsx_names_t *names;
} find_ctx;
enum { BUFFER = 16384 };

static uint8_t small(uint8_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0x80 && c <= 0x8f) return c + 32;
    if (c >= 0x90 && c <= 0x9f) return c + 80;
    return c;
}

static bool contains(find_ctx *c, const char *path) {
    const int keep = c->text_n - 1;
    int have = 0, got;
    bool found = false;
    const int f = fdc_open(path);
    if (f < 0) return false;
    while (!found && (got = fdc_read(f, c->buffer + have, BUFFER - have)) > 0) {
        for (int i = have; i < have + got; i++) c->buffer[i] = small(c->buffer[i]);
        have += got;
        for (int i = 0; i + c->text_n <= have; i++)
            if (c->buffer[i] == c->text[0] && !memcmp(c->buffer + i, c->text, (size_t)c->text_n)) {
                found = true;
                break;
            }
        if (have > keep) {
            memmove(c->buffer, c->buffer + have - keep, (size_t)keep);
            have = keep;
        }
        if (!waiting(&c->w, "Find File", "Searching", path)) break;
    }
    fdc_close(f);
    return found;
}

static int add_hit(void *ctx, const char *path, const fsx_entry_t *e, int level) {
    find_ctx *c = ctx;
    char full[FSX_PATH];
    (void)level;
    if (!waiting(&c->w, "Find File", "Searching", path)) return STOP;
    if (!wild(c->mask, e->name)) return GO_ON;
    if (!fsx_join(path, e->name, full)) return GO_ON;
    if (c->text_n && ((e->attr & AM_DIR) || !contains(c, full))) return GO_ON;
    if (c->n == c->cap) {
        const int cap = c->cap ? 2 * c->cap : 32;
        hit_t *h = realloc(c->h, (size_t)cap * sizeof *h);
        if (!h) return STOP;
        c->h = h, c->cap = cap;
    }
    hit_t *h = &c->h[c->n];
    h->path = fsx_keep(&c->names, full);
    if (!h->path) return STOP;
    c->n++;
    h->size = e->attr & AM_DIR ? UINT32_MAX : e->size;
    h->date = e->date, h->time = e->time;
    return GO_ON;
}

static void hit_line(void *ctx, int i, char *out, int cap) {
    const hit_t *h = &((find_ctx *)ctx)->h[i];
    char size[12] = "";
    const char *p = h->path;
    const int len = utf8_len(p), w = 40;
    if (h->size != UINT32_MAX) snprintf(size, sizeof size, "%9lu", (unsigned long)h->size);
    if (len > w) p += utf8_offset(p, len - w);
    snprintf(out, (size_t)cap, "%s%*s %s %02u.%02u.%02u %02u:%02u", p, len < w ? w - len : 0, "",
             h->size == UINT32_MAX ? "►SUB-DIR◄" : size, h->date & 31, (h->date >> 5) & 15,
             ((h->date >> 9) + 1980) % 100, h->time >> 11, (h->time >> 5) & 63);
}

bool find_files(char *dir, char *mask, int mask_cap, char *what, int what_cap, void (*view)(const char *)) {
    bool chosen = false;
    if (!ui_input("Find File", "File name:", mask, mask_cap) || !*mask) return false;
    if (!ui_input("Find File", "Containing (empty: any file):", what, what_cap)) return false;
    find_ctx *c = calloc(1, sizeof *c);
    if (!c) return false;
    char text[64], from[FSX_PATH] = "", shown[72];
    c->mask = mask;
    if (*what && dos_encode(what, text, sizeof text)) {
        c->text_n = (int)strlen(text);
        for (int i = 0; i < c->text_n; i++) c->text[i] = small((uint8_t)text[i]);
        c->buffer = malloc(BUFFER);
    }
    if (!*what || c->buffer) {
        snprintf(from, sizeof from, "%.3s", dir);
        const bool whole = walk(from, 0, false, add_hit, c);
        waited(&c->w);
        if (!c->n) ui_msg(&UI_DIALOG, "Find File", "No files were found", "OK");
        else {
            kbd_key_t k;
            int cur = 0;
            snprintf(shown, sizeof shown, "%d file%s found%s", c->n, c->n == 1 ? "" : "s", whole ? "" : ", stopped");
            while ((cur = ui_list(shown, hit_line, c, c->n, cur, 0, false, &k)) >= 0) {
                if (k.code == KEY_F3 && c->h[cur].size != UINT32_MAX) view(c->h[cur].path);
                if (k.code == KEY_ENTER) {
                    strcpy(dir, c->h[cur].path);
                    chosen = true;
                    break;
                }
            }
        }
    }
    fsx_forget(&c->names);
    free(c->buffer);
    free(c->h);
    free(c);
    return chosen;
}
