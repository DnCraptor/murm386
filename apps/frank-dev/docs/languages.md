# The languages

Besides C (TinyCC, gcc 2.95, `tools/fkcc`) and Lua, which are in the firmware,
frank-dev runs languages whose interpreters are programs on the card, in
`/frankdev/lang`. Each is listed in `/frankdev/lang/languages.ini`, so a
language is added, updated or taken away without a new firmware.

| Command | Language | Files | Interpreter | Sieve* |
|---|---|---|---|---|
| `basic` | BBC BASIC (R. T. Russell's, BASIC V with structures, 64-bit integers, an ARM assembler) | `.bas` `.bbc` | `bbcbasic.elf`, 208 KB | 3130 ms |
| `python` | MicroPython 1.30 (Python 3.4 and more) | `.py` | `micropython.elf`, 434 KB | 599 ms |
| `js` | QuickJS (ES2023: classes, BigInt, promises, modules) | `.js` `.mjs` | `quickjs.elf`, 784 KB | 322 ms |
| `lisp` | uLisp 4.9c (a Common Lisp subset) | `.lsp` `.lisp` | `ulisp.elf`, 190 KB | 5711 ms |
| `pascal` | Turbo Pascal 5.5 (p2c into C, TinyCC compiles it) | `.pas` `.pp` | `p2c.elf`, 540 KB | 30 ms |
| `forth` | pForth (ANS Forth) | `.fth` `.fs` `.4th` | `pforth.elf`, 54 KB | 277 ms |
| `wren` | Wren 0.4 (classes, fibers) | `.wren` | `wren.elf`, 153 KB | 845 ms |
| `perl` | Perl 5.40 (miniperl: the language whole, the modules written in Perl) | `.pl` `.pm` | `perl.elf`, 3.1 MB, and `perl/lib` | 1144 ms |
| `tcl` | Tcl (Jim Tcl 0.84) | `.tcl` | `tcl.elf`, 235 KB | 3314 ms |
| `berry` | Berry (classes, closures, a small fast VM) | `.be` | `berry.elf`, 261 KB, and `berry/fk.be` | 2018 ms |
| `scheme` | Scheme (s7: R7RS and more) | `.scm` `.ss` | `scheme.elf`, 1.5 MB | 4805 ms |
| `java` | Java 8 (miniJVM; javac on a PC) | `.java` `.class` `.jar` | `java.elf`, 398 KB, and `java/minijvm_rt.jar` | 208 ms |
| `asm` | ARM Thumb assembly (fkas, the firmware's) | `.s` `.asm` | the firmware's `gcc` | — |

\* `examples/<lang>/bench.*`: the primes up to 8190, ten times, on the PGA at
504 MHz. The same in C (TinyCC) takes 18 ms, in Lua 593 ms.

## Running them

- `run hello.py`, `python hello.py`, or Enter on the file in the commander.
- `python` (`basic`, `js`, `lisp`, `forth`, `wren`) alone: the language's prompt.
- `lang` lists the languages and says which are missing from the card.
- In the IDE, Ctrl+F9 runs the file in the window. An error comes back to the
  Messages pane with its line, and the cursor goes there (Alt+F8 the next).
  The keywords are coloured as `languages.ini` lists them.
- Ctrl+C (Ctrl+Break) stops any of them; the memory, files and screen come
  back as for any program.

`tools/sdcard.sh` puts the interpreters (in `lang/`) and `examples/<lang>` (as
`<lang>/`) into `sdcard/frankdev`, to copy to the card (`tools/card.sh`
uploads it); `tools/langs.sh` builds the interpreters alone.

## The board's API

Every language reaches `<fk.h>` ([api.md](api.md)): the text screen, graphics,
keys, mouse and pads, sound, the network, the clock, the expansion header.
Lua's `fk` table is the model; `lang/common/fkapi.py` makes the plain part of
each binding from `fk.h` itself, so they follow the API as it grows.

| Language | How | Example |
|---|---|---|
| BBC BASIC | its own VDU (`MODE`, `PLOT`, `DRAW`, `CIRCLE`, `GCOL`, `COLOUR`) and `SYS` by name | `SYS "fk_gfx_line", 0, 0, 319, 239, 15` |
| Python | `import fk` | `fk.gfx.line(0, 0, 319, 239, 15)` |
| JavaScript | the global `fk` | `fk.gfx.line(0, 0, 319, 239, 15)` |
| uLisp | uLisp's graphics words on the picture (320x240, RGB565 colours) | `(draw-line 0 0 319 239 #xffff)` |
| Pascal | the units `Crt`, `Graph` (the BGI), `Dos` | `Line(0, 0, 639, 479)` |
| Forth | any function by name: `FK-SYM`, `CALL0`..`CALL7` | `FK: fk_gfx_line LINE  0 0 319 239 15 LINE CALL5 DROP` |
| Wren | `import "fk" for Gfx, Text, Fk` | `Gfx.line(0, 0, 319, 239, 15)` |
| Perl | the package `FK`: `FK::Gfx::line`, `FK::Text::puts`, `FK::beep`... | `FK::Gfx::line(0, 0, 319, 239, 15)` |
| Tcl | commands `fk::gfx::line`, `fk::text::puts`, `fk::beep`... | `fk::gfx::line 0 0 319 239 15` |
| Berry | `import fk` | `fk.gfx.line(0, 0, 319, 239, 15)` |
| Scheme | functions `fk-gfx-line`, `fk-text-puts`, `fk-beep`... | `(fk-gfx-line 0 0 319 239 15)` |
| Java | the package `fk`: `fk.Fk`, `fk.Gfx`, `fk.Text`... | `Gfx.line(0, 0, 319, 239, 15)` |
| Assembly | `bl` to any function | `bl fk_gfx_line` |

## Each language

### BBC BASIC

R. T. Russell's BBC BASIC (BBCSDL's interpreter, with PicoBB's low-stack
evaluator and ARMv8-M assembler). A program in text (`.bas`) is tokenised as
it loads; a `.bbc` is BBC BASIC's own format. It starts on frank-dev's text
screen (80x30, the screen's font, UTF-8; `MODE 127` returns to it), where what
it prints stays after it ends. `MODE 0`..`15` are the BBC Micro's and BBC
BASIC for Windows' modes on a 640x480 picture (the old ones in their sizes,
in a border); `MODE 16` is 640x480 in 16 colours, `17` in 256, `18` 320x240 in
256, `19` 320x240 in 16 with big text, `20` 640x240 in 256. `SYS "name", args
TO r%` calls any function of [api.md](api.md) or the C library by its name.
Escape stops a program with BBC BASIC's error 17. The recursion goes some 600
deep (a 512 KB stack in PSRAM); "Recursion too deep" rather than a crash past
that. `SOUND` and `ENVELOPE` are the BBC Micro's (`lang/bbcbasic/bbsound.c`):
its sound chip's three square-wave channels and a noise one, with:
- pitches in quarter semitones (53 is middle C);
- durations in 20ths of a second;
- four notes queued on each channel, a SOUND into a full queue waiting;
- the channel number's hold, sync and flush flags (`&HSFN`);
- `ENVELOPE`'s pitch sections and attack, decay, sustain and release.

`SOUND OFF` silences everything, and `ADVAL(-5..-8)` is the room in each
channel's queue (`examples/bbcbasic/sound.bas`). Not there yet: `*` commands
that need DOS.

### MicroPython

The port `lang/micropython` ("frank"): Python 3.4 with big integers, floats in
double precision, `@micropython.native` and `@micropython.viper` (Thumb-2 code
made at run time), the REPL with its line editor and Tab completion. Modules:
`fk` (with `fk.gfx.fb()`, the picture's bytes as a `memoryview`, which
`framebuf.FrameBuffer` can draw on), `os` and `open()` on the card, `time`,
`math`, `json`, `re`, `random`, `struct`, `array`, `binascii`, `heapq`,
`framebuf`, `uctypes`. The heap is up to 4 MB of PSRAM. `import x` finds `x.py`
in the script's directory and `/frankdev/lang/micropython/lib`. A file is
closed when it is garbage collected: close it (`with open(...)`) before
removing or renaming it.

### QuickJS

Fabrice Bellard's QuickJS: ES2023 with BigInt, `async`, modules (`.mjs`, or a
file with `import` or `export`: `import "x.js"` from the card). Besides the
language: `print`, `console.log` and the others, `setTimeout`, `setInterval`
(run after the script, as an event loop), `scriptArgs`, `fs` (`read`, `write`,
`list`, `remove`, `mkdir`, `exists`, `cwd`, `chdir`) and `fk`, whose
`fk.gfx.fb()` is the picture as an `ArrayBuffer` (`new Uint8Array(fk.gfx.fb())`).
No `std` and `os` modules (QuickJS's own are POSIX's), no Atomics.

