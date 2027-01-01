# Frank DEV Commander

The command `FDC` of the native shell. Both panels open in the current
directory, F10 returns to the prompt in the directory of the active one.

The panels, IDE, highlighters, language registry, viewer and dialogs are
adapted from [frank-dev v1.00](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550)
by Mikhail Matveev. License: GPL-3.0-or-later, see [COPYING](COPYING) and the
notices in the sources.

`rt.c` is what it has of the C library and of DOS: its memory is from the pool
of XMS, its code runs on a stack there, and interrupts are made on the stack of
the shell. Its variables are in blocks (`FDC_STATE`), since one FDC can run in
a shell that another started.

## Programs and languages

Languages are not in the firmware. FDC looks for `FDLUA.COM`, `FDMEDIA.COM`
(pictures and sound, both from [apps/fc](../../apps/fc)), `TCC.COM`, `FKAS.COM`,
`GCC.COM` and interpreters in `C:\FDC` (on the disk that DOS came from) and in
`PATH`. TinyCC needs the Frank headers of apps/compiled/fdos/gcc/INCLUDE: in
the directory that `GCC_INCLUDE` names, in \GCC\INCLUDE on its drive, or in
INCLUDE beside TCC.COM. The headers of \TCC\INCLUDE are for another ABI.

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

## Smoke test

Open GAMES\ZOPA\ZOPA.RSP with F4. F9 should create ZOPA.ELF. Ctrl+F9
should build and start the project without replacing that ELF. Return
with Alt+X and press Enter on the ELF. Try the same with ZX\ZX.RSP.
Build EXAMPLES\BAD.C and jump to the diagnostic with Alt+F8. Run
EXAMPLES\HELLO.LUA with two arguments, then check lang and try a script
from a different directory than its interpreter.
