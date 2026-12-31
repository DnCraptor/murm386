/*
 * frank-dev — included before every Lua source (third_party/lua, unmodified):
 * Lua's C library calls become the run's (src/api/prog.h): files on the card
 * relative to the run's directory and closed when it ends, print on the
 * screen, the board's clock, exit() ending the run, no shell and no
 * environment. Lua 5.4's defaults otherwise: 64-bit integers, double floats.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef LUA_FRANK_H
#define LUA_FRANK_H

/* the C library's own headers first: what they declare stays as it is */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "api/prog.h"

#undef FILE
#define FILE PFILE
#undef stdin
#undef stdout
#undef stderr
#define stdin (pf_stdin())
#define stdout (pf_stdout())
#define stderr (pf_stderr())
#undef getc
#undef putc
#undef ferror
#undef feof
#undef clearerr
#define fopen pf_open
#define freopen pf_reopen
#define fclose pf_close
#define fread pf_read
#define fwrite pf_write
#define getc pf_getc
#define fgetc pf_getc
#define ungetc pf_ungetc
#define fgets pf_gets
#define putc pf_putc
#define fputc pf_putc
#define fputs pf_puts
#define fseek pf_seek
#define ftell pf_tell
#define fflush pf_flush
#define feof pf_eof
#define ferror pf_error
#define clearerr pf_clearerr
#define fprintf pf_printf
#define vfprintf pf_vprintf
#define setvbuf(f, b, m, s) (0)
#define tmpfile() ((PFILE *)0)
#define tmpnam(b) ((char *)0)
#define remove pf_remove
#define rename pf_rename

/* the clock: seconds of the board's RTC (local time), milliseconds for clock() */
#define time(t) ((time_t)pf_time((long long *)(t)))
#define clock() ((clock_t)pf_clock())
#undef CLOCKS_PER_SEC
#define CLOCKS_PER_SEC 1000

/* no environment, no shell; exit() and abort() end the run */
#define getenv(n) ((char *)0)
#define system(c) (0)
#define exit(c) prog_exit(c)
#define abort() prog_exit(-2)

/* require() looks next to the script, then in /frankdev/lua */
#define LUA_PATH_DEFAULT "./?.lua;./?/init.lua;/frankdev/lua/?.lua;/frankdev/lua/?/init.lua"
#define LUA_CPATH_DEFAULT ""

#endif
