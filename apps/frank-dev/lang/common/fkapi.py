#!/usr/bin/env python3
"""lang/common/fkapi.py: <fk.h> read, its functions bound for the languages.

  lang/common/fkapi.py micropython OUT.c      MicroPython's fk module (the simple part)
  lang/common/fkapi.py quickjs OUT.c          QuickJS's fk object (the same)
  lang/common/fkapi.py wren OUT.c             Wren's fk module: classes Fk, Gfx, Text...
  lang/common/fkapi.py java OUT.h DIR         Java's: the natives, and the package fk in DIR/fk
  lang/common/fkapi.py perl OUT.h FK.pm       Perl's: the XS of FK::Gfx::line and the rest, FK.pm's constants
  lang/common/fkapi.py tcl OUT.h              Jim Tcl's: the commands fk::gfx::line and the rest, the constants
  lang/common/fkapi.py berry OUT.h fk.be      Berry's: natives fk_gfx_line..., and the module fk.be (fk.gfx.line)
  lang/common/fkapi.py scheme OUT.h           s7 Scheme's: (fk-gfx-line ...) and the rest, fk-KEY-UP...
  lang/common/fkapi.py list                   the functions and how they are bound

A function whose arguments are ints, unsigneds, strings (const char *) or
buffers (const void *, given as bytes) and whose result is one of those or
nothing is bound by the table here; the rest (structs, out-parameters) are
each language's own, by hand. Names go into groups by their prefix:
fk_gfx_line is gfx.line, fk_beep is beep.

Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FK_H = os.path.join(HERE, "..", "..", "src", "cc", "include", "fk.h")

# prefix -> group; a function of none of them is at the top
GROUPS = [("text_", "text"), ("gfx_", "gfx"), ("audio_", "audio"), ("music_", "music"), ("sound_", "sound"),
          ("gpio_", "gpio"), ("pwm_", "pwm"), ("i2c_", "i2c"), ("spi_", "spi"), ("tape_", "tape"),
          ("wifi_", "net"), ("sock_", "net"), ("net_", "net"), ("image_", "image"), ("rtc_", "rtc")]
NET_TOP = {"dns": "net", "http_get": "net", "time_sync": "net"}
# never bound: threads want a function pointer, sym and error_at are for interpreters
SKIP = {"thread_start", "thread_yield", "thread_alive", "thread_join", "thread_exit", "thread_self", "sym",
        "error_at", "gfx_mode"}

ARG = {"int": "i", "unsigned": "u", "unsigned int": "u", "const char *": "s", "const void *": "b"}
RET = {"void": "v", "int": "i", "unsigned": "u", "unsigned int": "u", "unsigned long long": "q",
       "const char *": "s", "void *": "p", "unsigned char *": "p"}


def functions():
    """(name, group, short, ret, [args], argnames) for every function of fk.h"""
    text = open(FK_H).read()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    out = []
    for m in re.finditer(r"^\s*([a-z][a-z_ ]*?\s*\**)\s*fk_([a-z0-9_]+)\(([^)]*)\);", text, re.M):
        ret, name, args = m.group(1).strip(), m.group(2), m.group(3).strip()
        ret = re.sub(r"\s+\*", " *", ret)
        argl, names = [], []
        if args and args != "void":
            for a in args.split(","):
                a = a.strip()
                am = re.match(r"(.*?)([A-Za-z_][A-Za-z0-9_]*)$", a)
                if not am:              # arrays, function pointers: by hand
                    argl.append("?")
                    names.append("?")
                    continue
                t = re.sub(r"\s+", " ", am.group(1).strip()).replace(" *", " *")
                t = re.sub(r"\s*\*\s*$", " *", t)
                argl.append(t)
                names.append(am.group(2))
        group, short = "", name
        for pre, g in GROUPS:
            if name.startswith(pre):
                group, short = g, name[len(pre):]
                if g == "net" and pre != "net_":
                    short = name          # wifi_scan, sock_open keep their names
                break
        if name in NET_TOP:
            group = NET_TOP[name]
        out.append((name, group, short, ret, argl, names))
    return out


def constants():
    """(NAME, value) of fk.h's FK_ #defines and enum, without the FK_ (FK_ATTR is a macro: left out)"""
    text = re.sub(r"/\*.*?\*/", "", open(FK_H).read(), flags=re.S)
    out = []
    for m in re.finditer(r"^#define FK_([A-Z0-9_]+)\s+(0x[0-9A-Fa-f]+|\d+)\s*$", text, re.M):
        out.append((m.group(1), int(m.group(2), 0)))
    for m in re.finditer(r"enum\s*\{([^}]*)\}", text):
        v = None
        for item in m.group(1).split(","):
            item = item.strip()
            if not item.startswith("FK_"):
                continue
            if "=" in item:
                k, e = [x.strip() for x in item.split("=")]
                v = int(e, 0)
            else:
                k = item
                v = v + 1
            out.append((k[3:], v))
    return out


