/*
 * frank-dev — syntax highlighting (see hl.h): C (and its preprocessor) and Lua.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "hl.h"

#include <string.h>
#include "fs.h"

#include "lang.h"

#define ST_NORMAL 0
#define ST_COMMENT 1     /* inside C's block comment, or Lua's --[[ ]] */
#define ST_LSTRING 2     /* inside Lua's long string [[ ]] */

static const char *const c_kw[] = {
    "auto", "break", "case", "const", "continue", "default", "do", "else", "enum", "extern", "for", "goto",
    "if", "inline", "register", "restrict", "return", "sizeof", "static", "struct", "switch", "typedef",
    "union", "volatile", "while", "_Alignas", "_Alignof", "_Static_assert", "NULL", "true", "false", NULL};
static const char *const c_types[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "_Bool", "bool",
    "size_t", "int8_t", "uint8_t", "int16_t", "uint16_t", "int32_t", "uint32_t", "int64_t", "uint64_t",
    "intptr_t", "uintptr_t", "FILE", "time_t", "clock_t", NULL};
static const char *const lua_kw[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local",
    "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", NULL};

hl_lang_t hl_lang_of(const char *path) {
    const char *d = last_dot(path);
    if (!d) return LANG_NONE;
    if (!strcasecmp(d, ".c") || !strcasecmp(d, ".h")) return LANG_C;
    if (!strcasecmp(d, ".lua")) return LANG_LUA;
    const lang_t *l = lang_by_path(path);
    if (l) return (hl_lang_t)(LANG_EXT + lang_index(l));
    return LANG_NONE;
}

