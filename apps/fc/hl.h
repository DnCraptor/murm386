/*
 * frank-dev — syntax highlighting: a line's characters as classes, from the
 * state at its start (inside a block comment or not).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

typedef enum {
    HL_TEXT, HL_KEYWORD, HL_TYPE, HL_PREPROC, HL_COMMENT, HL_STRING, HL_NUMBER, HL_API, HL_COUNT
} hl_class_t;

/* LANG_EXT + n: the n-th language of languages.ini (lang.h) */
typedef enum { LANG_NONE, LANG_C, LANG_LUA, LANG_EXT = 16 } hl_lang_t;

hl_lang_t hl_lang_of(const char *path);
/* classes into cls[0..len) (one per byte); returns the state at the line's end */
uint8_t hl_line(hl_lang_t lang, const char *s, int len, uint8_t state, uint8_t *cls);
/* only the state at the end (cheaper: the lines above the screen) */
uint8_t hl_scan(hl_lang_t lang, const char *s, int len, uint8_t state);
