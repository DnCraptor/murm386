#!/bin/bash
# frank-dev — pForth (third_party/pforth) as build-lang/pforth.elf
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/pforth/csrc
OUT=${1:-build-lang/pforth.elf}
mkdir -p "$(dirname "$OUT")"
tools/fkcc -O2 -o "$OUT" -DPF_SUPPORT_FP -DPF_USER_CUSTOM -I$T \
    $T/pf_cglue.c $T/pf_clib.c $T/pf_core.c $T/pf_inner.c $T/pf_io.c $T/pf_mem.c $T/pf_save.c \
    $T/pf_text.c $T/pf_words.c $T/pfcompil.c $T/stdio/pf_fileio_stdio.c $T/paging/pagedmem.c \
    $T/paging/lockpage.c lang/forth/pf_frank.c -- -w
