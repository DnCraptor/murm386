# CC1.EXE from its sources

`apps/compiled/fdos/gcc/CC1.EXE` is GCC 2.95.3's C compiler proper for the board, target `thumb-coff`. Its sources and the port are in [frank-dev](https://github.com/rh1tech/frank-dev): `third_party/gcc-2.95.3` and `tools/gcc295`.

**The file in this repository** is frank-dev's own `sdcard/frankdev/gcc/cc1.elf`, converted with `elf2ez`: `tools/elf2ez /y -o CC1.EXE cc1.elf` gives it byte for byte (checked at frank-dev `2d2c4c8`, where that file is the same as at v1.00). It is the one that was tried on boards, so it stays.

**To build it yourself:**

```sh
tools/cc1_build/build.sh            # build/cc1/CC1.EXE
tools/cc1_build/build.sh apps/compiled/fdos/gcc
```

It takes frank-dev at `2d2c4c8`, the first commit where the generated files of GCC (`third_party/gcc-2.95.3/build`: `insn-*.c`, `genrtl.c`, `tm.h` and others) are in the repository; at v1.00 (`ab53dbd`) they are missing and `tools/gcc295/build.sh` does not get through. It needs `arm-none-eabi-gcc` (14.2.Rel1 was used), `python3`, `git` and `cmake`, and takes about a minute.

The result is not the same file: 1 074 046 bytes instead of 1 074 575, another compiler made it, and paths of the build are in it. It imports `system` besides the 53 functions of the other one (`toplev.c` calls it where a pass crashes); the firmware has it.

Checked in an emulator of the board (picoem, firmware v1.53, M2 without paging): with the built file `GCC -O1 HELLO.C -o H1.ELF` and `GCC -O2 HELLO.C -o H2.ELF` compile, assemble and link a small program with a loop, a function and `printf`, and both programs print the right sum. Not checked: a board, larger programs, and `-O2` on the file where it hangs (`docs/FRANK-TODO.md`); with one's own build that can be looked into now.
