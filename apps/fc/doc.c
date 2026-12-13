/*
 * frank-dev — a text document (see doc.h).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "doc.h"

#include <stdlib.h>
#include <string.h>

#include "screen.h"
#include "fs.h"
#include <io.h>
#include <fcntl.h>
#include <stdio.h>

struct undo_s {
    undo_t *next;
    uint8_t ins;            /* 1: an insert (undone by deleting), 0: a delete */
    int group;
    pos_t from, to;         /* to: the insert's end */
    int n;
    char text[];
};

#define UNDO_MAX 2000

/* ---- memory: PSRAM, so a big file leaves the firmware's SRAM alone ---- */

static void *dmalloc(size_t n) {
    return malloc(n);
}

static void *drealloc(void *p, size_t old, size_t n) {
    void *q = dmalloc(n);
    if (!q) return NULL;
    if (p) {
        memcpy(q, p, old < n ? old : n);
        free(p);
    }
    return q;
}

/* ---- lines ---- */

static bool line_reserve(line_t *ln, int need) {
    if (need + 1 <= ln->cap) return true;
    int cap = ln->cap ? ln->cap : 16;
    while (cap < need + 1) cap *= 2;
    char *s = drealloc(ln->s, (size_t)ln->cap, (size_t)cap);
    if (!s) return false;
    ln->s = s, ln->cap = cap;
    return true;
}

/* a loaded line keeps only what it holds (a 2 MB file is 74,000 lines) */
static void line_fit(line_t *ln) {
    const int cap = (ln->len + 1 + 7) & ~7;
    if (cap >= ln->cap) return;
    char *s = drealloc(ln->s, (size_t)cap, (size_t)cap);
    if (s) ln->s = s, ln->cap = cap;
}

static bool lines_reserve(doc_t *d, int need) {
    if (need <= d->cap) return true;
    int cap = d->cap ? d->cap : 64;
    while (cap < need) cap += cap / 2;
    line_t *l = drealloc(d->l, (size_t)d->cap * sizeof *l, (size_t)cap * sizeof *l);
    if (!l) return false;
    d->l = l, d->cap = cap;
    return true;
}

static bool insert_lines(doc_t *d, int at, int count) {
    if (!lines_reserve(d, d->n + count)) return false;
    memmove(&d->l[at + count], &d->l[at], (size_t)(d->n - at) * sizeof *d->l);
    for (int i = 0; i < count; i++) {
        line_t *ln = &d->l[at + i];
        memset(ln, 0, sizeof *ln);
        if (!line_reserve(ln, 0)) return false;
        ln->s[0] = 0;
    }
    d->n += count;
    return true;
}

static void remove_lines(doc_t *d, int at, int count) {
    for (int i = 0; i < count; i++) free(d->l[at + i].s);
    memmove(&d->l[at], &d->l[at + count], (size_t)(d->n - at - count) * sizeof *d->l);
    d->n -= count;
}

static void free_undo(undo_t *u) {
    while (u) {
        undo_t *n = u->next;
        free(u);
        u = n;
    }
}

doc_t *doc_new(void) {
    doc_t *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    if (!insert_lines(d, 0, 1)) {
        free(d);
        return NULL;
    }
    return d;
}

void doc_free(doc_t *d) {
    if (!d) return;
    for (int i = 0; i < d->n; i++) free(d->l[i].s);
    free(d->l);
    free_undo(d->undo);
    free_undo(d->redo);
    free(d);
}

/* ---- files ---- */

bool doc_load(doc_t *d, const char *path) {
    char file[128];
    if (!dos_encode(path,file,sizeof file)) return false;
    int f = open(file,O_RDONLY|O_BINARY);
    if (f < 0) return false;
    remove_lines(d, 0, d->n);
    if (!insert_lines(d, 0, 1)) { close(f); return false; }
    d->crlf = false;
    static char buf[4096];
    int n = 0;
    int cur = 0;                    /* the line being filled */
    bool ok = true;
    while (ok && (n = read(f,buf,sizeof buf)) > 0) {
        int i = 0;
        while (i < n && ok) {
            /* a run up to the next end of line goes in at once */
            int j = i;
            while (j < n && buf[j] != '\n' && buf[j] != '\r') j++;
            if (j > i) {
                line_t *ln = &d->l[cur];
                const int k = (int)(j - i);
                ok = line_reserve(ln, ln->len + k);
                if (ok) memcpy(ln->s + ln->len, buf + i, (size_t)k), ln->len += k, ln->s[ln->len] = 0;
            }
            if (j < n) {
                if (buf[j] == '\r') d->crlf = true;
                else line_fit(&d->l[cur]), ok = insert_lines(d, d->n, 1), cur = d->n - 1;
                j++;
            }
            i = j;
        }
        sys_poll();
    }
    line_fit(&d->l[cur]);
    close(f);
    if (n < 0) ok = false;
    strncpy(d->path, path, sizeof d->path - 1);
    d->modified = false;
    d->hl_valid = 0;
    free_undo(d->undo), free_undo(d->redo);
    d->undo = d->redo = NULL;
    return ok;
}