### uLisp

David Johnson-Davies' uLisp for ARM, 4.9c, with a 250,000-object workspace in
PSRAM, its line editor (Tab completes a name, brackets highlighted), its
graphics words (`draw-line`, `fill-circle`, `with-gfx`...) on a 320x240 picture
in RGB565 colours, `with-sd-card` and `save-image` on the card, the pins of the
expansion header, I2C and SPI. A picture stays until a key, then the prompt is
back. A file's comments run to the end of the line (uLisp's own reader skips
to the next bracket); an error reports the line where its form starts. The
Thumb assembler (`defcode`) is there.

### Turbo Pascal

Turbo Pascal 5.5's dialect, translated to C by Dave Gillespie's p2c on the
board, compiled by TinyCC and linked with p2c's run time and the units:
`Crt` (the text screen's colours, window, cursor, `ReadKey` with the PC's
scan codes, `Sound`), `Graph` and `Dos` (`GetTime`, `GetDate`, `FSplit`).

`Graph` is the BGI:
- VGA 640x480 in 16 colours, line styles, the fill patterns, `FloodFill`,
  `PieSlice`, `GetImage`/`PutImage`;
- text in the PC's 8x8 font (code page 437, all 256 characters, as the BGI took
  it from the ROM) and in the BGI's stroked fonts, at any size and in both
  directions: Triplex, Small, Sans Serif, Gothic, and Turbo Pascal 7's Script,
  Simplex, Triplex Script, Complex, European and Bold.