static int is_id(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

static int in_list(const char *const *list, const char *s, int n) {
    for (; *list; list++)
        if ((int)strlen(*list) == n && !strncmp(*list, s, (size_t)n)) return 1;
    return 0;
}

static void mark(uint8_t *cls, int a, int b, hl_class_t c) {
    if (cls)
        for (int i = a; i < b; i++) cls[i] = (uint8_t)c;
}

static uint8_t hl_c(const char *s, int len, uint8_t st, uint8_t *cls) {
    int i = 0;
    /* a preprocessor line (its leading blanks allowed), coloured to the end or a comment */
    int first = 0;
    while (first < len && (s[first] == ' ' || s[first] == '\t')) first++;
    const int pp = st == ST_NORMAL && first < len && s[first] == '#';
    mark(cls, 0, len, pp ? HL_PREPROC : HL_TEXT);
    while (i < len) {
        if (st == ST_COMMENT) {
            const int a = i;
            while (i < len && !(s[i] == '*' && i + 1 < len && s[i + 1] == '/')) i++;
            if (i < len) i += 2, st = ST_NORMAL;
            mark(cls, a, i, HL_COMMENT);
            continue;
        }
        const char c = s[i];
        if (c == '/' && i + 1 < len && s[i + 1] == '/') {
            mark(cls, i, len, HL_COMMENT);
            return ST_NORMAL;
        }
        if (c == '/' && i + 1 < len && s[i + 1] == '*') {
            mark(cls, i, i + 2, HL_COMMENT);
            i += 2;
            st = ST_COMMENT;
            continue;
        }
        if (pp) {
            /* inside #include <...> and "..." the preprocessor colour stays */
            i++;
            continue;
        }
        if (c == '"' || c == '\'') {
            const int a = i++;
            while (i < len && s[i] != c) i += s[i] == '\\' ? 2 : 1;
            if (i < len) i++;
            if (i > len) i = len;
            mark(cls, a, i, HL_STRING);
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < len && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            const int a = i;
            while (i < len && (is_id(s[i]) || s[i] == '.')) i++;
            mark(cls, a, i, HL_NUMBER);
            continue;
        }
        if (is_id(c)) {
            const int a = i;
            while (i < len && is_id(s[i])) i++;
            const int n = i - a;
            if (in_list(c_kw, s + a, n)) mark(cls, a, i, HL_KEYWORD);
            else if (in_list(c_types, s + a, n)) mark(cls, a, i, HL_TYPE);
            else if ((n > 3 && !strncmp(s + a, "fk_", 3)) || (n > 3 && !strncmp(s + a, "FK_", 3))) mark(cls, a, i, HL_API);
            continue;
        }
        i++;
    }
    return st;
}

static uint8_t hl_lua(const char *s, int len, uint8_t st, uint8_t *cls) {
    int i = 0;
    mark(cls, 0, len, HL_TEXT);
    while (i < len) {
        if (st == ST_COMMENT || st == ST_LSTRING) {
            const int a = i;
            while (i < len && !(s[i] == ']' && i + 1 < len && s[i + 1] == ']')) i++;
            const hl_class_t k = st == ST_COMMENT ? HL_COMMENT : HL_STRING;
            if (i < len) i += 2, st = ST_NORMAL;
            mark(cls, a, i, k);
            continue;
        }
        const char c = s[i];
        if (c == '[' && i + 1 < len && s[i + 1] == '[') {
            mark(cls, i, i + 2, HL_STRING);
            i += 2;
            st = ST_LSTRING;
            continue;
        }
        if (c == '-' && i + 1 < len && s[i + 1] == '-') {
            if (i + 3 < len && s[i + 2] == '[' && s[i + 3] == '[') {
                mark(cls, i, i + 4, HL_COMMENT);
                i += 4;
                st = ST_COMMENT;
                continue;
            }
            mark(cls, i, len, HL_COMMENT);
            return ST_NORMAL;
        }
        if (c == '"' || c == '\'') {
            const int a = i++;
            while (i < len && s[i] != c) i += s[i] == '\\' ? 2 : 1;
            if (i < len) i++;
            if (i > len) i = len;
            mark(cls, a, i, HL_STRING);
            continue;
        }
        if (c >= '0' && c <= '9') {
            const int a = i;
            while (i < len && (is_id(s[i]) || s[i] == '.')) i++;
            mark(cls, a, i, HL_NUMBER);
            continue;
        }
        if (is_id(c)) {
            const int a = i;
            while (i < len && is_id(s[i])) i++;
            if (in_list(lua_kw, s + a, i - a)) mark(cls, a, i, HL_KEYWORD);
            else if (i - a > 3 && !strncmp(s + a, "fk.", 3)) mark(cls, a, i, HL_API);
            continue;
        }
        i++;
    }
    return st;
}

/* a language from languages.ini: its keywords, comments and quotes */
static int starts(const char *s, int i, int len, const char *m) {
    const int n = (int)strlen(m);
    return i + n <= len && !strncmp(s + i, m, (size_t)n);
}

static uint8_t hl_ext(const lang_t *l, const char *s, int len, uint8_t st, uint8_t *cls) {
    int i = 0;
    mark(cls, 0, len, HL_TEXT);
    while (i < len) {
        if (st >= 1 && st <= 2 && l->bclose[st - 1]) {     /* inside block comment st-1 */
            const char *e = l->bclose[st - 1];
            const int a = i;
            while (i < len && !starts(s, i, len, e)) i++;
            if (i < len) i += (int)strlen(e), st = ST_NORMAL;
            mark(cls, a, i, HL_COMMENT);
            continue;
        }
        st = ST_NORMAL;
        const char c = s[i];
        int blk = -1;
        for (int k = 0; k < 2 && blk < 0; k++)
            if (l->bopen[k] && starts(s, i, len, l->bopen[k])) blk = k;
        if (blk >= 0) {
            const int n = (int)strlen(l->bopen[blk]);
            mark(cls, i, i + n, HL_COMMENT);
            i += n;
            st = (uint8_t)(1 + blk);
            continue;
        }
        int lc = 0;
        for (int k = 0; k < 2 && !lc; k++) {
            const char *m = l->line[k];
            const int n = m ? (int)strlen(m) : 0;
            if (!n || i + n > len) continue;
            if (is_id(m[0])) {      /* a word (REM): only as a word, in any case where case is blind */
                if ((l->nocase ? strncasecmp(s + i, m, (size_t)n) : strncmp(s + i, m, (size_t)n)) ||
                    (i > 0 && is_id(s[i - 1])) || (i + n < len && is_id(s[i + n])))
                    continue;
            } else if (strncmp(s + i, m, (size_t)n)) {
                continue;
            }
            lc = 1;
        }
        if (lc) {
            mark(cls, i, len, HL_COMMENT);
            return ST_NORMAL;
        }
        if (l->quotes && strchr(l->quotes, c) && c) {
            const int a = i++;
            while (i < len && s[i] != c) i += s[i] == '\\' && c != '\'' ? 2 : 1;
            if (i < len) i++;
            if (i > len) i = len;
            mark(cls, a, i, HL_STRING);
            continue;
        }
        if ((c >= '0' && c <= '9') && !(i > 0 && is_id(s[i - 1]))) {
            const int a = i;
            while (i < len && (is_id(s[i]) || s[i] == '.')) i++;
            mark(cls, a, i, HL_NUMBER);
            continue;
        }
        if (is_id(c)) {
            const int a = i;
            while (i < len && is_id(s[i])) i++;
            const int n = i - a;
            if (n >= 2 && (s[a] == 'f' || s[a] == 'F') && (s[a + 1] == 'k' || s[a + 1] == 'K') &&
                (n == 2 || s[a + 2] == '_')) {             /* fk, fk_..., fk.gfx.line */
                while (i < len && s[i] == '.' && i + 1 < len && is_id(s[i + 1]))
                    for (i++; i < len && is_id(s[i]); i++) {}
                mark(cls, a, i, HL_API);
                continue;
            }
            for (int k = 0; k < l->nkw; k++)
                if ((int)strlen(l->kw[k]) == n && (l->nocase ? !strncasecmp(l->kw[k], s + a, (size_t)n) : !strncmp(l->kw[k], s + a, (size_t)n))) {
                    mark(cls, a, i, HL_KEYWORD);
                    break;
                }
            continue;
        }
        i++;
    }
    return st;
}

uint8_t hl_line(hl_lang_t lang, const char *s, int len, uint8_t state, uint8_t *cls) {
    if (lang >= LANG_EXT) {
        const lang_t *l = lang_get(lang - LANG_EXT);
        if (l) return hl_ext(l, s, len, state, cls);
    }
    switch (lang) {
        case LANG_C: return hl_c(s, len, state, cls);
        case LANG_LUA: return hl_lua(s, len, state, cls);
        default:
            mark(cls, 0, len, HL_TEXT);
            return ST_NORMAL;
    }
}

uint8_t hl_scan(hl_lang_t lang, const char *s, int len, uint8_t state) { return hl_line(lang, s, len, state, NULL); }
