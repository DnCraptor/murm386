#!/usr/bin/env bash
# apps/cc1/build.sh: CC1.EXE, the C compiler proper of GCC 2.95.3 (target
# thumb-coff), from the sources here into apps/compiled/fdos/gcc.
#   apps/cc1/build.sh [-j N]
# Needs arm-none-eabi-gcc (14.2.Rel1 is what the firmware is built with) and,
# for elf2ez on the host, cmake and a C compiler.
# The list of files and the options are those of frank-dev's
# tools/gcc295/build.sh and tools/fkcc; see README.md.
# SPDX-License-Identifier: GPL-2.0-or-later (as gcc)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
gcc="$here/gcc-2.95.3"
port="$here/port"
include="$root/apps/compiled/fdos/gcc/INCLUDE"      # the headers of the board's C library
out="$root/apps/compiled/fdos/gcc"
work="$here/build"                                  # (ignored by git)
jobs="$(nproc 2>/dev/null || echo 4)"
[[ "${1:-}" != -j ]] || jobs="$2"
mkdir -p "$work/obj"

flags=(-mcpu=cortex-m33 -mthumb -mfloat-abi=softfp -mfpu=fpv5-sp-d16 -ffreestanding -nostdinc -isystem "$include"
    -fno-common -fno-pic -fno-short-enums -fno-unwind-tables -fno-asynchronous-unwind-tables -D__FRANKDEV__ -D__RP2350__
    -O2 -w -std=gnu89 -DIN_GCC -DCROSS_COMPILE -DHAVE_CONFIG_H -I"$port/inc" -include "$port/inc/frank_cc1.h"
    -I"$gcc/generated" -I"$gcc/gcc" -I"$gcc/gcc/config" -I"$gcc/include"
    # no path of this machine in the file: the same sources give the same CC1.EXE anywhere
    -ffile-prefix-map="$here"=. -ffile-prefix-map="$root"=.)
names="toplev version tree print-tree stor-layout fold-const function stmt except expr calls expmed explow optabs
 intl varasm rtl print-rtl rtlanal emit-rtl genrtl real dbxout sdbout dwarfout dwarf2out xcoffout bitmap alias gcse
 integrate jump cse loop unroll flow stupid combine varray regclass regmove local-alloc global reload reload1 caller-save
 insn-peep reorg sched final recog reg-stack insn-opinit insn-recog insn-extract insn-output insn-emit lcm
 profile insn-attrtab thumb getpwd convert mbchar dyn-string splay-tree graph sbitmap resource hash
 c-parse c-lang c-lex c-pragma c-decl c-typeck c-convert c-aux-info c-common c-iterate obstack setjmp frank_libc"

objects=()
pids=()
for name in $names; do
    source=""
    for at in "$port/$name.c" "$port/$name.S" "$gcc/generated/$name.c" "$gcc/gcc/$name.c" "$gcc/gcc/config/arm/$name.c"; do
        [[ ! -f "$at" ]] || { source="$at"; break; }
    done
    [[ -n "$source" ]] || { echo "cc1: no source for $name" >&2; exit 1; }
    objects+=("$work/obj/$name.o")
    arm-none-eabi-gcc "${flags[@]}" -c "$source" -o "$work/obj/$name.o" & pids+=($!)
    while (( $(jobs -rp | wc -l) >= jobs )); do wait -n; done
done
for pid in "${pids[@]}"; do wait "$pid"; done

# One section of each kind, as the loader of the board wants them
cat > "$work/merge.ld" <<'LD'
SECTIONS {
  .text : { *(.text .text.* .gnu.linkonce.t.*) }
  .rodata : { *(.rodata .rodata.* .gnu.linkonce.r.*) }
  .data : { *(.data .data.* .gnu.linkonce.d.*) }
  .bss : { *(.bss .bss.* .gnu.linkonce.b.* COMMON) }
}
LD
arm-none-eabi-ld -r -T "$work/merge.ld" -o "$work/merged.o" "${objects[@]}"
arm-none-eabi-objcopy -R .ARM.attributes -R .comment -R .note.GNU-stack -R .ARM.exidx -R .ARM.extab "$work/merged.o" "$work/cc1.elf"

# What it takes from the firmware must be there: the names in the tables of src/compat/frank
known="$(cat "$root"/src/compat/frank/*.c | grep -oE '"[A-Za-z_][A-Za-z0-9_]*"|\bF\([A-Za-z_][A-Za-z0-9_]*\)' | tr -d '"' | sed -E 's/^F\((.*)\)$/\1/' | sort -u)"
missing=0
for symbol in $(arm-none-eabi-nm -u "$work/cc1.elf" | awk '{print $2}'); do
    grep -qx "$symbol" <<< "$known" || { echo "cc1: the firmware does not have $symbol" >&2; missing=1; }
done
[[ $missing == 0 ]] || exit 1

[[ -x "$root/tools/elf2ez" ]] || (cd "$root/apps/elf2ez" && ./build-host.sh >/dev/null)
"$root/tools/elf2ez" /y -o "$out/CC1.EXE" "$work/cc1.elf" | tail -n 1
ls -l "$out/CC1.EXE"
