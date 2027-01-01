#!/usr/bin/env bash
# The CPU against a real 386, on ARM code under qemu-user (as tools/fast16_test).
#   tools/sst_test/run.sh FOLDER [first letters of the files]   XRIP, then the fast interpreters
#   tools/sst_test/run.sh --rom test386.bin                     the ROM of test386.asm
# FOLDER: v1_ex_real_mode of github.com/SingleStepTests/80386 (or the tests of
# 80286) with 80386.csv and revocation_list.txt beside the files or one level
# up. Files that are still .MOO.gz are unpacked beside themselves (1.6 GB).
# -v after run.sh: the first three failures of each file.
# README.md has what is known to differ.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/sst_test"
arm-linux-gnueabihf-gcc -g -O2 -mthumb -march=armv7ve+fp -mtune=cortex-m33 -static -no-pie -fno-pie -fno-stack-protector -w \
    -DNO_PAGING -DFAST16=1 -DFAST32=1 -DFAST16_COUNT -DFPU_TEST_POPS -I"$here/../fast16_test/stub" -I"$here/../../src" \
    "$here/sst_test.c" "$here"/../../src/xrip386/fast16_m33.S "$here"/../../src/xrip386/fast32_m33.S \
    "$here"/../../src/xrip386/fast32p_m33.S "$here/../../src/fpu.c" -lm -Wl,-z,noexecstack -o "$out"
options=()
while [[ "${1:-}" == -v || "${1:-}" == -n ]]; do
    options+=("$1"); [[ "$1" != -n ]] || { options+=("$2"); shift; }
    shift
done
if [[ "${1:-}" == --rom ]]; then
    qemu-arm "$out" --rom "$2" | tail -n 4 || true
    qemu-arm "$out" -f --rom "$2" | tail -n 4 || true
    exit
fi
folder="${1:?the folder with the tests}"
for name in 80386.csv revocation_list.txt; do
    [[ -e "$folder/$name" || ! -e "$folder/../$name" ]] || cp "$folder/../$name" "$folder/"
done
find "$folder" -maxdepth 1 -name "${2:-}*.MOO.gz" -print0 | xargs -0 -r -P "$(nproc)" -n 16 gzip -dk 2>/dev/null || true
status=0
# (XRIP says what it divides when the quotient does not fit)
qemu-arm "$out" "${options[@]}" "$folder" ${2:+"$2"} | grep -v '^\[op_' & first=$!
qemu-arm "$out" -f "${options[@]}" "$folder" ${2:+"$2"} | grep -v '^\[op_' | tail -n 2 || status=1
wait "$first" || status=1
exit "$status"
