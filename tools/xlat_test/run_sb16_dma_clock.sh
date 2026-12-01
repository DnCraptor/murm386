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
mkdir -p "$tmp/pico"
printf '#include <pico.h>\n' > "$tmp/pico/stdlib.h"
# Substitute only the guest memory primitives; compile the real DMA engine.
cat > "$tmp/dma_mem.h" <<'HEADER'
#include <stdint.h>
uint8_t pload8(uint32_t addr);
void pstore8(uint32_t addr, uint8_t val);
HEADER
"${CC:-cc}" -std=c11 -O2 -DRP2350_BUILD=1 -DSOUND_FREQUENCY=44100 \
    -DCPU_MEM_H -include "$tmp/dma_mem.h" -I"$tmp" \
    "$here/sb16_timeline_backend_test.c" "$here/../../src/i8257.c" \
    -o "$tmp/sb16_timeline_backend_test"
"$tmp/sb16_timeline_backend_test"
"${CC:-cc}" -std=c11 -O2 "$here/sb16_timeline_test.c" -o "$tmp/sb16_timeline_test"
"$tmp/sb16_timeline_test"
