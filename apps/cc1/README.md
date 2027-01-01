# CC1: the C compiler proper of GCC 2.95.3

`apps/compiled/fdos/gcc/CC1.EXE` is built from the sources in this directory:

```sh
apps/cc1/build.sh
```

It needs `arm-none-eabi-gcc` (14.2.Rel1, the one the firmware is built with) and, once, `cmake` and a C compiler for `tools/elf2ez`. Ten seconds on four cores. The same sources and compiler give the same file wherever the repository lies: no path of the machine is in it.

## What is here

| | |
|---|---|
| `gcc-2.95.3/gcc`, `include` | the files of GNU `gcc-core-2.95.3.tar.gz` that `cc1` for the target `thumb-coff` needs, with frank-dev's five changes to `config/arm/thumb.h` and `thumb.c`; `gcc-2.95.3/PATCHES.md` lists them |
| `gcc-2.95.3/generated` | what `configure --target=thumb-coff` and GCC's `gen*` programs made: `insn-*.c`, `insn-*.h`, `genrtl.[ch]`, `tm.h`, `config.h` and others. In frank-dev this directory is `build`; here that name is ignored by git |
| `port` | what the C library of the board lacks: `setjmp`, `signal`, `getpwd`, `perror` and others |
| `build.sh` | compiles them against the headers of `apps/frank-dev/src/cc/include`, links one relocatable file, checks that the firmware has every function it takes (`src/compat/frank`), and converts it with `elf2ez` |

All of it but `build.sh` and this file is copied unchanged from [frank-dev](https://github.com/rh1tech/frank-dev) at `2d2c4c8` (1.01): `third_party/gcc-2.95.3` and `tools/gcc295`. `build.sh` has the list of files and the options of frank-dev's `tools/gcc295/build.sh` and `tools/fkcc`.

License: GPL-2.0-or-later, `gcc-2.95.3/COPYING`.

## Checked

In an emulator of the board (picoem, firmware v1.58, M2 without paging): `GCC -O1` and `GCC -O2` compile, assemble and link a small program with a loop, a function and `printf`, and both programs print the right sum.

Not checked: a board, larger programs, and `-O2` on the file where it hangs (`docs/FRANK-TODO.md`).

Until v1.57 `CC1.EXE` was frank-dev's own `sdcard/frankdev/gcc/cc1.elf`, converted with `elf2ez` (the same file byte for byte), 1 074 575 bytes. The one built here has 1 072 310: another compiler made it. It takes `system` from the firmware besides the 53 functions of the other one (`toplev.c` calls it where a pass crashes); the firmware has it.
