#!/bin/bash
# frank-dev — Tcl: Jim Tcl (third_party/jimtcl) as build-lang/tcl.elf, over the POSIX of
# lang/common/posix/include and posix_frank.c (file descriptors over the board's FILE)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
B=build-lang/tcl
OUT=${1:-build-lang/tcl.elf}
mkdir -p "$B"
python3 lang/common/fkapi.py tcl "$B/fkt_gen.h"
tools/fkcc -O2 -o "$OUT" -I"$B" -Ithird_party/jimtcl -Ilang/common/posix/include \
    lang/tcl/tcl_frank.c lang/common/posix/posix_frank.c -- -w
