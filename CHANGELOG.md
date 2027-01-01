# Change log

Versions with a release have their date and a link. The numbers between them were given to builds for tests.

## v1.65 (2027-01-01)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.65)

- Native programs (`.ELF`), such as those that `FDC` builds and the languages of the archive, get long names from `readdir`. They had the short ones, `ANOTHE~1.TEX` for `Another long file name.text`.
- A long name of more than 65 characters was damaged when it was written, and not found when it came from a PC: one of its rows in the directory was marked as deleted. Such a file had its short name only. Its contents are as they were, and `REN` gives it a long name again.

## v1.64

- Left and Right in the three columns of `FDC` work as in Volkov Commander: in the last column the cursor stays where it is and the files move by a column, in the first one the same to the left. A click on the titles and on the line under the files does it, too.
- Long file names work everywhere on FAT disks. DOS has all calls of `AX=71xxh` that programs for Windows 95 know: search, create directories, rename and move, attributes and times, current directory, full names. A rename and a move write the new name first and remove the old one after it.
- A program that knows only short names and saves a file through a temporary one or a `.BAK` leaves the long name as it was.
- `FDC` shows long names, copies, moves, renames, finds, views, edits and starts files with them. A name that is not all in its column ends with `}`, the line under the files has more of it. Letters that the screen cannot show are `?` there and stay right on the disk.
- The prompt and its commands (`DIR`, `COPY`, `REN`, `DEL`, `MD`, `CD`, `RD /S`, `TYPE`, `IF EXIST`, `FOR`, `CALL`, redirection) and the start of programs take long names. Names with blanks go in quotes: `copy "My letter.text" "C:\Old letters"`. `DIR` has the long name after the short one and the size. `FOR` gives short names, after `LFNFOR ON` long ones.
- `IF EXIST` did not find a file whose name was in quotes, and `TRUENAME` did not take quotes.
- `*.htm` does not find `page.html` any more by its short name when it is a search for long names.

## v1.63

- With `VGA512` and the USB modem or a CD-ROM Quake found too little memory ("Only 5.1 megs of memory available"). XMS has 160 KB more than in v1.62 (64 KB more than in v1.61), with the modem 192 KB, and with a CD-ROM another 16 KB: tables of the traces and the modem's buffers are in the PSRAM under the addresses of display memory, which was not used.
- With paging, an access to an address from 64 MB on could go to another page with the same low bits of its number.

## v1.62