# names a language cannot have: name -> what it gets
KEYWORDS = {"micropython": {"yield": "yield_"}, "java": {"goto": "gotoXY", "double": "doubleBuffer"}}


def simple(f):
    name, group, short, ret, argl, names = f
    if name in SKIP:
        return False
    return ret in RET and all(a in ARG for a in argl)


# ---- MicroPython ----

def micropython(path):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — the fk module's plain part, made by lang/common/fkapi.py from <fk.h>: do not edit */",
         '#include <fk.h>', '#include "py/runtime.h"', '#include "py/objstr.h"', ""]
    for name, group, short, ret, argl, names in fs:
        n = len(argl)
        cargs = []
        for i, a in enumerate(argl):
            k = ARG[a]
            if k == "i":
                cargs.append(f"(int)mp_obj_get_int(a[{i}])")
            elif k == "u":
                cargs.append(f"(unsigned)mp_obj_get_int_truncated(a[{i}])")
            elif k == "s":
                cargs.append(f"mp_obj_str_get_str(a[{i}])")
            elif k == "b":
                cargs.append(f"fkb_buf(a[{i}])")
        call = f"fk_{name}({', '.join(cargs)})"
        r = RET[ret]
        if r == "v":
            body = f"    {call};\n    return mp_const_none;"
        elif r == "i":
            body = f"    return mp_obj_new_int({call});"
        elif r == "u":
            body = f"    return mp_obj_new_int_from_uint({call});"
        elif r == "q":
            body = f"    return mp_obj_new_int_from_ull({call});"
        elif r == "s":
            body = f"    const char *r = {call};\n    return r ? mp_obj_new_str(r, strlen(r)) : mp_const_none;"
        else:
            body = f"    return mp_obj_new_int_from_uint((uintptr_t){call});"
        o.append(f"static mp_obj_t fkg_{name}(size_t n, const mp_obj_t *a) {{\n    (void)n, (void)a;\n{body}\n}}")
        o.append(f"MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(fkg_{name}_obj, {n}, {n}, fkg_{name});")
    o.append("")
    # the group tables: FKG_<GROUP> lists of { qstr, obj }
    groups = {}
    for name, group, short, ret, argl, names in fs:
        groups.setdefault(group or "top", []).append((short, name))
    kw = KEYWORDS["micropython"]
    for g, items in groups.items():
        o.append(f"#define FKG_{g.upper()} \\")
        for short, name in items:
            o.append(f"    {{MP_ROM_QSTR(MP_QSTR_{kw.get(short, short)}), MP_ROM_PTR(&fkg_{name}_obj)}}, \\")
        o.append("")
    o.append("#define FKG_CONST \\")
    for k, v in constants():
        o.append(f"    {{MP_ROM_QSTR(MP_QSTR_{k}), MP_ROM_INT({v})}}, \\")
    o.append("")
    o.append("#define FKG_GROUPS " + " ".join(f"X({g})" for g in groups if g != "top"))
    open(path, "w").write("\n".join(o) + "\n")


# ---- QuickJS ----

