#!/bin/bash
# frank-dev — Berry (third_party/berry) as build-lang/berry.elf and its fk.be; its
# constant tables made by its own tools/coc (Python) first
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/berry
B=build-lang/berry
OUT=${1:-build-lang/berry.elf}
# (its sources include ../generate/: a copy of them beside what coc makes)
rm -rf "$B/src" && mkdir -p "$B/generate" && cp -R "$T/src" "$B/src"
python3 "$T/tools/coc/coc" -o "$B/generate" "$B/src" "$T/default" -c "$T/default/berry_conf.h" >/dev/null
python3 lang/common/fkapi.py berry "$B/fkb_gen.h" "$B/fk.be"
tools/fkcc -O2 -o "$OUT" -I"$B" -I"$B/src" -I"$T/default" -Ilang/common/posix/include \
    $B/src/*.c $T/default/be_modtab.c $T/default/be_port.c lang/berry/berry_frank.c lang/common/posix/posix_frank.c \
    -- -w -std=gnu99
