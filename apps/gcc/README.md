# GCC 2.95 native DOS driver (native multi-file mode)

Build this CMake project with the Pico SDK, as for `apps/fkas`. The build
stages the SDK directly in `apps/compiled/fdos/gcc`: `gcc.com`, `INCLUDE/` (original
Frank headers). The existing `tcc.com`, `fkas.com`,
`elf2ez.com` and `CC1.EXE` remain in that same directory; their builds or
updates are independent of this driver. Copy the required files and INCLUDE
to the SD card. `GCC_FRANK_DEV_DIR` can point to a local checkout of the
pinned upstream revision for offline header staging.

Add the SDK tools directory to PATH (for example `SET PATH=C:\GCC;%PATH%`).
From any DOS directory invoke `GCC -O2 TETRIS.C -o TETRIS.ELF`.
TCC, CC1 and FKAS are searched in the current directory and then PATH,
including .COM/.EXE/.ELF. They need not reside together. Set
`GCC_INCLUDE=C:\GCC\INCLUDE` to select Frank headers; otherwise the driver
uses `\GCC\INCLUDE` on its executable drive, then its adjacent INCLUDE.
Absolute input/output paths remove the executable-directory dependence of cc1.
The current directory is not changed. Temporary files live in a private
short-name subdirectory of DOS TEMP (then TMP, then `\TEMP` on the input
drive). The driver creates the base directory if needed, leaves it in
place, and removes its own files and subdirectory after success or normal
failure. A reset/hard lock can leave an orphan directory; existing directories
are never reused or automatically deleted. Use a short TEMP path such as
`C:\TEMP`: CC1's DOS command tail is limited to 126 bytes.

Modes: `-E` preprocess one C file, `-S` compile one C file to assembly,
`-c` assemble one C or assembly file to a linkable ELF object. Default mode
produces a standalone Frank ET_REL ELF. One C/assembly input uses fkas
--standalone, while multiple inputs, objects and archives use TinyCC's
relocatable linker (`-r -nostdlib -static -Wl,-d`). The latter requires the
updated TCC.COM and firmware (section-symbol offsets in ELF relocations).
Unresolved Frank imports remain for the native loader; COMMON is allocated
after merging. There is no FDOS startup code or implicit libc linkage.
Default output is the input basename with `.i`, `.s`, `.o` or `.elf` in the
current directory, or `a.elf` for multiple inputs.
Use `-v` for actual child commands, `-O0` to isolate optimizer problems.
`-I`, `-D`, `-U`, `-include` are sent via a TCC response file. The five
upstream optimizer workaround flags are preserved; the explicit optional
`-fomit-frame-pointer` is omitted to fit the DOS command-tail limit.
The pinned CC1 accepts five additional optimizer controls through GCC.COM:
`-f[no-]cse-follow-jumps`, `-f[no-]cse-skip-blocks`,
`-f[no-]expensive-optimizations`, `-f[no-]rerun-cse-after-loop` and
`-f[no-]force-mem`. The last spelling of each switch wins. They go only to
CC1, not TCC or FKAS. With explicit switches at `-O1`, four already-disabled
passes are no longer redundantly disabled on the command tail. Other
optimization levels and ordinary builds keep the existing arguments.
For example, `gcc -v -O1 -fexpensive-optimizations -S game.c` isolates that
flag on the working `-O1` baseline. It is not equivalent to full `-O2`.
The DOS 126-byte command-tail limit still applies; some combinations with
`-O2` or long TEMP paths cannot fit.
Link inputs can be `.c`, `.s`, `.o`, `.a`; static archives may also be named
via `-L dir -l name` in normal left-to-right order. Use compatible ARM Thumb
objects and indexed archives (TCC `-ar rcs libname.a member.o`); not DOS/x86
or hosted ARM libraries. `-E/-S/-c` require exactly one input. The driver
accepts one `@file` with whitespace-separated options, double quotes for
spaces, literal DOS backslashes, CRLF or LF, up to 16 KiB, 255 arguments
(including program name), and 64 link items; nested response files are not
supported. For example:

```bat
gcc -c util.c -o util.o
gcc main.c util.o -o demo.elf
tcc -ar rcs libutil.a util.o
gcc main.c -L. -lutil -o demo.elf
gcc @build.rsp
```

Automatic EZ conversion is not included; existing `elf2ez` remains separate.

The headers are fetched from FRANK Dev v1.00, verified against its pinned
Git blob IDs. They are for Frank ABI
programs, not the ordinary native FDOS SDK. Not all Frank API functions or
GCC 2.95 runtime helpers are implemented in firmware yet.

Other native applications can link `apps/api/dos_spawn.c` and include
`dos_spawn.h` for synchronous `dos_spawnv`/`dos_spawnvp`, `dos_find_program`
and bounded environment lookup. This module uses the existing DOS ABI;
no firmware API slots are added. Batch commands require a command shell.

## Component licenses and source provenance

- `gcc.com`: MIT; see the [repository license](../../LICENSE) and this directory.
- Frank headers in `apps/compiled/fdos/gcc/INCLUDE` and `fkas.com`: GPL-3.0-or-later
  under the upstream Frank project license. The identical GPLv3 text is
  already tracked in [apps/fkas/LICENSE](../fkas/LICENSE). Sources:
  [Frank Dev v1.00 headers](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550/src/cc/include)
  and [fkas](../fkas/README.md).
- `CC1.EXE` (or `CC1.ELF`): GPL-2.0-or-later; the pinned upstream
  [GCC 2.95.3 source and COPYING](https://github.com/rh1tech/frank-dev/tree/2d2c4c8fa77087b5edc42ab1616d78aec192b3b4/third_party/gcc-2.95.3)
  and [port/build tools](https://github.com/rh1tech/frank-dev/tree/2d2c4c8fa77087b5edc42ab1616d78aec192b3b4/tools/gcc295). At this
  commit the generated files of GCC are there and it builds; how, and what the
  file here is: [tools/cc1_build](../../tools/cc1_build/README.md).
- `tcc.com`: LGPL-2.1-or-later; see [apps/tcc/COPYING](../tcc/COPYING)
  and the sources in that directory.

The SDK staging script does not duplicate license texts in
`apps/compiled/fdos/gcc`.
For a separately distributed binary package, include the applicable license
notices and provide corresponding source as required by each component's license.