def quickjs(path):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — the fk object's plain part, made by lang/common/fkapi.py from <fk.h>: do not edit */",
         "#include <fk.h>", '#include "quickjs.h"', ""]
    for name, group, short, ret, argl, names in fs:
        pre, cargs, post = [], [], []
        for i, a in enumerate(argl):
            k = ARG[a]
            if k == "i":
                pre.append(f"    int32_t a{i} = 0;\n    if (JS_ToInt32(ctx, &a{i}, argv[{i}])) return JS_EXCEPTION;")
                cargs.append(f"a{i}")
            elif k == "u":
                pre.append(f"    uint32_t a{i} = 0;\n    if (JS_ToUint32(ctx, &a{i}, argv[{i}])) return JS_EXCEPTION;")
                cargs.append(f"a{i}")
            elif k == "s":
                pre.append(f"    const char *a{i} = JS_ToCString(ctx, argv[{i}]);\n    if (!a{i}) return JS_EXCEPTION;")
                cargs.append(f"a{i}")
                post.append(f"    JS_FreeCString(ctx, a{i});")
            elif k == "b":
                pre.append(f"    const void *a{i} = fkj_buf(ctx, argv[{i}]);\n    if (!a{i}) return JS_EXCEPTION;")
                cargs.append(f"a{i}")
        call = f"fk_{name}({', '.join(cargs)})"
        r = RET[ret]
        if r == "v":
            body = f"    {call};\n" + "\n".join(post) + ("\n" if post else "") + "    return JS_UNDEFINED;"
        else:
            ctype = {"i": "int", "u": "unsigned", "q": "unsigned long long", "s": "const char *", "p": "void *"}[r]
            conv = {"i": "JS_NewInt32(ctx, r)", "u": "JS_NewUint32(ctx, r)", "q": "JS_NewFloat64(ctx, (double)r)",
                    "s": "r ? JS_NewString(ctx, r) : JS_NULL", "p": "JS_NewBool(ctx, r != NULL)"}[r]
            body = f"    {ctype} r = {call};\n" + "\n".join(post) + ("\n" if post else "") + f"    return {conv};"
        o.append(f"static JSValue fkj_{name}(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {{\n"
                 f"    (void)this_val, (void)argc, (void)argv;\n" + "\n".join(pre) + ("\n" if pre else "") + body + "\n}")
    groups = {}
    for name, group, short, ret, argl, names in fs:
        groups.setdefault(group or "top", []).append((short, name, len(argl)))
    for g, items in groups.items():
        o.append(f"#define FKJ_{g.upper()} \\")
        for short, name, n in items:
            o.append(f'    JS_CFUNC_DEF("{short}", {n}, fkj_{name}), \\')
        o.append("")
    o.append("#define FKJ_CONST \\")
    for k, v in constants():
        o.append(f'    JS_PROP_INT32_DEF("{k}", {v}, JS_PROP_CONFIGURABLE), \\')
    o.append("")
    open(path, "w").write("\n".join(o) + "\n")


# ---- Wren: foreign static methods of classes Fk, Gfx, Text... (module "fk") ----

# Wren's methods by hand (lang/wren/wren_frank.c binds them), declared in the generated classes
WREN_EXTRA = {"Fk": ["key()", "keyWait()", "keyEvent()", "mouse()"], "Gfx": ["info()"],
              "Rtc": ["get()", "set(t)"], "Music": ["info()"]}


