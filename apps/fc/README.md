# Frank DEV Commander for Murm386

FDC.COM is a native DOS application for Murm386. Both panels open in the
current directory. F10 returns to DOS in the active directory. Lua and media
run as separate EZ processes so their memory is released on return.

The panels, IDE, highlighters, language registry, viewer and dialogs are
adapted from [frank-dev v1.00](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550)
by Mikhail Matveev. See COPYING and the notices in the sources.

## Build and install

From the Murm386 root with the Pico SDK, ARM GCC, a host C compiler, Python 3
and Git installed, run

    cmake -S apps/fc -B apps/fc/build -DCMAKE_BUILD_TYPE=Release
    cmake --build apps/fc/build --target fc

The default build and target fc both publish the following EZ commands to
apps/compiled/fdos. The intermediate ARM ELF objects stay in the build tree.

| Target | Output | Runtime |
| --- | --- | --- |
| fdc | fdc.com | Native DOS CRT and API |
| fdlua | fdlua.com | Lua 5.4, fk bindings and cJSON via the FRANK EZ adapter |
| fdmedia | fdmedia.com | stb_image, dr_libs and HxCMod via the FRANK EZ adapter |

The build compiles the host tool from apps/elf2ez. On Windows use MinGW
GCC on PATH or specify -DELF2EZ_HOST_GCC=C:/path/to/gcc.exe. To use an
existing host converter with FRANK support set ELF2EZ_HOST_TOOL to its path.
The fdhelpers target builds just fdlua and fdmedia.

CMake fetches rh1tech/frank-dev at ab53dbd596049701e0a99f84ee65feaacbfca550
(v1.00) for the sources and headers. For an offline build pass
-DFC_FRANK_DEV_DIR=C:/path/to/frank-dev at configure time. The source
tree is read-only. The Python step only adapts the Lua driver and bindings.

Copy all three .com files together to the DOS tools directory. Update them
as a set. This FDC looks for FDLUA.COM and FDMEDIA.COM. The two companions
require the RP2350 firmware with FRANK EZ named imports.
Add TCC.COM and FKAS.COM there or to PATH. Use the Frank headers
in apps/compiled/fdos/gcc/INCLUDE. Set GCC_INCLUDE or use \GCC\INCLUDE on TCC's
drive or INCLUDE next to TCC.COM. The FDOS headers from \TCC\INCLUDE
serve a different ABI. GCC.COM uses the existing Murm386 GCC installation.

Keep the archive's \FRANKDEV\LANG tree intact for Pascal and Java resources.
The language registry searches FRANK_LANG (a DOS directory), then
\FRANKDEV\LANG, \DEV\LANG and \LANG on the starting drive. It accepts
LANGUAGES.INI, LANGUA~1.INI or LANG.INI. Without the INI the stock
associations are built in. Use the DOS short name MICROP~1.ELF or a
MICROPY.ELF copy for MicroPython. Ctrl+R reloads the registry on the
active drive. Type lang to see the resolved programs and stack requests.

## Keys

| Keys | Action |
| --- | --- |
| Tab, arrows, PgUp/PgDn, Home/End | Change panel or selection |
| Enter | Open directory, run a program, project or script, otherwise view |
| Ins, keypad +, - and * | Mark, select or unselect by mask, invert file marks |
| F1, F2 or F9 | Help, panel menu |
| F3 | Open media or view up to the first 4 MiB of a file. F4 toggles hex, F7 searches UTF-8 bytes, F8 cycles encodings |
| F4 | Open the built-in IDE on the selection, or a new window on a directory |
| F5, F6, F7, F8 | Copy, rename or move, create directory, delete |
| Ctrl+Enter, Ctrl+E/X, Ctrl+Y | Insert name, command history, clear line |
| Ctrl+O, Ctrl+R, Ctrl+H | User screen, refresh, toggle hidden and system files |
| Ctrl+F3 through Ctrl+F6 | Sort by name, extension, date or size |
| Alt+F1/F2, Alt+letter | Choose drive for left/right panel, jump to a name |
| F10 | Confirm exit |

## IDE and command line

* F2 saves. F3 opens another buffer. F6 cycles through up to nine windows.
  F10 opens the menus, Alt+X returns to the panels.
* F9 builds a sibling .ELF. Alt+F9 compiles a single file to .O.
  Ctrl+F9 saves changed files and runs with the Run / Arguments settings.
  Compile / Primary file selects a .RSP for a multi-file project.
  Alt+F8 and Alt+F7 navigate compiler messages with file and line numbers.
* Enter on a source or project and run FILE [args] build a temporary ELF
  in the source folder. Existing ELF files are preserved. F9 and Alt+F9
  ask before replacing a build. The source directory must be writable.
* edit [FILE], view FILE, play FILE, lang, lua [FILE], python [FILE] and
  other INI command names are handled inside FDC. tcc, gcc and fkas invoke
  the installed DOS tools. Other commands and shell redirections go through
  COMMAND.COM /C. Ctrl+O shows the last output. Set PATH before starting FDC.
* F3 or Enter handles BMP, GIF (first frame), JPG, PNG, TGA, WAV, MP3, FLAC
  and MOD. Space switches fit/actual size or pauses playback. Arrows pan
  an image, Left/Right seek ten seconds in non-MOD audio. +/- adjust volume.
  Esc exits. Playback is foreground only. Images and modules must fit RAM.

The FDC command line accepts 122 CP866 bytes. Panels use DOS 8.3 names
and 80 columns by 25 to 50 rows. Editor contents are UTF-8. The TinyCC
project reader accepts up to 16 KiB and 256 arguments, including # comments,
quoted names, -D, -U, -I, -include, -w and -std=. It reserves the build mode
and output name. Use the tool directly for other switches.

FDLUA.COM sets the FRANK working directory from the absolute script path
received from FDC. The Lua REPL keeps the default application directory.
The separate .ELF interpreters use FRANK_SCRIPT_KB from the INI.
The matching loader resolves relative file calls from the script directory
and allocates stacks over 64 KiB in child-owned PSRAM, up to 512 KiB.
An older loader ignores the hint, uses 64 KiB and resolves paths from the
interpreter directory. Rebuild the firmware before testing the interpreters.
Unsupported hardware calls remain subject to Murm386's FRANK ABI. PicoMite
APP, UF2 generation/flashing, board setup, network and USB unmount services
of the original firmware are not implemented by this DOS application.

## Smoke test

Open GAMES\ZOPA\ZOPA.RSP with F4. F9 should create ZOPA.ELF. Ctrl+F9
should build and start the project without replacing that ELF. Return
with Alt+X and press Enter on the ELF. Try the same with ZX\ZX.RSP.
Build EXAMPLES\BAD.C and jump to the diagnostic with Alt+F8. Run
EXAMPLES\HELLO.LUA with two arguments, then check lang and try a script
from a different directory than its interpreter.
