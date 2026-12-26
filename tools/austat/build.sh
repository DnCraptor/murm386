#!/bin/sh
# Build apps/compiled/fdos/AUSTAT.COM with Open Watcom 2 (WATCOM=/path/to/ow): tiny model COM.
set -e
cd "$(dirname "$0")"
: "${WATCOM:?set WATCOM to the Open Watcom 2 directory}"
export PATH="$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h"
wcl -q -bt=com -mt -0 -os -fe=../../apps/compiled/fdos/AUSTAT.COM austat.c
rm -f austat.o austat.obj
