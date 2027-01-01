#!/bin/bash
# frank-dev — Scheme: s7 (third_party/s7) as build-lang/scheme.elf, over the POSIX of
# lang/common/posix/include and posix_frank.c; no complex numbers, no C loader, no OS extras; its heap
# starts at 16000 cells, not 64000 (as fast here, PSRAM being the bound, and 2 MB more for programs)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
B=build-lang/scheme
OUT=${1:-build-lang/scheme.elf}
mkdir -p "$B"
python3 lang/common/fkapi.py scheme "$B/fks_gen.h"
tools/fkcc -O2 -o "$OUT" -I"$B" -Ithird_party/s7 -Ilang/common/posix/include \
    third_party/s7/s7.c lang/scheme/scheme_frank.c lang/common/posix/posix_frank.c \
    -- -w -DWITH_SYSTEM_EXTRAS=0 -DWITH_C_LOADER=0 -DHAVE_COMPLEX_NUMBERS=0 -DWITH_GMP=0 -DINITIAL_HEAP_SIZE=${S7_HEAP:-16000}
