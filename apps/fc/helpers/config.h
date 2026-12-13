/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <fk.h>
#define LUA_PATH_DEFAULT "./?.lua;./?/init.lua;/frankdev/lua/?.lua;/frankdev/lua/?/init.lua"
#define LUA_CPATH_DEFAULT ""
#define tmpfile() ((FILE *)0)
#define tmpnam(b) ((char *)0)
#define freopen(p,m,f) ((FILE *)0)
#define L_tmpnam 128
#define lua_getlocaledecpoint() '.'
#define FRANK_PSRAM_BSS
#define l_signalT int
#define DBL_MAX_10_EXP __DBL_MAX_10_EXP__
void clearerr(FILE *);
void abort(void) __attribute__((noreturn));
#include <setjmp.h>
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
int setjmp(jmp_buf env) __attribute__((returns_twice));
