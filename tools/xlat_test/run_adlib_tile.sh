#!/bin/sh
# Host test of the tiled AdLib (OPL) render queue in src/adlib.c.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
src="$here/../../src"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/pico" "$tmp/emu8950"
cp "$src/adlib.c" "$src/adlib.h" "$src/audio_trace.h" "$src/audio_stats.h" "$tmp/"
cat > "$tmp/pico.h" <<'HEADER'
#ifndef PICO_H
#define PICO_H
#include <stdbool.h>
#define __not_in_flash_func(name) name
#define __dmb() ((void)0)
#endif
HEADER
cat > "$tmp/pico/time.h" <<'HEADER'
#include <stdint.h>
typedef struct repeating_timer repeating_timer_t;
typedef bool (*repeating_timer_callback_t)(repeating_timer_t *);
struct repeating_timer { int64_t delay_us; void *user_data; repeating_timer_callback_t cb; };
bool add_repeating_timer_us(int64_t us, repeating_timer_callback_t cb, void *p, repeating_timer_t *t);
HEADER
cat > "$tmp/pc.h" <<'HEADER'
typedef struct PC { int adlib_enabled; } PC;
HEADER
cat > "$tmp/emu8950/emu8950.h" <<'HEADER'
#include <stdint.h>
typedef struct OPL { int32_t next; } OPL;
#define OPL_MAX_BATCH 16u
OPL *OPL_new(uint32_t clk, uint32_t rate);
void OPL_reset(OPL *opl);
void OPL_writeReg(OPL *opl, uint32_t reg, uint8_t val);
void OPL_calc_buffer_linear(OPL *opl, int32_t *buffer, uint32_t nsamples);
HEADER
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -DSOUND_FREQUENCY=44100 -I"$tmp" \
    "$tmp/adlib.c" "$here/adlib_tile_test.c" -o "$tmp/adlib_tile_test"
"$tmp/adlib_tile_test"
