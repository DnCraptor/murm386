/*
 * frank-dev — text: UTF-8, the system's encoding everywhere (files, names,
 * the screen API, the keyboard), and the two old Cyrillic code pages for
 * reading old files.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#define UTF8_BAD 0xFFFDu

/* The code point at *p, and *p moved past it; a malformed sequence gives
 * U+FFFD and moves one byte. 0 at the end of the string (*p stays). */
uint32_t utf8_next(const char **p);
/* the same within a buffer of known length: *i advances */
uint32_t utf8_next_n(const uint8_t *s, uint32_t n, uint32_t *i);
/* cp as UTF-8 into out (no terminator); returns 1..4 */
int utf8_put(uint32_t cp, char out[4]);
/* code points in a string */
int utf8_len(const char *s);
/* the byte offset of the n-th code point (or of the end) */
int utf8_offset(const char *s, int n);
/* copy at most max code points (and cap - 1 bytes) */
void utf8_copy(char *dst, int cap, const char *src, int max);
/* true when all of s[0..n) is well-formed UTF-8 */
int utf8_valid(const uint8_t *s, uint32_t n);

/* 8-bit code pages: the code point of byte b */
uint32_t cp866_to_uni(uint8_t b);
uint32_t cp1251_to_uni(uint8_t b);
