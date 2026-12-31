/*
 * frank-dev — Lua 5.4 (third_party/lua) with <fk.h> as the table fk.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

/* Run a script with args (argv[0] the script; argc 0: the interactive prompt)
 * as a program: its memory, files and screen given back at the end, Ctrl+C
 * stops it. Returns 0, the script's os.exit() code, or 1 after an error,
 * whose message ("file:line: text", then a traceback) lua_last_error() has. */
int lua_run(const char *cwd, int argc, char **argv);
/* Compile without running: 0, or 1 with the message in lua_last_error() */
int lua_check(const char *cwd, const char *path);
const char *lua_last_error(void);

/* A script or a module in memory (the Lua player, src/player) */
typedef struct {
    const char *name;       /* the script's file ("tetris.lua"), a module's require name ("game.board") */
    const char *file;       /* as messages name it: "tetris.lua", "game/board.lua" */
    const char *text;
    unsigned size;
} lua_chunk_t;
/* chunks[0] run as lua_run runs a script; chunks[1..n-1] are what require
 * finds first (package.preload), the card after them. The same return. */
int lua_run_chunks(const char *cwd, const lua_chunk_t *chunks, int n);
