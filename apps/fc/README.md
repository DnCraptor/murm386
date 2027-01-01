# Lua and the media viewer for Frank DEV Commander

The commander itself is in the firmware, the command `FDC`: [src/fdc](../../src/fdc/README.md).
FDLUA.COM and FDMEDIA.COM are programs that it starts, so their memory is
released on return.

## Build and install

From the Murm386 root with the Pico SDK, ARM GCC, a host C compiler, Python 3
and Git installed, run

    cmake -S apps/fc -B apps/fc/build -DCMAKE_BUILD_TYPE=Release
    cmake --build apps/fc/build --target fc

The default build and target fc both publish the following EZ commands to
apps/compiled/fdos. The intermediate ARM ELF objects stay in the build tree.

| Target | Output | Runtime |
| --- | --- | --- |
| fdlua | fdlua.com | Lua 5.4, fk bindings and cJSON via the FRANK EZ adapter |
| fdmedia | fdmedia.com | stb_image, dr_libs and HxCMod via the FRANK EZ adapter |

The build compiles the host tool from apps/elf2ez. On Windows use MinGW
GCC on PATH or specify -DELF2EZ_HOST_GCC=C:/path/to/gcc.exe. To use an
existing host converter with FRANK support set ELF2EZ_HOST_TOOL to its path.

CMake fetches rh1tech/frank-dev at ab53dbd596049701e0a99f84ee65feaacbfca550
(v1.00) for the sources and headers. For an offline build pass
-DFC_FRANK_DEV_DIR=C:/path/to/frank-dev at configure time. The source
tree is read-only. The Python step only adapts the Lua driver and bindings.

Copy both .com files to C:\FDC or to a directory of PATH. They require the
RP2350 firmware with FRANK EZ named imports.

FDLUA.COM sets the FRANK working directory from the absolute script path
received from FDC. The Lua REPL keeps the default application directory.
The separate .ELF interpreters use FRANK_SCRIPT_KB from the INI.
The matching loader resolves relative file calls from the script directory
and allocates stacks over 64 KiB in child-owned PSRAM, up to 512 KiB.
An older loader ignores the hint, uses 64 KiB and resolves paths from the
interpreter directory. Rebuild the firmware before testing the interpreters.
Unsupported hardware calls remain subject to Murm386's FRANK ABI. PicoMite
APP, UF2 generation/flashing, board setup, network and USB unmount services
of the original firmware are not implemented.
