/* SPDX-License-Identifier: GPL-3.0-or-later
 * Frank DEV Commander, the command FDC of the native shell. */
#ifndef FDC_H
#define FDC_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct fdc_regs { uint16_t ax, bx, cx, dx, si, di, ds, es; bool carry; };

/* (fcom.c packs its structures: no gaps in this one) */
struct fdc_shell {
    void *context;
    uint32_t psp;
    void (*print)(void *context, const char *text);
    void (*interrupt)(void *context, int number, struct fdc_regs *regs);
};

bool fdc_possible(void);                /* there is memory for it */
int fdc_command(const struct fdc_shell *shell);

#ifdef __cplusplus
}
#endif
#endif