def wren(path):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — Wren's fk module, made by lang/common/fkapi.py from <fk.h>: do not edit */",
         "#include <fk.h>", "#include <string.h>", '#include "wren.h"', ""]
    groups = {}
    for name, group, short, ret, argl, names in fs:
        cls = (group or "fk").capitalize()
        groups.setdefault(cls, []).append((short, name, len(argl)))
        cargs = []
        for i, a in enumerate(argl):
            k = ARG[a]
            if k in "iu":
                cargs.append(f"({'int' if k == 'i' else 'unsigned'})wrenGetSlotDouble(vm, {i + 1})")
            elif k == "s":
                cargs.append(f"wrenGetSlotString(vm, {i + 1})")
            else:
                cargs.append(f"fkw_buf(vm, {i + 1})")
        call = f"fk_{name}({', '.join(cargs)})"
        r = RET[ret]
        if r == "v":
            body = f"    {call};\n    wrenSetSlotNull(vm, 0);"
        elif r in "iuq":
            body = f"    wrenSetSlotDouble(vm, 0, (double){call});"
        elif r == "s":
            body = f"    const char *r = {call};\n    if (r) wrenSetSlotString(vm, 0, r); else wrenSetSlotNull(vm, 0);"
        else:
            body = f"    wrenSetSlotBool(vm, 0, {call} != NULL);"
        o.append(f"static void fkw_{name}(WrenVM *vm) {{\n{body}\n}}")
    # the binder: class, signature, function
    o.append("")
    o.append("typedef struct { const char *cls, *sig; WrenForeignMethodFn fn; } fkw_method_t;")
    o.append("static const fkw_method_t fkw_methods[] = {")
    for cls, items in groups.items():
        for short, name, n in items:
            sig = short + "(" + ",".join("_" * 1 for _ in range(n)) + ")"
            o.append(f'    {{"{cls}", "{sig}", fkw_{name}}},')
    o.append("};")
    # the module's Wren source
    src = []
    for cls in WREN_EXTRA:
        groups.setdefault(cls, [])
    for cls, items in groups.items():
        src.append(f"class {cls} {{")
        for short, name, n in items:
            args = ", ".join(f"a{i}" for i in range(n))
            src.append(f"  foreign static {short}({args})")
        for e in WREN_EXTRA.get(cls, []):
            src.append(f"  foreign static {e}")
        if cls == "Fk":
            for k, v in constants():
                src.append(f"  static {k} {{ {v} }}")
        src.append("}")
    o.append("static const char fkw_source_gen[] =")
    for l in src:
        o.append('    "' + l.replace('"', '\\"') + '\\n"')
    o.append("    ;")
    open(path, "w").write("\n".join(o) + "\n")


# ---- Java (miniJVM) ----

# the methods Java's classes have besides these, written in lang/java/fk_java.c
JAVA_EXTRA = {"Fk": ["int[] key()", "int[] keyWait()", "int[] keyEvent()", "int[] mouse()"],
              "Gfx": ["int[] info()"], "Rtc": ["int[] get()", "int set(int[] t)"], "Music": ["int[] info()"]}
JTYPE = {"i": ("int", "I"), "u": ("int", "I"), "s": ("String", "Ljava/lang/String;"), "b": ("byte[]", "[B")}
JRET = {"v": ("void", "V"), "i": ("int", "I"), "u": ("int", "I"), "q": ("long", "J"),
        "s": ("String", "Ljava/lang/String;"), "p": ("boolean", "Z")}


def java(path, jdir):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — Java's fk natives, made by lang/common/fkapi.py from <fk.h>: do not edit */", ""]
    groups, table = {}, []
    for name, group, short, ret, argl, names in fs:
        cls = (group or "fk").capitalize()
        short = KEYWORDS["java"].get(short, short)
        ks = [ARG[a] for a in argl]
        r = RET[ret]
        groups.setdefault(cls, []).append((short, ks, r, names))
        pre, cargs, post = [], [], []
        for i, k in enumerate(ks):
            if k in "iu":
                cargs.append(f"({'int' if k == 'i' else 'unsigned'})localvar_getInt(runtime->localvar, {i})")
            elif k == "s":
                pre.append(f"    Utf8String *u{i} = NULL;")
                cargs.append(f"fkj_str(runtime, {i}, &u{i})")
                post.append(f"    if (u{i}) utf8_destroy(u{i});")
            else:
                cargs.append(f"fkj_buf(runtime, {i})")
        call = f"fk_{name}({', '.join(cargs)})"
        body = pre[:]
        if r == "v":
            body.append(f"    {call};")
        elif r in "iu":
            body.append(f"    const int r = (int){call};")
        elif r == "q":
            body.append(f"    const s64 r = (s64){call};")
        elif r == "s":
            body.append(f"    const char *r = {call};")
        else:
            body.append(f"    const int r = {call} != NULL;")
        body += post
        if r in "iup":
            body.append("    push_int(runtime->stack, r);")
        elif r == "q":
            body.append("    push_long(runtime->stack, r);")
        elif r == "s":
            body.append("    push_ref(runtime->stack, r ? jstring_create_cstr(r, runtime) : NULL);")
        o.append(f"static s32 fkj_{name}(Runtime *runtime, JClass *clazz) {{\n    (void)clazz;\n" + "\n".join(body) + "\n    return 0;\n}")
        sig = "(" + "".join(JTYPE[k][1] for k in ks) + ")" + JRET[r][1]
        table.append(f'    {{"fk/{cls}", "{short}", "{sig}", fkj_{name}}},')
    o.append("")
    o.append("static java_native_method fkj_gen_methods[] = {")
    o += table
    o.append("};")
    open(path, "w").write("\n".join(o) + "\n")
    # the classes
    os.makedirs(os.path.join(jdir, "fk"), exist_ok=True)
    for cls in JAVA_EXTRA:
        groups.setdefault(cls, [])
    for cls, items in groups.items():
        j = ["// frank-dev — the board's API (<fk.h>) for Java, made by lang/common/fkapi.py: do not edit",
             "package fk;", "", f"public final class {cls} {{", f"    private {cls}() {{}}", ""]
        for short, ks, r, names in items:
            args = ", ".join(f"{JTYPE[k][0]} {n}" for k, n in zip(ks, names))
            j.append(f"    public static native {JRET[r][0]} {short}({args});")
        for e in JAVA_EXTRA.get(cls, []):
            j.append(f"    public static native {e};")
        if cls == "Fk":
            j.append("")
            for k, v in constants():
                j.append(f"    public static final int {k} = {v};")
        j.append("}")
        open(os.path.join(jdir, "fk", cls + ".java"), "w").write("\n".join(j) + "\n")


