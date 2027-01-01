/*
 * frank-dev — p2c on the board: "p2c.elf PROGRAM.pas OUT.c", as languages.ini's
 * "output = c" runs a translator; Turbo Pascal's dialect, quietly, its
 * configuration (p2crc, turbo.imp) from /frankdev/lang/pascal.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#undef main     /* (p2c's own main is p2c_main: build.sh) */

int p2c_main(int argc, char **argv);

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("p2c.elf PROGRAM.pas OUT.c: Turbo Pascal into C (p2c 2.02.1)\n");
        return 1;
    }
    char *v[] = {"p2c", "-q", "-LTURBO", "-H", "/frankdev/lang/pascal", argv[1], "-o", argv[2], NULL};
    return p2c_main(8, v);
}
