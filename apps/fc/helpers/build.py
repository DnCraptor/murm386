# SPDX-License-Identifier: GPL-3.0-or-later
"""Build standalone ARM FRANK companions from a local frank-dev v1.00 tree."""
import argparse
from pathlib import Path
import subprocess
import tempfile

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("frank", type=Path)
cli.add_argument("--cc", default="arm-none-eabi-gcc")
cli.add_argument("--out", type=Path)
args = cli.parse_args()
here = Path(__file__).resolve().parent
third = args.frank.resolve() / "third_party"
src = third.parent / "src"
compiled = here.parents[1] / "compiled"
out = args.out.resolve() if args.out else compiled
out.mkdir(parents=True, exist_ok=True)
cc = [args.cc, "-mcpu=cortex-m33", "-mthumb", "-mfloat-abi=softfp", "-mfpu=fpv5-sp-d16",
      "-Os", "-ffreestanding", "-fno-builtin", "-fno-common", "-fno-short-enums",
      "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-pic",
      "-I"+str(compiled / "INCLUDE")]

def build(name, files, flags):
    subprocess.run([*cc, *flags, "-nostdlib", "-Wl,-r", *files,
                    "-o", str(out / (name+".elf"))], cwd=work, check=True)

with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    lua = third / "lua"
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
    main += "\nint main(int argc, char **argv) { return lua_main(argc-1,argv+1); }\n"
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
    build("fdlua", [*sorted(lua.glob("*.c")), "bindings.c", "driver.c", src/"util/text.c", third/"cjson/cJSON.c"],
          ["-I"+str(lua), "-I"+str(src), "-I"+str(here), "-include", here/"config.h"])
    media = third / "media"
    build("fdmedia", [here/"media.c", media/"hxcmod.c"], ["-I"+str(media)])
