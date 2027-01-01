# Frank DEV Commander

The command `FDC` of the native shell. Both panels open in the current
directory, F10 returns to the prompt in the directory of the active one.

The panels, IDE, highlighters, language registry, viewer and dialogs are
adapted from [frank-dev v1.00](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550)
by Mikhail Matveev. License: GPL-3.0-or-later, see [COPYING](COPYING) and the
notices in the sources.

The look, the menus, the keys and the texts of the panels are those of Volkov
Commander 4.05 by Vsevolod V. Volkov, see [COPYING.VC](COPYING.VC).

`rt.c` is what it has of the C library and of DOS: its memory is from the pool
of XMS, its code runs on a stack there, and interrupts are made on the stack of
the shell. Its variables are in blocks (`FDC_STATE`), since one FDC can run in
a shell that another started.

A program does not run beside FDC: `fdc_leave()` notes it, `fdc_main()` returns,
all of the XMS is free, and when the program has ended FDC starts anew. What it
has to know then is in a block of DOS memory (`walk()` in `cmdr.c`). Only what
the editor builds and runs, and `FDMEDIA.COM`, run while FDC is there.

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

The bottom line shows what the function keys do, also with Shift, Ctrl and Alt.

| Keys | Action |
| --- | --- |
| Tab or Ctrl+I, arrows, PgUp/PgDn, Home/End | Change panel or selection |
| Enter | Open directory, run a program, project or script, do what FDC.EXT says, otherwise view |
| Ctrl+PgUp, Ctrl+PgDn, Ctrl+\ | One directory up, into the directory, to the root |
| Alt+letters | Search a name |
| Ins, gray +, - and *, Ctrl+M | Select, select or unselect by masks, invert, select again what the last operation used |
| F1, F2, Shift+F2 | Help, user menu, main user menu |
| F9 or Alt alone, Shift+F10 | Menus, the last one of them |
| F3, Alt+F3, Shift+F3 | Open media or view up to the first 4 MiB of a file, view it as text, ask for the name. F4 toggles hex, F7 searches UTF-8 bytes, F8 cycles encodings |
| F4, Shift+F4 | Open the built-in IDE on the selection, or a new window on a directory; ask for the name |
| F5, F6, F7, F8 | Copy, rename or move, create directory, delete. F10 in the first two is the tree |
| Ctrl+F5, Ctrl+F6, Ctrl+F8 | The same for the file under the cursor only |
| Ctrl+Enter, Ctrl+[, Ctrl+] | Insert the name, the left or the right path |
| Ctrl+E/X, Alt+F8, Ctrl+Y | Commands typed before, their list (Ctrl+Enter there: to the command line), clear line |
| Ctrl+F1, Ctrl+F2, Ctrl+P | Left, right, other panel on or off |
| Ctrl+O, Esc | Both panels on or off |
| Ctrl+L, Ctrl+U, Ctrl+R | Information, swap panels, refresh |
| Ctrl+A, Ctrl+C, Ctrl+F, Ctrl+H | Attributes, compare directories, filter, hidden and system files |
| Ctrl+B, Alt+F9 | Key bar, 25 or 50 lines |
| Alt+F1/F2 | Choose drive for left/right panel |
| Alt+F5, Alt+F6, Alt+F7, Alt+F10 | Memory, sizes of directories, find files by name and text, tree |
| Shift+F9 | Save the setup |
| F10 | Confirm exit |

The mouse: a click moves the cursor, a double one is Enter, the right button
selects. The top line opens the menus, the key bar is the keys.

## Files of the setup

They are in `C:\FDC` of the disk that DOS came from, or in its root if there is
no such directory.

* `FDC.INI`: the views, sorting and directories of the panels and the options.
  Shift+F9 writes it; nothing is written without it.
* `FDC.MNU`: the user menu. One in the current directory goes first, and
  `VC.MNU` is read, too. Commands are after a blank:

      F1: Show the file
         type !.!
      D:  Directory of the disk
         !:
         dir \

* `FDC.EXT`: what Enter does, one line for an extension: `txt: edit !.!`

`!.!` is the file under the cursor, `!` the same without the extension, `!:` its
drive, `!\` its directory, `!!` is a `!`. Each line runs in a shell of its own, so
SET has no effect on the next one.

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

The FDC command line accepts 122 CP866 bytes. Panels use long
names (on a CD those of DOS) and 80 columns by 25 to 50 rows. Programs start by
their short names, and `FDC.MNU` and `FDC.EXT` give them short ones, too. Editor contents are UTF-8. The TinyCC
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