# ---- Perl (miniperl: XS registered at its start, lang/perl/fk_perl.c) ----

def perl(path, pm):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — Perl's FK XS, made by lang/common/fkapi.py from <fk.h>: do not edit */", ""]
    reg = []
    for name, group, short, ret, argl, names in fs:
        ks = [ARG[a] for a in argl]
        r = RET[ret]
        pkg = "FK::" + group.capitalize() if group else "FK"
        body = ["    dXSARGS;",
                f'    if (items != {len(ks)}) croak_xs_usage(cv, "{", ".join(names)}");']
        cargs = []
        for i, k in enumerate(ks):
            if k == "i":
                cargs.append(f"(int)SvIV(ST({i}))")
            elif k == "u":
                cargs.append(f"(unsigned)SvUV(ST({i}))")
            else:
                cargs.append(f"SvPV_nolen(ST({i}))")
        call = f"fk_{name}({', '.join(cargs)})"
        if r == "v":
            body += [f"    {call};", "    XSRETURN_EMPTY;"]
        elif r == "i":
            body += [f"    const IV r = (IV){call};", "    ST(0) = sv_2mortal(newSViv(r));", "    XSRETURN(1);"]
        elif r == "u":
            body += [f"    const UV r = (UV){call};", "    ST(0) = sv_2mortal(newSVuv(r));", "    XSRETURN(1);"]
        elif r == "q":   # (32-bit IVs: as a number)
            body += [f"    const NV r = (NV){call};", "    ST(0) = sv_2mortal(newSVnv(r));", "    XSRETURN(1);"]
        elif r == "s":
            body += [f"    const char *r = {call};", "    ST(0) = r ? sv_2mortal(newSVpv(r, 0)) : &PL_sv_undef;",
                     "    XSRETURN(1);"]
        else:
            body += [f"    ST(0) = {call} ? &PL_sv_yes : &PL_sv_no;", "    XSRETURN(1);"]
        o.append(f"XS(fkp_{name});\nXS(fkp_{name}) {{\n" + "\n".join(body) + "\n}")
        reg.append(f'    newXS("{pkg}::{short}", fkp_{name}, __FILE__);')
    o.append("")
    o.append("static void fkp_gen_boot(pTHX) {")
    o += reg
    o.append("}")
    open(path, "w").write("\n".join(o) + "\n")
    p = ["# frank-dev — the board's API for Perl (<fk.h>), made by lang/common/fkapi.py: do not edit.",
         "# The functions are there from the start (FK::Gfx::line, FK::Text::puts, FK::beep...);",
         "# use FK brings the constants (FK::KEY_UP...).",
         "package FK;", "use strict;", "our $VERSION = '1.00';", "use constant {"]
    for k, v in constants():
        p.append(f"    {k} => {v},")
    p += ["};", "1;"]
    open(pm, "w").write("\n".join(p) + "\n")


# ---- Tcl (Jim Tcl: commands fk::gfx::line..., lang/tcl/tcl_frank.c) ----

