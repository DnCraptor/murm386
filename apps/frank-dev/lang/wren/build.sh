#!/bin/bash
# frank-dev — Wren (third_party/wren) as build-lang/wren.elf
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/wren
B=build-lang/wren
OUT=${1:-build-lang/wren.elf}
mkdir -p "$B"
python3 lang/common/fkapi.py wren "$B/fkw_gen.h"
tools/fkcc -O2 -o "$OUT" -I$T/include -I$T/vm -I$T/optional -I$B \
    $T/vm/wren_compiler.c $T/vm/wren_core.c $T/vm/wren_debug.c $T/vm/wren_primitive.c $T/vm/wren_utils.c \
    $T/vm/wren_value.c $T/vm/wren_vm.c $T/optional/wren_opt_meta.c $T/optional/wren_opt_random.c \
    lang/wren/wren_frank.c -- -w
