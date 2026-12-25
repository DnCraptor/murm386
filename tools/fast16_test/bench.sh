#!/usr/bin/env bash
# bench.S -> bench_code.h (binutils for x86)
set -euo pipefail
cd "$(dirname "$0")"
t=$(mktemp -d)
as --32 bench.S -o "$t/b.o"
ld -m elf_i386 -Ttext 0 -e 0 --oformat binary "$t/b.o" -o "$t/b.bin"
python3 -I -c 'import sys
d = open(sys.argv[1], "rb").read()
print("/* bench.sh, from bench.S */")
for i in range(0, len(d), 16):
    print(", ".join("0x%02X" % b for b in d[i:i + 16]) + ",")' "$t/b.bin" > bench_code.h
rm -r "$t"