def tcl(path):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — Jim Tcl's fk commands, made by lang/common/fkapi.py from <fk.h>: do not edit */", ""]
    reg = []
    for name, group, short, ret, argl, names in fs:
        ks = [ARG[a] for a in argl]
        r = RET[ret]
        cmd = "fk::" + (group + "::" if group else "") + short
        body = [f"    if (argc != {len(ks) + 1}) {{",
                f'        Jim_WrongNumArgs(interp, 1, argv, "{" ".join(names)}");',
                "        return JIM_ERR;", "    }"]
        cargs = []
        for i, k in enumerate(ks):
            if k in "iu":
                body += [f"    jim_wide a{i};", f"    if (Jim_GetWide(interp, argv[{i + 1}], &a{i}) != JIM_OK) return JIM_ERR;"]
                cargs.append(f"({'int' if k == 'i' else 'unsigned'})a{i}")
            else:
                cargs.append(f"Jim_String(argv[{i + 1}])")
        call = f"fk_{name}({', '.join(cargs)})"
        if r == "v":
            body.append(f"    {call};")
        elif r in "iuq":
            body.append(f"    Jim_SetResultInt(interp, (jim_wide){call});")
        elif r == "s":
            body += [f"    const char *r = {call};", "    Jim_SetResultString(interp, r ? r : \"\", -1);"]
        else:
            body.append(f"    Jim_SetResultBool(interp, {call} != NULL);")
        body.append("    return JIM_OK;")
        o.append(f"static int fkt_{name}(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {{\n" + "\n".join(body) + "\n}")
        reg.append(f'    Jim_CreateCommand(interp, "{cmd}", fkt_{name}, NULL, NULL);')
    o.append("")
    o.append("static void fkt_gen_init(Jim_Interp *interp) {")
    o += reg
    for k, v in constants():
        o.append(f'    Jim_SetGlobalVariableStr(interp, "fk::{k}", Jim_NewIntObj(interp, {v}));')
    o.append("}")
    open(path, "w").write("\n".join(o) + "\n")


# ---- Berry (natives as globals, arranged by fk.be: import fk; fk.gfx.line(...)) ----

def berry(path, be):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — Berry's fk natives, made by lang/common/fkapi.py from <fk.h>: do not edit */", ""]
    reg, mod, groups = [], [], []
    for name, group, short, ret, argl, names in fs:
        ks = [ARG[a] for a in argl]
        r = RET[ret]
        dotted = "fk." + (group + "." if group else "") + short
        body = [f"    if (be_top(vm) != {len(ks)}) be_raise(vm, \"type_error\", \"{dotted}({', '.join(names)})\");"]
        cargs = []
        for i, k in enumerate(ks):
            if k == "i":
                cargs.append(f"(int)be_toint(vm, {i + 1})")
            elif k == "u":
                cargs.append(f"(unsigned)be_toint(vm, {i + 1})")
            elif k == "s":
                cargs.append(f"be_tostring(vm, {i + 1})")
            else:
                cargs.append(f"fkb_buf(vm, {i + 1})")
        call = f"fk_{name}({', '.join(cargs)})"
        if r == "v":
            body += [f"    {call};", "    be_return_nil(vm);"]
        elif r in "iuq":
            body += [f"    be_pushint(vm, (bint){call});", "    be_return(vm);"]
        elif r == "s":
            body += [f"    const char *r = {call};", "    if (r) be_pushstring(vm, r); else be_pushnil(vm);", "    be_return(vm);"]
        else:
            body += [f"    be_pushbool(vm, {call} != NULL);", "    be_return(vm);"]
        o.append(f"static int fkb_{name}(bvm *vm) {{\n" + "\n".join(body) + "\n}")
        reg.append(f'    be_regfunc(vm, "fk_{name}", fkb_{name});')
        if group and group not in groups:
            groups.append(group)
        mod.append(f"fk.{group + '.' if group else ''}{short} = fk_{name}")
    o.append("")
    o.append("static void fkb_gen_init(bvm *vm) {")
    o += reg
    o.append("}")
    open(path, "w").write("\n".join(o) + "\n")
    b = ["# frank-dev — the board's API for Berry (<fk.h>), made by lang/common/fkapi.py: do not edit.",
         "# import fk; fk.gfx.line(0, 0, 319, 239, 15), fk.text.puts(...), fk.beep(440, 100), fk.KEY_UP",
         'var fk = module("fk")']
    for g in ("gfx", "rtc", "music"):   # (the by-hand ones' groups, even with none made here)
        if g not in groups:
            groups.append(g)
    for g in groups:
        b.append(f'fk.{g} = module("{g}")')
    b += mod
    b += ["fk.key = fk_key", "fk.key_wait = fk_key_wait", "fk.key_event = fk_key_event", "fk.mouse = fk_mouse",
          "fk.gfx.info = fk_gfx_info", "fk.rtc.get = fk_rtc_get", "fk.rtc.set = fk_rtc_set",
          "fk.music.info = fk_music_info"]
    for k, v in constants():
        b.append(f"fk.{k} = {v}")
    b.append("return fk")
    open(be, "w").write("\n".join(b) + "\n")