bool doc_save(doc_t *d, const char *path) {
    /* Do not truncate the original if the card fills up. */
    char tmp[FSX_PATH];
    int fd;
    if (fs_temp(path,tmp,"TMP",&fd)) return false;
    bool ok = true;
    for (int i=0; i<d->n && ok; ++i) {
        int len = d->l[i].len;
        if (len) ok = write(fd,d->l[i].s,len) == len;
        if (ok && i+1 < d->n) {
            int bytes = d->crlf ? 2 : 1;
            ok = write(fd,d->crlf ? "\r\n" : "\n",bytes) == bytes;
        }
        if ((i & 255) == 0) sys_poll();
    }
    if (close(fd)) ok = false;
    if (!ok || fs_publish(tmp,path)) {
        fs_unlink(tmp);
        return false;
    }
    if (path != d->path) strcpy(d->path,path);
    d->modified = false;
    return true;
}

/* ---- the primitives, without undo ---- */

static pos_t raw_insert(doc_t *d, pos_t at, const char *t, int n) {
    line_t *ln = &d->l[at.line];
    /* the part after the insertion point waits aside */
    const int tail_n = ln->len - at.col;
    char *tail = malloc((size_t)tail_n + 1);
    if (!tail) return at;
    memcpy(tail, ln->s + at.col, (size_t)tail_n);
    ln->len = at.col;
    int line = at.line;
    int start = 0;
    for (int i = 0; i <= n; i++) {
        if (i == n || t[i] == '\n') {
            ln = &d->l[line];
            const int k = i - start;
            if (line_reserve(ln, ln->len + k)) {
                memcpy(ln->s + ln->len, t + start, (size_t)k);
                ln->len += k;
                ln->s[ln->len] = 0;
            }
            if (i < n) {
                insert_lines(d, line + 1, 1);
                line++;
            }
            start = i + 1;
        }
    }
    ln = &d->l[line];
    const pos_t end = {line, ln->len};
    if (line_reserve(ln, ln->len + tail_n)) {
        memcpy(ln->s + ln->len, tail, (size_t)tail_n);
        ln->len += tail_n;
        ln->s[ln->len] = 0;
    }
    free(tail);
    if (d->hl_valid > at.line) d->hl_valid = at.line;
    return end;
}

static void raw_delete(doc_t *d, pos_t from, pos_t to) {
    line_t *a = &d->l[from.line];
    if (from.line == to.line) {
        memmove(a->s + from.col, a->s + to.col, (size_t)(a->len - to.col + 1));
        a->len -= to.col - from.col;
    } else {
        line_t *b = &d->l[to.line];
        const int keep = b->len - to.col;
        if (line_reserve(a, from.col + keep)) {
            memcpy(a->s + from.col, b->s + to.col, (size_t)keep);
            a->len = from.col + keep;
            a->s[a->len] = 0;
        }
        remove_lines(d, from.line + 1, to.line - from.line);
    }
    if (d->hl_valid > from.line) d->hl_valid = from.line;
}

/* ---- with undo ---- */

static void push(undo_t **stack, undo_t *u) {
    u->next = *stack;
    *stack = u;
}

static void trim_undo(doc_t *d) {
    int k = 0;
    for (undo_t *u = d->undo; u; u = u->next)
        if (++k == UNDO_MAX && u->next) {
            free_undo(u->next);
            u->next = NULL;
            break;
        }
}

static undo_t *record(doc_t *d, bool ins, pos_t from, pos_t to, const char *t, int n, bool typing) {
    if (!(typing && d->typing)) d->group++;
    d->typing = typing;
    undo_t *u = dmalloc(sizeof *u + (size_t)n);
    if (!u) return NULL;
    u->ins = ins, u->group = d->group, u->from = from, u->to = to, u->n = n;
    memcpy(u->text, t, (size_t)n);
    return u;
}

pos_t doc_insert(doc_t *d, pos_t at, const char *text, int n, bool typing) {
    if (n <= 0) return at;
    at = doc_clamp(d, at);
    const pos_t end = raw_insert(d, at, text, n);
    undo_t *u = record(d, true, at, end, text, n, typing);
    if (u) push(&d->undo, u), trim_undo(d);
    free_undo(d->redo);
    d->redo = NULL;
    d->modified = true;
    return end;
}

