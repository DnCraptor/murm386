#!/bin/sh
# Build apps/compiled/fdos/DHRY16.EXE with Open Watcom 2 (WATCOM=/path/to/ow): large model,
# 8086 instructions, full optimization, the procedures in a separate unit.
set -e
cd "$(dirname "$0")"
: "${WATCOM:?set WATCOM to the Open Watcom 2 directory}"
export PATH="$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h"
wcl -q -bt=dos -ml -0 -ox -fe=../../apps/compiled/fdos/DHRY16.EXE dhry_1.c dhry_2.c
rm -f dhry_1.o dhry_2.o dhry_1.obj dhry_2.obj