# ---- Scheme (s7: (fk-gfx-line 0 0 319 239 15), lang/scheme/scheme_frank.c) ----

def scheme(path):
    fs = [f for f in functions() if simple(f)]
    o = ["/* frank-dev — s7 Scheme's fk functions, made by lang/common/fkapi.py from <fk.h>: do not edit */", ""]
    reg = []
    for name, group, short, ret, argl, names in fs:
        ks = [ARG[a] for a in argl]
        r = RET[ret]
        sname = ("fk-" + (group + "-" if group else "") + short).replace("_", "-")
        body = []
        if ks:
            body.append("    s7_pointer p = args;")
        cargs = []
        for i, k in enumerate(ks):
            body.append(f"    s7_pointer x{i} = s7_car(p);" + (" p = s7_cdr(p);" if i < len(ks) - 1 else ""))
            if k in "iu":
                body.append(f'    if (!s7_is_real(x{i})) return s7_wrong_type_arg_error(sc, "{sname}", {i + 1}, x{i}, "a number");')
                cargs.append(f"({'int' if k == 'i' else 'unsigned'})fks_int(sc, x{i})")
            else:
                body.append(f'    if (!s7_is_string(x{i})) return s7_wrong_type_arg_error(sc, "{sname}", {i + 1}, x{i}, "a string");')
                cargs.append(f"s7_string(x{i})")
        call = f"fk_{name}({', '.join(cargs)})"
        if r == "v":
            body += [f"    {call};", "    return s7_unspecified(sc);"]
        elif r in "iuq":
            body.append(f"    return s7_make_integer(sc, (s7_int){call});")
        elif r == "s":
            body += [f"    const char *r = {call};", "    return r ? s7_make_string(sc, r) : s7_f(sc);"]
        else:
            body.append(f"    return s7_make_boolean(sc, {call} != NULL);")
        if not ks:
            body.insert(0, "    (void)args;")
        o.append(f"static s7_pointer fks_{name}(s7_scheme *sc, s7_pointer args) {{\n" + "\n".join(body) + "\n}")
        doc = f"({sname}{''.join(' ' + n.replace('_', '-') for n in names)})"
        reg.append(f'    s7_define_function(sc, "{sname}", fks_{name}, {len(ks)}, 0, false, "{doc}");')
    o.append("")
    o.append("static void fks_gen_init(s7_scheme *sc) {")
    o += reg
    for k, v in constants():
        o.append(f'    s7_define_constant(sc, "fk-{k.replace("_", "-")}", s7_make_integer(sc, {v}));')
    o.append("}")
    open(path, "w").write("\n".join(o) + "\n")


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "micropython":
        micropython(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == "quickjs":
        quickjs(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == "wren":
        wren(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == "scheme":
        scheme(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == "berry":
        berry(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 3 and sys.argv[1] == "tcl":
        tcl(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == "perl":
        perl(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == "java":
        java(sys.argv[2], sys.argv[3])
    elif sys.argv[1:] == ["list"]:
        for f in functions():
            print(("  " if simple(f) else "M ") + f"fk_{f[0]:<20} {f[1] or '-':<6} {f[2]:<16} {f[3]} ({', '.join(f[4])})")
        print(" ".join(f"{k}={v}" for k, v in constants()))
    else:
        sys.exit(__doc__.split("\n\n")[0])


if __name__ == "__main__":
    main()
