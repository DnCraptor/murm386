#!/bin/bash
# frank-dev — QuickJS (third_party/quickjs) as build-lang/quickjs.elf
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/quickjs
B=build-lang/quickjs
OUT=${1:-build-lang/quickjs.elf}
mkdir -p "$B"
python3 lang/common/fkapi.py quickjs "$B/fkj_gen.h"
tools/fkcc -O2 -o "$OUT" -I$T -I$B "-DCONFIG_VERSION=\"$(cat $T/VERSION)\"" \
    $T/quickjs.c $T/libregexp.c $T/libunicode.c $T/cutils.c $T/dtoa.c lang/quickjs/qjs_frank.c \
    -- -Wno-sign-compare -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable
