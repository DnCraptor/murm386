#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cat > "$tmp/pico.h" <<'HEADER'
#ifndef PICO_H
#define PICO_H
#include <stdbool.h>
#define __not_in_flash_func(name) name
#endif
HEADER
"${CC:-cc}" -std=c11 -O2 -DRP2350_BUILD=1 -DSOUND_FREQUENCY=44100 \
    -I"$tmp" "$here/sb16_timeline_backend_test.c" -o "$tmp/sb16_timeline_backend_test"
"$tmp/sb16_timeline_backend_test"
"${CC:-cc}" -std=c11 -O2 "$here/sb16_timeline_test.c" -o "$tmp/sb16_timeline_test"
"$tmp/sb16_timeline_test"
