#!/bin/bash
# frank-dev — BBC BASIC (R. T. Russell's, with PicoBB's VDU drivers) as a
# program on the card: lang/bbcbasic/build.sh [OUT.elf]
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/bbcbasic
OUT=${1:-build-lang/bbcbasic.elf}
mkdir -p "$(dirname "$OUT")"
tools/fkcc -O2 -o "$OUT" -DFRANK -DMIN_STACK=2 -DPICO_GUI -DREF_MODE=0 -I$T/include -Ilang/bbcbasic \
    $T/src/bbmain.c $T/src/bbexec2.c $T/src/bbeval2.c $T/src/bbasmb_arm_v8m.c $T/src/vducmd.c \
    $T/src/bbdata_arm_32.s lang/bbcbasic/bbccos_frank.c lang/bbcbasic/bbfrank.c lang/bbcbasic/bbsound.c lang/bbcbasic/fkvdu.c \
    -- -w -include stdint.h
