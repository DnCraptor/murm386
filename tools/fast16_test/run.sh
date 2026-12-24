#!/usr/bin/env bash
# fast16 (src/xrip386/fast16_m33.S) against XRIP's run_instructions() on
# random real-mode programs, on ARM code under qemu-user.
#   tools/fast16_test/run.sh [programs per CPU] [seed]
#   tools/fast16_test/run.sh --bench     ARM instructions per x86 instruction
set -euo pipefail
cd "$(dirname "$0")"
out="${TMPDIR:-/tmp}/fast16_test"
arm-linux-gnueabihf-gcc -g -O2 -mthumb -march=armv7ve+fp -mtune=cortex-m33 -static -no-pie -fno-pie \
    -fno-stack-protector -w -DNO_PAGING -DFAST16=1 -DFAST16_COUNT -Istub -I../../src \
    fast16_test.c ../../src/xrip386/fast16_m33.S -Wl,-z,noexecstack -o "$out"
if [[ "${1:-}" == --bench ]]; then
    python3 -I count.py "$out" x
    python3 -I count.py "$out" f
    exit
fi
qemu-arm "$out" --irq
pids=()
for k in $(seq "$(nproc)"); do
    qemu-arm "$out" "${1:-25000}" $((${2:-1} + k * 10000000)) | grep -v '^\[op_' & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
