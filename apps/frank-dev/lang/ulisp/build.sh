#!/bin/bash
# frank-dev — uLisp (third_party/ulisp, the ARM sketch) as build-lang/ulisp.elf
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-build-lang/ulisp.elf}
B=build-lang/ulisp
mkdir -p "$B"
python3 lang/ulisp/proto.py third_party/ulisp/ulisp-arm.ino "$B/ulisp-gen.cpp"
tools/fkcc -O2 -o "$OUT" -DFRANK -Dgfxsupport -Dsdcardsupport -Dlineeditor -Dvt100 -Ilang/ulisp -I$B \
    lang/ulisp/ulisp_frank.cpp -- -w
