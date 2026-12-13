# Frank DEV Commander for Murm386

FDC.COM is a standalone native ARM DOS application. Both panels open in the
current directory. F10 returns to DOS in the active directory. No changes
to the firmware or external FRANK Dev checkout are needed for this build.

The panel code, viewer, dialogs, keyboard definitions, sorting and text
conversion come from [frank-dev v1.00](https://github.com/rh1tech/frank-dev/tree/ab53dbd596049701e0a99f84ee65feaacbfca550)
by Mikhail Matveev. This port uses the Murm386 native DOS runtime, BIOS
keyboard buffer and VGA text page. The adapted files retain the upstream
GPL-3.0-or-later notices. See COPYING.

## Build

From the Murm386 root with Pico SDK and ARM GCC configured as for apps/gcc

    cmake -S apps/fc -B apps/fc/build -DCMAKE_BUILD_TYPE=Release
    cmake --build apps/fc/build --target fc

The build checks unresolved symbols and publishes apps/compiled/fdc.com.
Copy this file to a DOS directory and run FDC.COM. It is a relocatable
ARM ELF for the Murm386 loader.

## Keys

| Keys | Action |
| --- | --- |
| Tab, arrows, PgUp/PgDn, Home/End | Change panel or selection |
| Enter | Open directory, run COM, EXE, ELF, BAT or CMD, otherwise view |
| Ins, keypad +, - and * | Mark, select or unselect by mask, invert file marks |
| F1, F2 or F9 | Help, panel menu |
| F3 | View up to the first 4 MiB. F4 toggles hex, F7 searches UTF-8 bytes, F8 cycles encodings |
| F4 | Invoke external EDIT through the command interpreter |
| F5, F6, F7, F8 | Copy, rename or move, create directory, delete |
| Ctrl+Enter, Ctrl+E/X, Ctrl+Y | Insert name, command history, clear line |
| Ctrl+O, Ctrl+R, Ctrl+H | User screen, refresh, toggle hidden and system files |
| Ctrl+F3 through Ctrl+F6 | Sort by name, extension, date or size |
| Alt+F1/F2, Alt+letter | Choose drive for left/right panel, jump to a name |
| F10 | Confirm exit |

FDC uses DOS 8.3 names from FindFirst/FindNext. The text interface uses
80 columns and 25 to 50 rows. Commands are sent to COMMAND.COM /C in
the active directory, with up to 122 CP866 bytes after the switch. Each
command runs in its own FCOM process. Environment changes made by SET in
the child are local to that child. Set PATH before launching FDC. EDIT must
be available separately. Ctrl+O shows the most recent command output.

The original IDE, in-memory build and run of source projects, media players,
hardware setup and UF2 flashing are outside this port. Source and response
files open in the viewer. Installed tools can be invoked on the command line.

## Smoke test

Use a disposable directory with two subdirectories and some text files.
Open one directory in each panel. Mark two files and copy with F5, then
rename a copy with F6. Repeat the copy and try Skip in the overwrite dialog.
Use F7 to make a test directory and F8 to remove it. Try F3, F4 inside the
viewer, Esc, DIR, Ctrl+O twice, then start a known working ELF using Enter.
Verify the panels and cursor return after the program exits. Quit with F10.
