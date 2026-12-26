#!/usr/bin/env bash
# Differential test of src/fdos/xlat against an XRIP-equivalent interpreter.
# Linux/WSL: needs gcc-arm-linux-gnueabihf and qemu-user (or an ARM host).
#
#   tools/xlat_test/run.sh [programs] [first-seed]
#
# XLAT_LOCKSTEP=1  check the state after every translated run (slower)
# XLAT_SMC=1       make every program write into its own code
# XLAT_KEEP=1      no cache flush between programs (the ring cache evicts)
# First: the shift and MUL/DIV helpers against the reference (--shift), then
# hand-made regions (regions.log: REP CMPS/SCAS, shifts, CALL/RET, MUL/DIV, SP,
# segment registers, far and indirect transfers, PUSHA/POPA, ENTER/LEAVE, flags,
# x87). The x87 is murm386's fpu.c (tools/xlat_test/fpu_glue.c).
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${TMPDIR:-/tmp}/xlat_test"
${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror -Isrc \
    tools/xlat_test/periodic_test.c -o "$out-periodic"
"$out-periodic"
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-parameter \
    -Isrc -Itools/fast16_test/stub tools/xlat_test/pit_idle_test.c src/i8254.c -o "$out-pit-idle"
"$out-pit-idle"
${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat \
    tools/xlat_test/pm32_decode_test.c src/fdos/xlat/pm32_decode.c -o "$out-pm32-decode"
"$out-pm32-decode"
# PWB2 capture core and its reader (writes test.bin in a scratch directory)
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat \
    tools/xlat_test/workload_test.c -o "$out-workload"
(mkdir -p "$out-workload.d" && cd "$out-workload.d" && "$out-workload" &&
 python3 -I "$OLDPWD/tools/xlat_test/read_pm32_workload.py" test.bin >/dev/null)
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat \
    tools/xlat_test/pm32_compact_test.c -o "$out-pm32-compact"
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat \
    tools/xlat_test/pm32_mpu_policy_test.c -o "$out-pm32-mpu-policy"
"$out-pm32-mpu-policy"
"$out-pm32-compact"
${CC:-cc} -std=c11 -O2 -Wall -Wextra -DXLAT_HOST_TEST -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/pm32_native_test.c src/fdos/xlat/pm32_native.c \
    src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c -o "$out-pm32-native-host"
# PM32 cache at both arena sizes, with the built-in admission threshold and
# with eight cold samples (the earlier policy; keeps the cold path tested)
for arena in 32768 262144; do
    for hot in "" "-DPM32_HOT_THRESHOLD=8u"; do
        ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -DXLAT_HOST_TEST -DXLAT_PM32=1 \
            -DXLAT_PM32_ARENA_SIZE=${arena}u $hot -Isrc/fdos/xlat -Isrc \
            tools/xlat_test/pm32_cache_test.c src/fdos/xlat/pm32_cache.c \
            src/fdos/xlat/pm32_native.c src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c \
            -o "$out-pm32-cache-host"
        "$out-pm32-cache-host"
    done
done
# Exercise the opt-in preset without changing the normal cache matrix.
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -DXLAT_HOST_TEST -DXLAT_PM32=1 \
    -DXLAT_PM32_POLL_AB=1 -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/pm32_cache_test.c src/fdos/xlat/pm32_cache.c \
    src/fdos/xlat/pm32_native.c src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c \
    -o "$out-pm32-cache-host"
"$out-pm32-cache-host"
"$out-pm32-native-host"
${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror -Isrc \
    tools/xlat_test/pcsample_test.c -o "$out-pcsample"
"$out-pcsample"
${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/load_registry_test.c -o "$out-load-registry"
"$out-load-registry"
${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror -Isrc/fdos/xlat \
    tools/xlat_test/switch_test.c -o "$out-switch"
"$out-switch"
arm-linux-gnueabihf-gcc -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/xlat_test.c tools/xlat_test/fpu_glue.c src/fpu.c src/fdos/xlat/*.c \
    -lm -o "$out"
run=()
[[ "$(uname -m)" == arm* || "$(uname -m)" == aarch64 ]] || run=(qemu-arm)
arm-linux-gnueabihf-gcc -std=c11 -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_PM32_POLL_AB=1 -Isrc/fdos/xlat -Isrc tools/xlat_test/pm32_native_test.c \
    src/fdos/xlat/pm32_native.c src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c -o "$out-pm32-native-arm"
"${run[@]}" "$out-pm32-native-arm"
# Same, with one cold stub per region: guards and budget exits inline
arm-linux-gnueabihf-gcc -std=c11 -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_PM32_POLL_AB=1 -DPM32_COLD_STUBS=1u -Isrc/fdos/xlat -Isrc tools/xlat_test/pm32_native_test.c \
    src/fdos/xlat/pm32_native.c src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c -o "$out-pm32-native-inline"
"${run[@]}" "$out-pm32-native-inline"
arm-linux-gnueabihf-gcc -std=c11 -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_PM32=1 -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/pm32_cache_test.c src/fdos/xlat/pm32_cache.c \
    src/fdos/xlat/pm32_native.c src/fdos/xlat/pm32_decode.c src/fdos/xlat/arm_emit.c \
    -o "$out-pm32-cache-arm"
"${run[@]}" "$out-pm32-cache-arm"
"${run[@]}" "$out" --compile-irq
"${run[@]}" "$out" --compile-resume
"${run[@]}" "$out" --compile-scheduler
"${run[@]}" "$out" --shift   # shift and MUL/DIV helpers
"${run[@]}" "$out" --replay tools/xlat_test/regions.log 300   # hand-made regions
"${run[@]}" "$out" "${1:-5000}" "${2:-1}"
# ring cache: a small arena and 4 region slots evict on every translation;
# no flush between programs (XLAT_KEEP)
arm-linux-gnueabihf-gcc -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_ARENA_SIZE=6144 -DXLAT_MAX_REGIONS=4 \
    -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/xlat_test.c tools/xlat_test/fpu_glue.c src/fpu.c src/fdos/xlat/*.c \
    -lm -o "$out-ring"
XLAT_KEEP=1 "${run[@]}" "$out-ring" "${1:-5000}" "${2:-1}"
# ring only: 64 slots in a small arena, the ring head evicts what it needs
arm-linux-gnueabihf-gcc -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_ARENA_SIZE=12288 \
    -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/xlat_test.c tools/xlat_test/fpu_glue.c src/fpu.c src/fdos/xlat/*.c \
    -lm -o "$out-ring2"
XLAT_KEEP=1 "${run[@]}" "$out-ring2" "${1:-5000}" "${2:-1}"
# Hybrid cache: exercise a small executable L1, L2 fallback, relocations,
# self-modifying code, and the expanded EXEC worklist.
arm-linux-gnueabihf-gcc -O2 -g -mthumb -march=armv7-a+fp -static -Wall -Wextra \
    -DXLAT_HOST_TEST -DXLAT_ARENA_SIZE=65536 -DXLAT_SRAM_ARENA_SIZE=4096 \
    -Isrc/fdos/xlat -Isrc \
    tools/xlat_test/xlat_test.c tools/xlat_test/fpu_glue.c src/fpu.c src/fdos/xlat/*.c \
    -lm -o "$out-hybrid"
"${run[@]}" "$out-hybrid" --precompile
"${run[@]}" "$out-hybrid" --hle
"${run[@]}" "$out-hybrid" --compile-resume
"${run[@]}" "$out-hybrid" --shift
XLAT_KEEP=1 XLAT_SMC=1 "${run[@]}" "$out-hybrid" "${1:-5000}" "${2:-1}"
# SB16 DMA request clock and host playout, AdLib render queue (host-only, mocked)
sh tools/xlat_test/run_sb16_dma_clock.sh
sh tools/xlat_test/run_adlib_tile.sh