- Quake is about 3% faster with paging ([pull request 1](https://github.com/DnCraptor/murm386/pull/1) by rh1tech, measured there on an M2): x87 instructions that the FPU cannot do go from the traces to C directly, `REP MOVS` and `REP STOS` within a page run from them, traces without room in SRAM wait in PSRAM, and the run of pages that waits longest is in SRAM.

## v1.61

- `FDC` leaves PSRAM while a program runs that it started: the program gets as much XMS as from the prompt. It kept 160 KB and more for its data, and Quake did not start from it with "Only 5.0 megs of memory available". The panels, the command line and the history wait in a small block of DOS memory. FDC still has its memory while its editor builds and runs something, and while `FDMEDIA.COM` shows a file.
- Alt+F5 in `FDC` tells how much XMS a program gets, not what is free beside FDC.

## v1.60 (2027-01-01)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.60)

- `FDC` looks and works as Volkov Commander 4.05 does, by its sources (BSD license, `src/fdc/COPYING.VC`): its colours, pull-down menus (F9 or Alt), brief and full views, names in small letters with the extension in a column, the information panel, a key bar that changes with Shift, Ctrl and Alt, and its dialogs.
- New in `FDC`: search of a name by Alt and letters, find files by name and text, tree, sizes of directories, history, filter, attributes, compare directories, swap panels, each panel on or off, 25 or 50 lines, the mouse.
- `FDC.MNU` is the user menu of `FDC` (`VC.MNU` is read, too), `FDC.EXT` has programs for extensions, Shift+F9 saves the setup in `FDC.INI`. They are in `C:\FDC`, or in the root of the disk.

## v1.59

- Frank DEV Commander is in the firmware: the command `FDC` of the shell, as `WEB` and `WGET` are. It needs no file on the disk, and starts when there is neither `FDAUTO.BAT` nor `AUTOEXEC.BAT`. Lua (`FDLUA.COM`) and the viewer of pictures and sound (`FDMEDIA.COM`) stay programs, in `PATH` or in `C:\FDC`. `C:\FDC\FDC.COM` can go.
- `FDC` needs PSRAM. Its memory is from XMS and is free again when it ends. A program that it starts has about 20 KB of DOS memory less than one from the prompt: a second shell starts it.

## v1.58

- Programs packed with PKLITE 1.00 or 1.03 start above 64 KB, as those packed with EXEPACK do: started from the command line they hung, or stopped with `Divide overflow`. PKLITE 1.05 and later never needed it.
- Game Blaster (Creative Music System, two SAA1099): **Game Blaster (CMS)** in Win+F11, `Disabled` by default, at 220h or 240h; `gameblaster=` in `config.ini`.
- `tools/sst_test`: XRIP and the fast interpreters against a real 386, with the tests of SingleStepTests/80386 and the ROM of test386.asm. Its `README.md` has what differs.
- The CPU as a 386 has it, found with these tests: CF and OF after `SHL` and `SHR` of a byte by 16 or 24, and `IDIV` by a byte in the one case where a 386 raises no exception though the quotient does not fit.
- `CC1.EXE` of GCC is built from sources that are in this repository now, `apps/cc1`; it was frank-dev's file, converted. `apps/cc1/build.sh` makes it.
- The sources of frank-dev that `fkas.com`, `fdlua.com`, `fdmedia.com` and the headers of GCC are built from are in the repository, too: `apps/frank-dev`. Their builds took them from the network.
- The languages of frank-dev with their sources, `apps/frank-dev`, built into `apps/compiled/frankdev/lang` (`\FRANKDEV\LANG` of the disk): BBC BASIC, MicroPython, QuickJS, uLisp, Pascal (p2c), Perl, Jim Tcl and Berry run a small program in the emulator; Wren, pForth, s7 Scheme and Java do not yet, see the TODO in `README.md`. `fkas.com` and `gcc.com` are built anew from the sources here.
- Programs of frank-dev (`src/compat/frank`): comparisons of doubles were exported in the wrong order, so `a < b` was `a > b` for a program built with `fkcc`; Wren printed `-infinity` for 42.
- `printf` of such programs prints a double as C does: `%g` without the zeros at the end, and up to 17 digits, where it had nine decimals. `tools/format_test` compares it with the C library.
- They have threads, `fk_thread_start` and the others: the threads take turns where one of them waits. Java (miniJVM) starts with them.
- The loader takes a pointer to before the start or behind the end of a section; s7 Scheme was refused with "relocation failed, DOS error -11".
- Java takes the name of a class from its file: Frank DEV Commander starts `Hello.class` by its DOS name, `HELLO~1.CLA`.
- The archive of programs (`tools/programs_zip`) has the languages, `FRANKDEV\LANG`, their licenses in `LICENSES\LANG`, and a part about them in `MURM386.TXT`.

## v1.57

- Without `FDAUTO.BAT` and `AUTOEXEC.BAT`, DOS starts Frank DEV Commander if it is on the disk: `C:\FDC\FDC.COM`, or else `C:\FDC.COM`.

## v1.56

- Music from CD: the audio tracks of a CD-ROM image play through MSCDEX if a `.cue` or `.toc` with the same name lies beside it. Files `NAME01.iso`, `NAME02.cdr` and so on (from `bchunk`) play without one. Only with PSRAM.
- The mixer of the Sound Blaster has its volume for the CD.

## v1.55

- CD-ROM without drivers: if there is a CD-ROM in the disk manager (Win+F12), DOS gives it a letter and reads its discs by itself. `SSCDROM.SYS` (or another driver) in `CONFIG.SYS` and `SHSUCDX` or `MSCDEX` in `AUTOEXEC.BAT` can go; that also frees the memory they took. Without a CD-ROM there it takes no letter.
- The files with `-emm` have the manager of the expanded memory in the firmware: EMS 4.0, 2 MB, page frame D000. `LTEMM.EXE` in `CONFIG.SYS` can go.
- `DEL`, `REN` and changes of attributes on a CD-ROM drive are refused with `Access denied`, also with `SHSUCDX`.

## v1.54

- The list of files in the disk manager (Win+F12) has a scroll bar, too. Its mark for more files below was never to be seen.

## v1.53

- The settings (Win+F11) have a scroll bar: it shows which part of the list is in the window.

## v1.52 (2026-12-31)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.52)

- PSRAM and flash run as fast as the board takes them, without a setting: at each start the firmware takes the fastest clock that reads without a fault, up to 133 MHz for the PSRAM and 100 for the flash. It was 66 for both. By the model of the board Doom 1.9 takes 24 % less time so, and Quake 28 %.
- `psram_max_freq` and `flash_max_freq` in `config.ini` (**PSRAM Max Freq**, **Flash Max Freq** in Win+F11) are the limits for that, `Auto` without them. `psram_freq` and `flash_freq` are not read any more: the versions before saved 66 there without being asked. If you had a limit of your own there, set it again.
- If the memory test at power-on finds a fault, the limit of the PSRAM becomes 66 MHz, and the board starts again. If the first start with `Auto` does not come to DOS, the next one sets both limits to 66 MHz.
- With another clock of the processor than 504 MHz (`cpu_freq`, files without `HSTX`) PSRAM and flash are as fast, too.

## v1.51

- PSRAM and flash have `Auto` in Win+F11, and it is the default.

## v1.50 (2026-12-30)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.50)

Batch files, as in DOS now:

- `CALL` runs programs and commands of the shell, too: `CALL GAME.EXE`, `CALL SET X=1`. It did only batch files, and nothing at all at the prompt.
- A batch file that starts another one without `CALL` ends there. It went on with its next line after the other one, and files that start each other stopped with `Out of memory` after eight. Check your `AUTOEXEC.BAT`: what stands below such a line needs a `CALL` before the name.
- A line that is longer than 126 characters with its variables is left out with `Line too long.`, and the file goes on. It ended there.
- `%1` to `%9`: `,`, `;` and `=` separate the parameters, as a space does. A parameter with one of them needs quotes: `CALL X "A=B"`.
- `NAME` without an extension: `NAME.COM`, `NAME.EXE` and `NAME.BAT` of one directory come before those of the next one in `PATH`. A program anywhere in `PATH` came before `NAME.BAT` of the current directory.
- `ERRORLEVEL` stays as the last program left it when a batch file is started by its name without `.BAT`; it was 2 then.
- `LH NAME.BAT` works with the extension, too.

Disks:

- `VOL` shows the serial number of the disk, not 0000-0000: INT 21h, AH=69h did not work.

## v1.49

- There is no empty line any more before the output of a program, which came into the file of `PROGRAM > FILE`, too.
- In the files without `p` after the board: a program starts from many levels of `CALL`, `FOR` and `COMMAND /C`. Before, there was `native stack low` and `Bad command or filename` after a few of them. The shell has its copies of guest memory in the heap now, not on the stack.
- `tools/shell_test`: a test of the shell for the board, `C:\SHTEST\RUN.BAT`.

## v1.48

The command shell:

- `FOR %%F IN (A B C) DO` runs for each item, not only for the first one. The items may be separated by `,`, `;` and `=`, too, as in COMMAND.COM.
- `FOR %%F IN (*.TXT) DO` keeps its place when the command looks for files itself (`COPY`, `IF EXIST`, a `FOR` in a called batch file). For a pattern with a path, as `D1\*.TXT`, the variable has the path: `D1\A.TXT`. Directories and hidden files are left out.
- After `CALL X.BAT > FILE` the output goes back to the screen.
- `REN` leaves `%0` to `%9` alone.
- `CALL X.BAT | COMMAND` works when `X.BAT` has a pipe of its own.
- `SET /E NAME=COMMAND` sets the variable it was asked for.
- `SHIFT` moves `%1` to `%0`, too.
- What the shell prints does not end at a `$`, as the list of `ALIAS` did.

Only in the files without `p` after the board (guest RAM with paging):

- `REN` gives the file the name that was asked for. In v1.47 the file got the name of the `REN` before, and the first one that of the last command.
- `DIR NAME` for a directory shows it; in v1.47 it said `File not found`.
- `WHICH` looks in each directory of `PATH`, and `DEL *.*` asks about the right directory.

## v1.47 (2026-12-30)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.47)

Everything since v.1.38; v1.39 to v1.46 were not released.

### Speed

- **A new interpreter for 16-bit programs** (`fast16`, `src/xrip386/fast16_m33.S`): ARM assembly in SRAM instead of C in flash, for real mode, 16-bit protected mode, code in upper memory and x87. What runs often is translated into short pieces of ARM code, the *traces*.
- **A new interpreter for 32-bit programs** (`fast32`): DOS extenders with a flat address space (Doom), and with paging (Quake, CWSDPMI). It has traces, too, and does x87 on the FPU of the RP2350. The display memory a program does not use is lent to the traces.
- On one board (M2, 504 MHz, PSRAM 133 MHz and flash 100 MHz in the settings): Doom 1.9 with sound, `-timedemo demo1`, 1097 realtics, about 55 frames per second; Doom 286, `-nosound -timedemo demo1`, 70 frames per second, a little more than 3 with the builds of mid-December; Quake shareware, `-nosound +timedemo demo1`, 14.7 frames per second.
- The interpreters are the default (`JITMODE 2`). `JITMODE 0` is the translator of v.1.38; `JITMODE 1` leaves out the traces.
- `JITMODE` and `JITMEM` are commands of the shell (`docs/JIT-commands.md`). The programs `JITMODE.COM` and `JITMEM.COM` of older disks can be deleted.
- The firmware with paging has `fast16`, too: always with PSRAM, without it for the adapters with up to 128 KiB of video memory. Pages are 1 KiB instead of 2 KiB, the page to replace is chosen better, `REP MOVS`, `REP STOS` and XMS moves go by blocks.
- SD card: High Speed (50 MHz at 504 MHz) on M1, M2 and PC. Commands and data are checked by CRC, what was wrong is repeated, and the clock goes down after a few errors. Sequential reads go on by DMA.
- DOS follows FAT chains a sector at a time, has its twenty disk buffers again, and answers INT 21h and INT 33h without the interpreter.
- Flash is read without a command each time; memory that is mostly written goes past the XIP cache; core 1 leaves cache and bus to core 0.
- The audio mixer and the OPL synthesis run on core 1.

### Video

- Two new adapters in Win+F11: `HERCULES` (Hercules Graphics Card and MDA text) and `TGA` (Tandy 1000).
- `VGA512`: 512 KiB of video memory with VBE 101h (640×480, 256 colors), with guest RAM in PSRAM.
- VBE 10Dh, 10Eh and 10Fh (320×200 with 15, 16 and 24 bits a pixel); 800×600 on HSTX VGA, HSTX HDMI and PIO HDMI.
- PC and C2 have video by HSTX, as M2 (files with `-HSTX`): all pixels of 640×400 and 640×480 with 256 colors, and sound through the HDMI cable. The Olimex RP2350pc has the HDMI pins in another order than the PICO-PC; these files follow its schematic, the PIO driver cannot.
- CGA modes in the BIOS; mode 0Fh for monochrome displays; 640×400 with 256 colors is sharper on HSTX HDMI.

### Sound

- Sound Blaster: DMA goes on for native programs, IRQs that nobody waits for are ended by the BIOS, protected-mode programs with sound work.
- AdLib: no status at 38Ah and 38Bh, and at 22xh only with the Sound Blaster on. The OPL code takes 18 KB less SRAM.

### Network

With an ESP32 (ZiModem) as the USB modem on COM1:

- `WIFI` starts a packet driver for DOS programs (mTCP and others), `WIFI /T` sets the clock from the Internet.
- `PING`, `WGET` and the text browser `WEB` in the shell.
- WinWeb (`WINWEB.EXE`), a browser for WINN with pictures, tables, forms, frames, style sheets and JavaScript.

### WINN, the native Windows

- The look of Windows 95/98 is there to choose (`PROG98.EXE`, or `[boot] shell=prog98.exe`).
- 16-bit x86 programs run in the new interpreters, x87 included. The programs of WINN itself are built for the Cortex-M33.
- VBE 101h, more open files, less memory, and fixes in resources, files and dialogs.

### DOS and BIOS

- Programs packed with EXEPACK start above 64 KB, too ("Packed file is corrupt" before). `LOADFIX` fills small holes as well.
- `COPY`: the second name, joined files (`A+B`), masks. `DIR`: `C:\`, `A:`, directories, names without an extension.
- Long file names, `.BAT` files opened by association, INT 25h with an empty floppy drive, interrupt vectors 78h to FEh, INT 10h with AX=0007h.
- Native programs: TACTICAL for UFO: Enemy Unknown, to go with GEOSCAPE; Duke Nukem 3D.

### Keyboard, mouse, USB

- A keyboard, mouse, gamepad or hub no longer goes silent until it is plugged in again when one ACK on USB is lost.
- What comes over the USB cable at the start (a PC on the other end, a contact that bounces) no longer stops the board.
- The order of USB devices, two NES pads, the key next to the left Shift on ISO keyboards.

### Start

- The start screen shows the size of the PSRAM that was found and the speed of the SD card.
- A step of the start that hangs restarts the board, and the next start names the step.
- The timing of flash reads is tested on more data, and PSRAM is off the bus until it is set up.

### Files and builds

- **New names.** There is no build with a fixed video adapter any more. `m2p2p-…` with a **p** after the board needs PSRAM and has no paging (`-np` in v.1.38); without the **p** it is the firmware with paging (`-RUNTIME-` in v.1.38). See [Builds](README.md#builds).
- The programs for the disk come with the release, `murm386-v1.47-programs.zip`: WINN, GCC, TinyCC, Frank DEV Commander, native Doom, Duke Nukem 3D and UFO, with instructions ([README](README.md#programs-for-the-disk)). Those that were older than the libraries they use are built anew. `GCC` and `FDC` no longer report a compiler as missing that is in `PATH`.
- 32 files: five boards, each with and without paging, each with and without EMS (`-emm`), and M2, PC and C2 with video by HSTX (`-HSTX`) or by PIO.
- `build.sh` and `build.bat`: the translator is on by default with `--no-paging`; `--no-xlat` leaves it out. `--pio` builds M2, PC and C2 with PIO video.

## v.1.38 (2026-12-14)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.38), with a project [wiki](https://github.com/DnCraptor/murm386/wiki/Overview).

- Translation of x86 code to ARM code, for real mode and 32-bit protected mode.
- WINN, a native ARM implementation of the Windows 3.x API.
- Native ARM programs of FRANK Dev and PicoMite run from DOS.
- Only the 386 is built from here on.

## v.1.18 (2026-09-17)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.18). The 386 core is buildable again.

### Storage and BIOS

- USB drives as disks of the emulated PC; GPT media are shown to it as MBR ones.
- The SD card as a hard disk can be off, the first or the last one (`Off`, `First`, `Last`).
- Correct types of floppy drives, disk geometry (CHS) as configured, more disk caching, fixes for Doom.
- Win+F10 switches between USB HOST and DEVICE.

### Input

- Several USB joysticks at once and more types of them, better axes, two NES pads, the mouse as a joystick, swapped buttons.
- INT 33h fixes and the mouse speed, better USB mice, the Alt key.

### Sound

- Hardware AY-3-8910 and AY8930.
- Covox Sound Master: AYDMA and DAC, base 220h or 240h, DMA 1 or 3.

### Platform

- USB modem: ESP32 with ZiModem behind the emulated 8250 UART, with reset and an update of its firmware from murm386.
- FCOM: ends of lines and `%var%`; the printer writes to `printed.txt`, as `prn.txt` was a name of DOS.
- Fixes for the start of the RP2350-PiZero, core voltage up to 1.8 V, Pico SDK 2.3.1.

## v.1.17 (2026-08-31)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.17).

- Faster; I2S or PWM is detected at the start; a key held at power-on selects VGA or HDMI.

## v1.16 (2026-08-30)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v1.16).

- One firmware for the video adapters `MCGA`, `EGA128`, `EGA256`, `VGA128` and `VGA256`: Win+F11 selects one.
- A build without paging (`-np`), for boards with PSRAM.
- 16-bit AdLib port, fixes for FAT32 and EMS with paging.

## v.1.14 (2026-08-26)

[Release](https://github.com/DnCraptor/murm386/releases/tag/v.1.14).

- Native BIOS and FreeDOS 7.1 on the 286 core, with paging of the guest RAM to the SD card or, on M1, to SPI PSRAM. The video adapter is chosen when it is built.