void doc_delete(doc_t *d, pos_t from, pos_t to, bool typing) {
    from = doc_clamp(d, from), to = doc_clamp(d, to);
    if (pos_cmp(from, to) > 0) {
        const pos_t t = from;
        from = to, to = t;
    }
    if (!pos_cmp(from, to)) return;
    int n;
    char *t = doc_text(d, from, to, &n);
    if (t) {
        undo_t *u = record(d, false, from, to, t, n, typing);
        if (u) push(&d->undo, u), trim_undo(d);
        free(t);
    }
    raw_delete(d, from, to);
    free_undo(d->redo);
    d->redo = NULL;
    d->modified = true;
}

char *doc_text(const doc_t *d, pos_t from, pos_t to, int *n) {
    int total = 0;
    for (int i = from.line; i <= to.line; i++) {
        const int a = i == from.line ? from.col : 0, b = i == to.line ? to.col : d->l[i].len;
        total += b - a + (i < to.line);
    }
    char *s = malloc((size_t)total + 1);
    if (!s) return NULL;
    int o = 0;
    for (int i = from.line; i <= to.line; i++) {
        const int a = i == from.line ? from.col : 0, b = i == to.line ? to.col : d->l[i].len;
        memcpy(s + o, d->l[i].s + a, (size_t)(b - a));
        o += b - a;
        if (i < to.line) s[o++] = '\n';
    }
    s[o] = 0;
    if (n) *n = o;
    return s;
}

void doc_break(doc_t *d) { d->typing = false; }

/* apply one record backwards (undo) or forwards (redo) */
static pos_t apply(doc_t *d, undo_t *u, bool forward) {
    const bool insert = u->ins == forward;
    if (insert) {
        raw_insert(d, u->from, u->text, u->n);
        return u->ins ? u->to : u->from;
    }
    raw_delete(d, u->from, u->to);
    return u->from;
}

static bool move(doc_t *d, undo_t **from, undo_t **to, bool forward, pos_t *at) {
    if (!*from) return false;
    const int g = (*from)->group;
    while (*from && (*from)->group == g) {
        undo_t *u = *from;
        *from = u->next;
        const pos_t p = apply(d, u, forward);
        if (at) *at = p;
        push(to, u);
    }
    d->modified = true;
    d->typing = false;
    return true;
}

bool doc_undo(doc_t *d, pos_t *at) { return move(d, &d->undo, &d->redo, false, at); }
bool doc_redo(doc_t *d, pos_t *at) { return move(d, &d->redo, &d->undo, true, at); }

/* ---- positions ---- */

int pos_cmp(pos_t a, pos_t b) { return a.line != b.line ? a.line - b.line : a.col - b.col; }

pos_t doc_clamp(const doc_t *d, pos_t p) {
    if (p.line < 0) p.line = 0, p.col = 0;
    if (p.line >= d->n) p.line = d->n - 1, p.col = d->l[d->n - 1].len;
    if (p.col < 0) p.col = 0;
    if (p.col > d->l[p.line].len) p.col = d->l[p.line].len;
    while (p.col > 0 && ((uint8_t)d->l[p.line].s[p.col] & 0xC0) == 0x80) p.col--;
    return p;
}

pos_t doc_left(const doc_t *d, pos_t p) {
    if (p.col > 0) {
        do p.col--;
        while (p.col > 0 && ((uint8_t)d->l[p.line].s[p.col] & 0xC0) == 0x80);
    } else if (p.line > 0) {
        p.line--;
        p.col = d->l[p.line].len;
    }
    return p;
}

pos_t doc_right(const doc_t *d, pos_t p) {
    if (p.col < d->l[p.line].len) {
        do p.col++;
        while (p.col < d->l[p.line].len && ((uint8_t)d->l[p.line].s[p.col] & 0xC0) == 0x80);
    } else if (p.line + 1 < d->n) {
        p.line++;
        p.col = 0;
    }
    return p;
}

int doc_vcol(const doc_t *d, int line, int col, int tab) {
    const char *s = d->l[line].s;
    int v = 0;
    for (int i = 0; i < col && s[i]; i++) {
        if (s[i] == '\t') v = (v / tab + 1) * tab;
        else if (((uint8_t)s[i] & 0xC0) != 0x80) v++;
    }
    return v;
}

int doc_col_at(const doc_t *d, int line, int vcol, int tab) {
    const char *s = d->l[line].s;
    const int len = d->l[line].len;
    int v = 0, i = 0;
    while (i < len) {
        int nv = s[i] == '\t' ? (v / tab + 1) * tab : v + 1;
        if (nv > vcol) break;
        v = nv;
        do i++;
        while (i < len && ((uint8_t)s[i] & 0xC0) == 0x80);
    }
    return i;
}
