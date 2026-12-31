# gcc 2.95.3 in frank-dev

Source: GNU `gcc-core-2.95.3.tar.gz` (2001-03-16, ftp.gnu.org/gnu/gcc/gcc-2.95.3).
Licence: GPL-2.0-or-later (`COPYING`).

Only the C compiler proper is used: `cc1` for the `thumb-coff` target, which makes
Thumb-1 code that the RP2350's Cortex-M33 runs. Its assembly output goes to frank-dev's
own assembler and linker, so neither COFF nor gas is needed. gcc 2.95's ARM ELF target
(`arm-elf`) makes ARM code only; Thumb-1 code came only as `thumb-coff`.

## What is here

- `gcc/`, `include/`: the upstream files cc1 compiles or includes, unchanged. That is
  the 120-odd files `tools/gcc295/build.sh` names or `-MMD` lists, not the whole tarball.
- `build/`: what `configure --target=thumb-coff` and the `gen*` programs made, from a
  build on Debian 3.1 i386 (gcc 3.3.5): `insn-*.c`, `insn-*.h`, `genrtl.[ch]`, `tm.h`,
  `config.h`, `options.h`, `tree-check.h`. These depend on the target only, not on the
  host. Two upstream files are here as the build directory had them: `obstack.c` and
  `splay-tree.c`.
- `build/auto-host.h`: rewritten for frank-dev's C library (configure's answers for
  Linux replaced). The host description otherwise stays `i386/xm-i386.h`, which fits
  the RP2350: 32-bit, little-endian.

## Changes

To the upstream files, each marked `frank-dev`:

| file | change |
|---|---|
| `gcc/config/arm/thumb.h` | `FLOAT_WORDS_BIG_ENDIAN` 0: doubles low word first, as the firmware's soft-float routines and C library (AAPCS) take them; gcc 2.95 had the FPA's order |
| `gcc/config/arm/thumb.h` | `SIZE_TYPE` `unsigned int`, `PTRDIFF_TYPE` `int`, as the AAPCS and TinyCC (which preprocesses for cc1) have them; were `long unsigned int` and `long int` (same size; the built-ins' prototypes disagreed with the headers) |
| `gcc/config/arm/thumb.h` | `HANDLE_PRAGMA_PACK_PUSH_POP`: `#pragma pack(push, n)` and `pack(pop)` (c-pragma.c's, generic), used by code written for today's compilers (SDLPoP's file formats) |
| `gcc/config/arm/thumb.h` | `PCC_BITFIELD_TYPE_MATTERS`: bit-fields laid out by their type, as in the AAPCS (the firmware's structures, TinyCC's) |
| `gcc/config/arm/thumb.c` | `arm_structure_size_boundary` 8 (tcoff.h's `STRUCTURE_SIZE_BOUNDARY`): a structure's size rounds to its members' alignment only, as in the AAPCS; gcc 2.95 made every structure a multiple of 4 bytes |

What frank-dev's C library lacks is in `tools/gcc295/`:

| file | what |
|---|---|
| `inc/frank_cc1.h` | included before every file: `alloca` as `__builtin_alloca`, `LOCALEDIR`, `TARGET_NAME`, `getpid()`, `getrusage()` (zeros: `-ftime-report` shows no times) |
| `inc/setjmp.h`, `setjmp.S` | `setjmp`/`longjmp` for the M33, with the FPU's callee-saved registers (fold-const.c and varasm.c recover from float traps with them) |
| `inc/signal.h` | `signal()` accepts a handler and never calls it |
| `getpwd.c` | `getpwd()` is `/` (debug output only) |
| `frank_libc.c` | `environ` (empty), `perror`, `strerror`, `sbrk` (memory report: 0) |

It is compiled with today's arm-none-eabi-gcc as `-std=gnu89` (the 1999 code calls
functions it has not declared) into a frank-dev program by `tools/fkcc`.

## Checked

`cc1.elf` on the board and the same cc1 built for i386 make byte-identical assembly
for a small file and for DOOM's `r_draw.c` (`-O2`).
