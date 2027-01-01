/*
 * frank-dev — the languages on the card (/frankdev/lang/languages.ini): an
 * interpreter is a program (.elf) there, run with the script as its argument,
 * so a language is added without a new firmware.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdbool.h>

#define LANG_MAX 32
#define LANG_KW_MAX 400

typedef struct {
    const char *id;         /* the section: the command (python, basic) */
    const char *name;       /* MicroPython 1.24 */
    const char *elf;        /* /frankdev/lang/micropython.elf */
    const char *ext;        /* ".py .pyw" */
    unsigned stack_kb;      /* > 64: a stack in PSRAM */
    bool repl;              /* the command alone starts it with no script */
    /* "output = c": the elf translates (SCRIPT OUT.c) and TinyCC runs the C
     * with cflags before it (Pascal: p2c) */
    bool to_c;
    bool gcc;               /* "build = gcc": the firmware's gcc makes the program (assembly) */
    const char *cflags;
    /* the IDE's highlighting */
    bool nocase;            /* keywords in any case (BASIC, Pascal) */
    const char *line[2];    /* line comments: "#", "--", "REM" (a word) */
    const char *bopen[2], *bclose[2];   /* block comments: "(*" "*)", "{" "}" */
    const char *quotes;     /* the string quotes: "\"'" */
    const char *kw[LANG_KW_MAX];
    int nkw;
} lang_t;


void lang_init(char drive);
void lang_done(void);
const char *lang_dir(void);
const lang_t *lang_get(int index);
int lang_index(const lang_t *l);
const lang_t *lang_by_path(const char *path);
const lang_t *lang_by_cmd(const char *cmd);
