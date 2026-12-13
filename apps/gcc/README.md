# GCC 2.95 native DOS driver (initial single-file mode)

Build this CMake project with the Pico SDK, as for `apps/fkas`. The build
stages the SDK directly in `apps/compiled`: `gcc.com`, `INCLUDE/` (original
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
short-name directory in the input drive root, removed after normal return.

Modes: `-E` preprocess, `-S` assembly, `-c` ordinary linkable ELF object,
default a standalone single-file ELF using fkas --standalone. Default output
is input basename with `.i`, `.s`, `.o`, `.elf` in the current directory.
Use `-v` for actual child commands, `-O0` to isolate optimizer problems.
`-I`, `-D`, `-U`, `-include` are sent via a TCC response file. The five
upstream optimizer workaround flags are preserved; the explicit optional
`-fomit-frame-pointer` is omitted to fit the DOS command-tail limit.
No multi-file linking, library search, automatic EZ conversion or compiler
response-file handling in this iteration. Existing `elf2ez` remains separate.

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
- Frank headers in `apps/compiled/INCLUDE` and `fkas.com`: GPL-3.0-or-later
  under the upstream Frank project license. The identical GPLv3 text is
  already tracked in [apps/fkas/LICENSE](../fkas/LICENSE). Sources:
  [Frank Dev v1.00 headers](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550/src/cc/include)
  and [fkas](../fkas/README.md).
- `CC1.EXE` (or `CC1.ELF`): GPL-2.0-or-later; the pinned upstream
  [GCC 2.95.3 source and COPYING](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550/third_party/gcc-2.95.3)
  and [port/build tools](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550/tools/gcc295).
- `tcc.com`: LGPL-2.1-or-later; see [apps/tcc/COPYING](../tcc/COPYING)
  and the sources in that directory.

The SDK staging script does not duplicate license texts in `apps/compiled`.
For a separately distributed binary package, include the applicable license
notices and provide corresponding source as required by each component's license.
