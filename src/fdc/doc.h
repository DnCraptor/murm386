/*
 * frank-dev — a text document: lines of UTF-8, edited by two primitives
 * (insert, delete) that undo and redo record.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A position is a line and a byte offset in it (always on a character's
 * first byte). Text passed in and out may hold '\n': it splits or joins lines.
 * Memory comes from the heap (PSRAM for big files).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int line, col;          /* col: a byte offset */
} pos_t;

typedef struct {
    char *s;
    int len, cap;
    uint8_t hl;             /* the highlighter's state at the line's start (valid below hl_valid) */
} line_t;

typedef struct undo_s undo_t;

typedef struct {
    line_t *l;
    int n, cap;
    char path[384];         /* UTF-8, "" for an unnamed one */
    bool modified, crlf;
    int hl_valid;           /* lines [0, hl_valid] have their start state computed */
    undo_t *undo, *redo;    /* stacks */
    int group;              /* edits with the same group undo together */
    bool typing;            /* the last edit was typing: the next joins its group */
} doc_t;

doc_t *doc_new(void);
void doc_free(doc_t *d);
/* false: no such file or no memory (the document stays empty) */
bool doc_load(doc_t *d, const char *path);
bool doc_save(doc_t *d, const char *path);

static inline int doc_lines(const doc_t *d) { return d->n; }
static inline const char *doc_line(const doc_t *d, int i) { return d->l[i].s; }
static inline int doc_len(const doc_t *d, int i) { return d->l[i].len; }

/* the primitives; typing=true lets consecutive typed characters undo together */
pos_t doc_insert(doc_t *d, pos_t at, const char *text, int n, bool typing);
void doc_delete(doc_t *d, pos_t from, pos_t to, bool typing);
/* the text between two positions, '\n' between lines; malloc'd, *n its length */
char *doc_text(const doc_t *d, pos_t from, pos_t to, int *n);
/* end the current undo group (after a cursor move, a command) */
void doc_break(doc_t *d);
/* false when there is nothing to undo / redo; *at: where the change was */
bool doc_undo(doc_t *d, pos_t *at);
bool doc_redo(doc_t *d, pos_t *at);

/* positions */
int pos_cmp(pos_t a, pos_t b);
pos_t doc_clamp(const doc_t *d, pos_t p);
/* one character left / right (to the line before or after at the ends) */
pos_t doc_left(const doc_t *d, pos_t p);
pos_t doc_right(const doc_t *d, pos_t p);
/* display columns: tabs expand to tab stops, a character is one column */
int doc_vcol(const doc_t *d, int line, int col, int tab);
int doc_col_at(const doc_t *d, int line, int vcol, int tab);
