/*
 * frank-dev — keys: key records adapted for DOS BIOS input.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A key's code is the Unicode character it types or one of KEY_* below, which
 * lie above Unicode. Enter, Esc, Tab and Backspace have their ASCII codes.
 * With Ctrl or Alt held a letter key keeps its US letter (lower case) and the
 * modifier says the rest: Ctrl+S is {'s', KMOD_CTRL} in either layout.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define KEY_BS     0x08
#define KEY_TAB    0x09
#define KEY_ENTER  0x0D
#define KEY_ESC    0x1B
enum {
    KEY_UP = 0x110000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN,
    KEY_INS, KEY_DEL, KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8,
    KEY_F9, KEY_F10, KEY_F11, KEY_F12, KEY_BREAK, KEY_PRTSC,
    KEY_CLICK, KEY_DOUBLE, KEY_RCLICK,      /* the mouse, at x, y */
};
/* a character key (not a function or cursor key, not a control code) */
#define KEY_IS_CHAR(c) ((c) >= 0x20 && (c) < 0x110000)

#define KMOD_SHIFT 0x01
#define KMOD_CTRL  0x02
#define KMOD_ALT   0x04
#define KMOD_GUI   0x08     /* the Windows / Command key */

typedef struct {
    uint32_t code;
    uint8_t mods;
    uint8_t hid;     /* the HID usage, 0 for a key typed from the console */
    uint8_t x, y;    /* of the mouse */
} kbd_key_t;

bool kbd_get(kbd_key_t *k);
int kbd_mods(void);             /* KMOD_... that are held now */