The stroked fonts are SDL_bgi's decoding of Borland's `.CHR` files. They sit in
`/frankdev/lang/pascal/bgi`, read when a program first asks for one, as the
BGI read its files. Borland's `ARTY.PAS` and `BGIDEMO.PAS` run as they are.

The translation is `/frankdev/lang/out/NAME.c`. A mistake p2c sees has its
Pascal line; one only the C compiler sees (an unknown name) points into that C
file.

### pForth

Phil Burk's pForth, ANS Forth with floats, locals and `SEE`. The first run
builds its dictionary (`/frankdev/lang/forth/pforth.dic`) from the sources in
`/frankdev/lang/forth/fth`, about a second; delete the file to build it again.
The board's API by name: `S" fk_beep" FK-SYM` gives a function's address,
`CALL0`..`CALL7` call it with that many arguments and leave its result, `FK:
fk_beep BEEP` makes a constant, `FK-Z ( c-addr u -- z )` a C string.

### Wren

Robert Nystrom's Wren 0.4 with its `meta` and `random` modules; `import "x"`
reads `x.wren` from the script's directory or `/frankdev/lang/wren`. `import
"fk" for Fk, Gfx, Text, Audio, Music, Sound, Net, Rtc, Gpio...`: static methods
named as in [api.md](api.md) (`Gfx.line`, `Text.put`, `Fk.beep`, `Fk.time_us`),
`Fk.key()` as `[code, char, mods, hid]` or `null`, the constants as
`Fk.KEY_UP` and the like. The prompt takes lines until the braces close.

### Assembly

The firmware's `gcc` assembles the file with fkas, links it with TinyCC to the
C library and `fk_*`, and runs it (`/frankdev/lang/out/NAME.elf`). fkas takes
Thumb-1 in "divided" syntax, as gcc 2.95 writes it: `mov`, `add`, `ldr rX,
label` from a literal pool (no `=value`), `bl`, `push`/`pop`, the directives
`.text .data .bss .align .global .thumb_func .word .short .byte .ascii .asciz
.space .comm`. BBC BASIC and uLisp have Thumb-2 assemblers of their own.

### Perl

Perl 5.40 as miniperl: the language whole (regular expressions, references,
closures, `local`, formats, `sprintf`, `pack`, `sort`, Unicode strings) with
64-bit integers, and the modules written in Perl:
- pragmas: `strict`, `warnings`, `constant`, `overload`, `parent`, `utf8`,
  `feature`, `lib`;
- `Carp`, `Exporter`, `Data::Dumper`, `JSON::PP`, `Getopt::Long`,
  `Time::Local`, the `Text::` modules, `Term::ANSIColor`, `Math::BigInt`,
  `Math::Complex`, `Benchmark`;
- `List::Util` and `Scalar::Util`, written again in Perl, since theirs are
  compiled.

They are in `/frankdev/lang/perl/lib`; your own go in `/frankdev/lang/perl/site`
or beside the script (`use lib`). Compiled modules (`POSIX`, `Socket`,
`Storable`) are not there. Neither are processes: frank-dev runs one
program at a time, so `fork`, `system`, pipes and backticks fail (`$?` is
-1). Files, `%ENV`
(for the run), `stat`, `opendir` and `$!{ENOENT}` work.

The board's API is the package `FK`, there from the start; `use FK` adds the
constants:
- functions named as in [api.md](api.md): `FK::Gfx::line`, `FK::Text::puts`,
  `FK::beep`, `FK::time_us`;
- `FK::key()` as `(code, mods, hid)` or an empty list;
- constants such as `FK::KEY_UP`.

A `die` no `eval` catches, or a syntax error, goes to the IDE with its line.
`perl` alone is a prompt: a line is run and its value printed. A start
takes about 2 s, as the interpreter is 3 MB.

### Tcl

Steve Bennett's Jim Tcl: Tcl 8.5's language (lists, dicts, `proc`, `upvar`,
`uplevel`, `apply`, `lmap`, `try`, `regexp`), with:
- arrays, `clock`, `glob`, `file`;
- files through `open`, `gets` and `puts`;
- 64-bit integers.

`exec` fails, as there are no processes. The board's API is commands
(`fk::gfx::line 0 0 319 239 15`, `fk::text::puts`, `fk::beep 440 100`);
`fk::key` gives `{code mods hid}` or `{}`, and the constants are variables
such as `$::fk::KEY_UP`. `tcl` alone is jimsh's prompt.

### Berry

Berry, the scripting language of Tasmota: classes, closures, maps, lists,
ranges, `bytes`, and the modules `string`, `math`, `json`, `os`, `time`,
`introspect`. `import fk` is the board's API:
- functions: `fk.gfx.line(0, 0, 319, 239, 15)`, `fk.text.puts`, `fk.beep(440, 100)`;
- `fk.key()` as `[code, mods, hid]` or `nil`;
- constants such as `fk.KEY_UP`.

`fk.be` in `/frankdev/lang/berry` arranges it; modules of your own go there
or beside the script. `berry` alone is its prompt.

### Scheme

Bill Schottstaedt's s7: R7RS with:
- hash tables and vectors of every kind, applicable as functions;
- `define-macro`, first-class environments, `format`;
- exact rationals and 64-bit integers.

No complex numbers, no big integers. The board's API is functions:
`(fk-gfx-line 0 0 319 239 15)`, `(fk-text-puts ...)`, `(fk-beep 440 100)`;
`(fk-key)` gives `(code mods hid)` or `#f`, and constants look like
`fk-KEY-UP`. `scheme` alone is a prompt that takes lines until the brackets
close.

