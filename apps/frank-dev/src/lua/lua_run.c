/*
 * frank-dev — Lua as a program (see lua_run.h): a state on the run's heap
 * (PSRAM), the standard libraries on the run's files and console
 * (lua_frank.h), fk (lfk.c), and a count hook that keeps the board alive
 * and lets Ctrl+C stop a loop that never calls the firmware.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "lua_run.h"

#include <stdio.h>
#include <string.h>

#include "api/prog.h"
#include "cc/cc.h"
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

int luaopen_fk(lua_State *L);

static char last_error[1024];
const char *lua_last_error(void) { return last_error; }

static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    (void)ud, (void)osize;
    if (nsize == 0) {
        heap_free(&prog_heap, ptr);
        return NULL;
    }
    return heap_realloc(&prog_heap, ptr, nsize);
}

/* every 2000 instructions: the watchdog, the keys, the console; Ctrl+C ends the run */
static void hook(lua_State *L, lua_Debug *ar) {
    (void)L, (void)ar;
    prog_service();
}

static int traceback(lua_State *L) {
    const char *msg = lua_tostring(L, 1);
    if (!msg) msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    luaL_traceback(L, L, msg, 1);
    return 1;
}

static void keep_error(lua_State *L) {
    const char *m = lua_tostring(L, -1);
    snprintf(last_error, sizeof last_error, "%s", m ? m : "(no message)");
}

static lua_State *new_state(void) {
    lua_State *L = lua_newstate(l_alloc, NULL);
    if (!L) return NULL;
    luaL_openlibs(L);
    luaL_requiref(L, "fk", luaopen_fk, 1);
    lua_pop(L, 1);
    lua_sethook(L, hook, LUA_MASKCOUNT, 2000);
    return L;
}

/* a chunk with the traceback handler; results left on the stack */
static int call(lua_State *L, int nargs, int nres) {
    const int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, base);
    const int r = lua_pcall(L, nargs, nres, base);
    lua_remove(L, base);
    return r;
}

static void repl(lua_State *L) {
    pf_printf(pf_stdout(), "%s  (Ctrl+Z or exit() leaves; =expr prints)\n", LUA_COPYRIGHT);
    char line[512];
    for (;;) {
        pf_printf(pf_stdout(), "> ");
        if (!pf_gets(line, sizeof line, pf_stdin())) break;
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (!strcmp(line, "exit") || !strcmp(line, "exit()")) break;
        const char *src = line[0] == '=' ? line + 1 : line;
        /* first as an expression, then as a statement (lua.c does the same) */
        lua_pushfstring(L, "return %s;", src);
        int r = luaL_loadbuffer(L, lua_tostring(L, -1), strlen(lua_tostring(L, -1)), "=stdin");
        lua_remove(L, -2);
        if (r != LUA_OK) {
            lua_pop(L, 1);
            r = luaL_loadbuffer(L, src, strlen(src), "=stdin");
        }
        if (r == LUA_OK) r = call(L, 0, LUA_MULTRET);
        if (r != LUA_OK) {
            pf_printf(pf_stderr(), "%s\n", lua_tostring(L, -1));
            lua_settop(L, 0);
            continue;
        }
        const int k = lua_gettop(L);
        if (k > 0) {                           /* the results, as print() would */
            luaL_checkstack(L, LUA_MINSTACK, "too many results");
            lua_getglobal(L, "print");
            lua_insert(L, 1);
            if (lua_pcall(L, k, 0, 0) != LUA_OK) pf_printf(pf_stderr(), "%s\n", lua_tostring(L, -1));
        }
        lua_settop(L, 0);
    }
}

static int lua_main(int argc, char **argv) {
    lua_State *L = new_state();
    if (!L) {
        pf_printf(pf_stderr(), "lua: not enough memory\n");
        return 1;
    }
    if (argc < 1) {
        repl(L);
        lua_close(L);
        return 0;
    }
    /* arg[0] the script, arg[1..] its arguments, and ... too */
    lua_createtable(L, argc, 1);
    for (int i = 0; i < argc; i++) {
        lua_pushstring(L, argv[i]);
        lua_rawseti(L, -2, i);
    }
    lua_setglobal(L, "arg");
    int r = luaL_loadfile(L, argv[0]);
    if (r == LUA_OK) {
        for (int i = 1; i < argc; i++) lua_pushstring(L, argv[i]);
        r = call(L, argc - 1, 0);
    }
    if (r != LUA_OK) {
        keep_error(L);
        pf_printf(pf_stderr(), "%s\n", last_error);
        lua_close(L);
        return 1;
    }
    lua_close(L);
    return 0;
}

int lua_run(const char *cwd, int argc, char **argv) {
    last_error[0] = 0;
    return cc_run_native(cwd, lua_main, argc, argv);
}

/* ---- the Lua player: a script and its modules from memory ---- */

static const lua_chunk_t *chunks;
static int nchunks;

/* package.preload's loader of module k (upvalue 1) */
static int preload_loader(lua_State *L) {
    const lua_chunk_t *c = &chunks[lua_tointeger(L, lua_upvalueindex(1))];
    lua_pushfstring(L, "@%s", c->file);
    const int r = luaL_loadbuffer(L, c->text, c->size, lua_tostring(L, -1));
    lua_remove(L, -2);
    if (r != LUA_OK) return lua_error(L);
    lua_pushvalue(L, 1);                     /* the module's name, as require gives it */
    lua_call(L, 1, 1);
    return 1;
}

static int chunks_main(int argc, char **argv) {
    (void)argc, (void)argv;
    lua_State *L = new_state();
    if (!L) {
        pf_printf(pf_stderr(), "lua: not enough memory\n");
        return 1;
    }
    lua_getfield(L, LUA_REGISTRYINDEX, LUA_PRELOAD_TABLE);
    for (int k = 1; k < nchunks; k++) {
        lua_pushinteger(L, k);
        lua_pushcclosure(L, preload_loader, 1);
        lua_setfield(L, -2, chunks[k].name);
    }
    lua_pop(L, 1);
    lua_createtable(L, 0, 1);
    lua_pushstring(L, chunks[0].name);
    lua_rawseti(L, -2, 0);
    lua_setglobal(L, "arg");
    lua_pushfstring(L, "@%s", chunks[0].file);
    int r = luaL_loadbuffer(L, chunks[0].text, chunks[0].size, lua_tostring(L, -1));
    lua_remove(L, -2);
    if (r == LUA_OK) r = call(L, 0, 0);
    if (r != LUA_OK) {
        keep_error(L);
        pf_printf(pf_stderr(), "%s\n", last_error);
        lua_close(L);
        return 1;
    }
    lua_close(L);
    return 0;
}

int lua_run_chunks(const char *cwd, const lua_chunk_t *c, int n) {
    last_error[0] = 0;
    chunks = c, nchunks = n;
    char *argv[2] = {(char *)c[0].name, NULL};
    return cc_run_native(cwd, chunks_main, 1, argv);
}

static int check_main(int argc, char **argv) {
    (void)argc;
    lua_State *L = lua_newstate(l_alloc, NULL);
    if (!L) return 1;
    const int r = luaL_loadfile(L, argv[0]);
    if (r != LUA_OK) keep_error(L);
    lua_close(L);
    return r == LUA_OK ? 0 : 1;
}

int lua_check(const char *cwd, const char *path) {
    last_error[0] = 0;
    char *argv[2] = {(char *)path, NULL};
    return cc_run_native(cwd, check_main, 1, argv);
}
