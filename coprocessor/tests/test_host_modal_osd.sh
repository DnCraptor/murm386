#!/bin/sh
# Host-native test; no Pico SDK or device needed. Override CC/CFLAGS as desired.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/pico" "$tmp/hardware"
cat > "$tmp/pico.h" <<'HEADER'
#pragma once
#define __not_in_flash(x)
#define __time_critical_func(x) x
HEADER
printf '#pragma once\n#include <pico.h>\n' > "$tmp/pico/stdlib.h"
printf '#pragma once\n' > "$tmp/hardware/pio.h"
printf '#pragma once\n' > "$tmp/hardware/dma.h"
# BOARD_CONFIG_H bypasses the board pin/clock header; the renderer is not
# called here. All VGA/EXT/OSD interfaces and implementation files are real.
${CC:-cc} ${CFLAGS:--O2} -std=c11 -Wall -Wextra -Werror \
    -DMURM_EXT_HOST -DBOARD_CONFIG_H -DVGA_SHIFT_PICTURE=0 \
    -I"$tmp" -Isrc -Idrivers/vga -Icoprocessor \
    drivers/vga/vga_osd.c coprocessor/ext_host_osd.c \
    coprocessor/tests/test_host_modal_osd.c -o "$tmp/test_host_modal_osd"
"$tmp/test_host_modal_osd"
for mode in early-fault active-fault restore-fault; do
    "$tmp/test_host_modal_osd" "$mode"
done
