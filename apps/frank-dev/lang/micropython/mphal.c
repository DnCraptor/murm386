/*
 * frank-dev — MicroPython's console: the screen through the C library's
 * stdout (UTF-8, VT100's escapes, which readline uses to move about), and
 * the keys as a terminal sends them (the cursor keys as ESC [ A...).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/stream.h"

static unsigned char kq[16];
static int kq_r, kq_w;

static void kq_put(const char *s) {
    while (*s) {
        kq[kq_w] = (unsigned char)*s++;
        kq_w = (kq_w + 1) % (int)sizeof kq;
    }
}

/* a key as the bytes a terminal sends */
static void key_bytes(const fk_key_t *k) {
    const unsigned c = k->code;
    switch (c) {
        case FK_KEY_UP: kq_put("\x1b[A"); return;
        case FK_KEY_DOWN: kq_put("\x1b[B"); return;
        case FK_KEY_RIGHT: kq_put("\x1b[C"); return;
        case FK_KEY_LEFT: kq_put("\x1b[D"); return;
        case FK_KEY_HOME: kq_put("\x1b[H"); return;
        case FK_KEY_END: kq_put("\x1b[F"); return;
        case FK_KEY_DEL: kq_put("\x1b[3~"); return;
        case FK_KEY_BS: kq_put("\x7f"); return;
        default: break;
    }
    if (c >= 0x110000) return;
    char u[5] = {0};
    if ((k->mods & FK_MOD_CTRL) && c >= 'a' && c <= 'z') u[0] = (char)(c - 'a' + 1);   /* Ctrl+A.. (readline's) */
    else if (c < 0x80) u[0] = (char)c;
    else if (c < 0x800) u[0] = (char)(0xC0 | c >> 6), u[1] = (char)(0x80 | (c & 0x3F));
    else u[0] = (char)(0xE0 | c >> 12), u[1] = (char)(0x80 | ((c >> 6) & 0x3F)), u[2] = (char)(0x80 | (c & 0x3F));
    kq_put(u);
}

int mp_hal_stdin_rx_chr(void) {
    while (kq_r == kq_w) {
        fk_key_t k;
        fflush(stdout);
        fk_key_wait(&k);
        key_bytes(&k);
    }
    const int c = kq[kq_r];
    kq_r = (kq_r + 1) % (int)sizeof kq;
    return c;
}

mp_uint_t mp_hal_stdout_tx_strn(const char *str, size_t len) {
    fwrite(str, 1, len, stdout);
    return len;
}

uintptr_t mp_hal_stdio_poll(uintptr_t poll_flags) {
    uintptr_t r = 0;
    if (poll_flags & MP_STREAM_POLL_RD) {
        fk_key_t k;
        if (kq_r == kq_w && fk_key_get(&k)) key_bytes(&k);
        if (kq_r != kq_w) r |= MP_STREAM_POLL_RD;
    }
    if (poll_flags & MP_STREAM_POLL_WR) r |= MP_STREAM_POLL_WR;
    return r;
}

uint64_t mp_hal_time_ns(void) {
    return (uint64_t)fk_time_us() * 1000;
}

/* from the VM every 256 jumps and calls: the board serviced, Ctrl+C seen */
void frank_vm_hook(void) {
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (now < next) return;
    next = now + 10000;
    fk_yield();
    if (fk_break_requested()) mp_sched_keyboard_interrupt();
}
