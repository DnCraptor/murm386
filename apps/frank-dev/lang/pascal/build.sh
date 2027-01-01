#!/bin/bash
# frank-dev — Pascal: p2c (third_party/p2c) as build-lang/p2c.elf, the
# translator, and build-lang/pascalrt.o, what its programs are linked with
# (p2clib and the Turbo Pascal units over fk: lang/pascal)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/p2c
mkdir -p build-lang
tools/fkcc -O2 -o build-lang/p2c.elf -DHOMEDIR=\"/frankdev/lang/pascal\" -DCUST1=hpmods -DCUST2=citmods -I$T \
    $T/trans.c $T/stuff.c $T/out.c $T/comment.c $T/lex.c $T/parse.c $T/decl.c $T/expr.c $T/pexpr.c \
    $T/funcs.c $T/dir.c $T/hpmods.c $T/citmods.c lang/pascal/p2c_frank.c -- -w -Dmain=p2c_main
# the run time: p2clib (its licence leaves programs free) and the Turbo units
tools/fkcc -c -O2 -o build-lang/pascalrt.o -Ilang/pascal/include \
    $T/p2clib.c lang/pascal/rt/crt.c lang/pascal/rt/dos.c lang/pascal/rt/graph.c lang/pascal/rt/turbo.c -- -w
