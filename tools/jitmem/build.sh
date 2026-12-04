#!/bin/sh
# Builds JITMEM.COM with GNU binutils (x86).
set -e
cd "$(dirname "$0")"
as --32 -o jitmem.o jitmem.s
ld -m elf_i386 -Ttext=0x100 -e _start --oformat binary -o JITMEM.COM jitmem.o
rm -f jitmem.o
ls -l JITMEM.COM
