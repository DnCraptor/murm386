# GCC 2.95 native DOS driver (initial single-file mode)

Build this CMake project with the Pico SDK, as for `apps/fkas`. The build
creates `apps/compiled/gcc.com` and a staged `GCC` directory in the build
folder with GCC.COM, TCC.COM, FKAS.COM and the original Frank headers.
Add CC1.EXE (the converted Frank compiler) or CC1.ELF from FRANK Dev v1.00.
Copy the directory to the SD card. `GCC_FRANK_DEV_DIR` can point to a local
checkout of the pinned upstream revision for offline header staging.

From any DOS directory invoke `C:\DEV\GCC\GCC.COM -O2 TETRIS.C -o TETRIS.ELF`.
The tools and INCLUDE are located relative to GCC.COM, not the input file.
TCC.COM can also be installed in `\TCC` on the compiler drive. Absolute
input/output paths remove the executable-directory dependence of cc1.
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
Git blob IDs and staged with the upstream license. They are for Frank ABI
programs, not the ordinary native FDOS SDK. Not all Frank API functions or
GCC 2.95 runtime helpers are implemented in firmware yet.
