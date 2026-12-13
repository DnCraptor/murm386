# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the pinned firmware Lua driver and bindings for the public FRANK API."""
from pathlib import Path
import sys

src = Path(sys.argv[1]) / "src"
work = Path(sys.argv[2])
work.mkdir(parents=True, exist_ok=True)

# Keep upstream REPL, script arguments, traceback, and bindings. Replace
# the firmware heap and private export table with public FRANK calls.
main = (src/"lua/lua_run.c").read_text(encoding="utf8")
main = main[:main.index("int lua_run(")]
for h in ["lua_run.h", "api/prog.h", "cc/cc.h"]:
    main = main.replace('#include "'+h+'"', '')
main = main.replace("heap_free(&prog_heap, ", "free(").replace("heap_realloc(&prog_heap, ", "realloc(")
main = main.replace("prog_service();", "fk_yield();")
for name in ["stdin", "stdout", "stderr"]:
    main = main.replace("pf_"+name+"()", name)
main = main.replace("pf_printf(", "fprintf(").replace("pf_gets(", "fgets(")
main = main.replace("static int lua_main(", "int lua_main(")
(work/"driver.c").write_text(main, encoding="utf8")
fk = (src/"lua/lfk.c").read_text(encoding="utf8")
fk = fk.replace('#include "frank/psram.h"', '').replace('#include "api/prog.h"', '')
fk = fk.replace("heap_free(&prog_heap, ", "free(")
fk = fk.replace("fn(const char *name)", "fn(lua_State *L, const char *name)")
fk = fk.replace("exports_lookup(name);", 'fk_sym(name);\n    if (!p) luaL_error(L,"Unavailable in Murm386: %s",name);')
fk = fk.replace("((type)fn(name))", "((type)fn(L,name))")
fk = fk.replace("net_err(void)", "net_err(lua_State *L)").replace("net_err()", "net_err(L)")
fk = fk.replace("screen_wh(", "screen_wh(L, ").replace("screen_wh(L, int", "screen_wh(lua_State *L, int")
(work/"bindings.c").write_text(fk, encoding="utf8")