The three share `lang/common/posix` with Perl: file descriptors over the
board's files, stat, an environment, and what the C library leaves out.
Their errors go to the IDE with their line, and Ctrl+C stops them.

### Java

Gust's miniJVM: Java 8 (classes, generics, lambdas, exceptions, threads,
`java.util`'s collections, `StringBuilder`, `Math`) interpreted from class
files. The board does not compile Java: `javac --release 8` on a PC against
`build-lang/minijvm_rt.jar` (`examples/java/build.sh`), then the `.class` on
the card. `java Hello.class`, Enter or Ctrl+F9 on `Hello.java` runs the class
beside it; `java app.jar Main` a jar. The board's API is the package `fk`
(`import fk.Gfx;`): static methods named as in [api.md](api.md)
(`Gfx.line`, `Text.puts`, `Fk.beep`, `Fk.time_us`; `Text.gotoXY` and
`Gfx.doubleBuffer`, as `goto` and `double` are Java's), `Fk.key()` as `int[]
{code, mods, hid}` or `null`, the constants as `Fk.KEY_UP`. An exception no
one catches goes to the IDE's Messages pane with the line of the program's
own code where it came from. A start takes about 4 s (some 290 classes read
from the jar). The JVM's memory is a block of 6.2 MB of PSRAM: Hello uses
4.6 MB, a program with lambdas, a thread and `String.format` 5.5 MB; past it,
the run ends with "out of memory". `lang/java/NOTES.md` has how the port was
made to run.

## languages.ini

```ini
[python]                     ; the command: python [file]
name = MicroPython 1.30
elf = micropython.elf        ; in /frankdev/lang, or a full path
ext = .py                    ; Enter, run and Ctrl+F9 on these
stack = 512                  ; KB; more than 64 is a stack in PSRAM
repl = yes                   ; the command alone starts it
case = yes                   ; no: the keywords in any case (BASIC, Pascal)
comment = #                  ; up to two line comments ("REM" counts as a word)
block = """ """ ''' '''      ; up to two pairs of block comments
strings = "'
keywords = and as assert ... ; (the line again for more)
```

`output = c` makes the program a translator (`elf SCRIPT OUT.c`) whose C
TinyCC runs, with `cflags` before it (Pascal). `build = gcc` has no
interpreter: the firmware's gcc builds the file (assembly). A line starting
with `;` or `#` is a comment; one after a value is the value's.

## Adding a language

1. Build its interpreter as a program with `tools/fkcc` (C or C++, `-c` for a
   library): `main(argc, argv)` gets the script as `argv[1]`, the C library is
   the board's (`src/cc/include`), and `fkcc` refuses a symbol the firmware
   does not have. C++ goes without exceptions, RTTI and static constructors.
2. Take its memory from `malloc` (PSRAM), read the stack's bottom from `MSPLIM`
   if it checks its depth, call `fk_yield()` now and then from its loop, and
   `fk_error_at(file, line, text)` when a script fails.
3. Bind the API: `lang/common/fkapi.py` has emitters for MicroPython, QuickJS
   and Wren to copy; a language that calls C by address can use `fk_sym(name)`.
4. Put the `.elf` in `/frankdev/lang` and a section in `languages.ini`.

The ports here are the examples: `lang/<lang>/` has each one's build script
and frank-dev's part; `third_party/<lang>/` its sources, changes marked.
