# Sources from frank-dev

Files of [frank-dev](https://github.com/rh1tech/frank-dev) that programs in `apps/compiled` are built from, at the paths they have there. The builds took the first group from the network before; the languages were not here at all.

From v1.00, `ab53dbd`, unchanged (they are the same at 1.01):

| Here | Used by | Becomes |
|---|---|---|
| `src/cc/include` | `apps/gcc` (`stage_headers.py`), `apps/cc1`, `apps/fc`, the languages | `fdos/gcc/INCLUDE`; headers for the others |
| `src/cc/fkas.c`, `fkas.h` | `apps/fkas` | `fdos/gcc/fkas.com` |
| `src/lua`, `src/util`, `third_party/lua`, `third_party/cjson` | `apps/fc` | `fdos/fdlua.com` |
| `third_party/media` | `apps/fc` | `fdos/fdmedia.com` |

From 1.01, `2d2c4c8`, the languages that run as programs from the disk:

| Here | |
|---|---|
| `lang` | what joins each interpreter to the board, its `build.sh`, and `languages.ini` |
| `third_party/bbcbasic`, `micropython`, `quickjs`, `ulisp`, `p2c`, `pforth`, `wren`, `minijvm`, `perl`, `jimtcl`, `berry`, `s7` | the interpreters: BBC BASIC, MicroPython 1.30, QuickJS, uLisp 4.9c, p2c (Turbo Pascal to C), pForth, Wren 0.4, miniJVM (Java 8), Perl 5.40.2, Jim Tcl 0.84, Berry, s7 Scheme |
| `third_party/bgifonts`, `oldschool-pc-fonts` | fonts of Pascal's Graph unit |
| `frank-sdk/platform/dlmalloc.c` | Doug Lea's malloc, public domain, from [frank-sdk](https://github.com/rh1tech/frank-sdk) `df9a331`: the heap of the JVM |
| `tools/fkcc`, `tools/langs.sh` | the build; see below |
| `docs/languages.md` | frank-dev's guide to the languages |

Two files are changed, and say so at their top: `tools/fkcc` checks what a program takes from the firmware against murm386's tables (`src/compat/frank`), not frank-dev's; `tools/langs.sh` lays the result out in `apps/compiled/frankdev/lang`.

`CC1.EXE` has its own sources in `apps/cc1`.

## Building the languages

```sh
apps/frank-dev/tools/langs.sh              # all twelve, four minutes
apps/frank-dev/tools/langs.sh forth tcl    # some
```

It needs `arm-none-eabi-gcc` (14.2.Rel1 was used), `python3`, a C compiler for the host (Perl makes a table with it) and, for the class library of Java, `javac` and `jar` (JDK 21 was used). The output is `apps/compiled/frankdev/lang`: the interpreters as `.elf` files that the loader of the firmware links, `languages.ini`, and what some of them read at run time (Pascal's units and fonts, Forth's and Perl's libraries, Java's `minijvm_rt.jar`). Copy it to `\FRANKDEV\LANG` of the disk: Frank DEV Commander (`apps/fc`) finds the interpreters there by `languages.ini`. From the prompt: `SET FRANK_SCRIPT_KB=512`, then `C:\FRANKDEV\LANG\TCL.ELF PROGRAM.TCL`.

Calls for hardware that murm386 does not have (GPIO, I2C, SPI, PWM, Wi-Fi and sockets, music and sound files, pictures, tape) are answered by the firmware with "not supported" (`src/compat/frank/optional.h`).

## What runs

Tried in an emulator of the board (picoem, firmware v1.58, M2 without paging) with a program of one line that prints 6*7: each from the prompt, and each from Frank DEV Commander (`run C:\T\T.PL` in its command line, Wren by `wren C:\T\T.WRN`), on a card unpacked from the archive of `tools/programs_zip`. Not tried: a board, larger programs, graphics and sound, Enter on a file in a panel.

| Language | File | Result |
|---|---|---|
| BBC BASIC | `bbcbasic.elf` | 42 |
| MicroPython | `micropython.elf` | 42 |
| QuickJS | `quickjs.elf` | 42 |
| uLisp | `ulisp.elf` | 42 |
| Pascal | `p2c.elf` | 42 from Frank DEV Commander, which gives the C of p2c to TinyCC with `pascalrt.o` |
| Perl | `perl.elf` | 42 |
| Jim Tcl | `tcl.elf` | 42 |
| Berry | `berry.elf` | 42 |
| Wren | `wren.elf` | 42 |
| pForth | `pforth.elf` | 42; the first start compiles its dictionary, `forth\pforth.dic` |
| s7 Scheme | `scheme.elf` | 42 |
| Java | `java.elf` | 42 (`java.elf C:\T\T.CLASS`; Frank DEV Commander takes the DOS name only, `run C:\T\T~1.CLA`) |

The last four did not run with the firmware as it was. Three causes were in the firmware, `src/compat/frank` and the loader: the comparisons of doubles were given to programs in the wrong order (Wren), a pointer to just before a section was refused by the loader (Scheme), and there were no threads (miniJVM). pForth failed on the card of the test only, whose files had names in small letters. `java_frank.c` is altered here: it takes a DOS path, and the name of the class from the class file, as DOS has `Hello.class` as `HELLO~1.CLA`.

A `bye` in a file given to pForth ends it with the lines "INCLUDE error on line": that is pForth's own.

## Licenses

frank-dev's own files are GPL-3.0-or-later (`LICENSE`). Each interpreter is its authors' work under its own license; `THIRD-PARTY.md` lists them with where each text is.

To take a newer frank-dev, copy the same paths over these, put the two changes back and build the programs anew.
