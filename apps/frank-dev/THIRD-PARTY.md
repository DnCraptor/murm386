# What frank-dev's firmware is made of

frank-dev's own code is GPL-3.0-or-later (`LICENSE`). Built into the firmware with it:

| Part | Authors | Licence | Text |
|---|---|---|---|
| [TinyCC](https://bellard.org/tcc/) 0.9.27, its Thumb-2 back end, pico-mm's host | Fabrice Bellard and contributors; Erlend J. Sveen; DnCraptor | LGPL-2.1-or-later | `third_party/tcc/COPYING` |
| [Lua](https://www.lua.org) 5.4 | Lua.org, PUC-Rio | MIT | `third_party/lua/lua.h` (end) |
| PicoMite's `loader/pmimg.h`, `pmdouble.h` (the `.app` format) | Peter Mather | MIT | `third_party/picomite/LICENSE` |
| [cJSON](https://github.com/DaveGamble/cJSON) | Dave Gamble and cJSON contributors | MIT | `third_party/cjson/LICENSE` |
| [stb_image](https://github.com/nothings/stb) | Sean Barrett | public domain (or MIT) | in the file |
| [picojpeg](https://github.com/richgel999/picojpeg) | Rich Geldreich | public domain | in the file |
| [dr_mp3, dr_flac, dr_wav](https://github.com/mackron/dr_libs) | David Reid | public domain (or MIT-0) | in the files |
| [HxCMod](https://github.com/jfdelnero/HxCModPlayer) | Jean-François Del Nero | public domain | `third_party/media/LICENSE.hxcmod` |
| [tiny-regex-c](https://github.com/kokke/tiny-regex-c) | kokke | public domain (Unlicense) | `third_party/regex/LICENSE` |
| Terminus, Fira Mono (the screen font) | Dimitar Zhekov; Carrois Apostrophe and Mozilla | SIL OFL 1.1 | `fonts/OFL-*.txt` |
| [frank-sdk](https://github.com/rh1tech/frank-sdk) (board code; its third-party parts are listed in its LICENSE) | Mikhail Matveev and others | MIT | `frank-sdk/LICENSE` |
| [Pico SDK](https://github.com/raspberrypi/pico-sdk) | Raspberry Pi Ltd | BSD-3-Clause | the SDK's `LICENSE.TXT` |

The date from NTP's seconds uses Howard Hinnant's `days_from_civil`, backwards (public domain).
gcc 2.95.3's compiler proper (`third_party/gcc-2.95.3`, GPL-2.0-or-later, `COPYING`) is not in the firmware: it runs
as a program from the card. `./release.sh` puts this file and the licence texts beside the release images, in
`release/licences/`.

## The languages on the card

Not in the firmware either: interpreters built as programs (`tools/langs.sh`) and kept in the card's
`/frankdev/lang` ([docs/languages.md](docs/languages.md)). Each is its authors' work under its own licence;
where frank-dev changed a file, the file says so at its top ("Altered for frank-dev").

| Language | Part | Authors | Licence | Text |
|---|---|---|---|---|
| BBC BASIC | [BBCSDL](https://github.com/rtrussell/BBCSDL)'s interpreter, [PicoBB](https://github.com/Memotech-Bill/PicoBB)'s VDU drivers, low-stack interpreter and ARMv8-M assembler | R. T. Russell; Memotech-Bill | zlib | `third_party/bbcbasic/licence-*.txt` |
| Python | [MicroPython](https://micropython.org) 1.30 (`py`, `shared`, `extmod`, `lib/re1.5`, `lib/uzlib`) | Damien P. George and contributors | MIT | `third_party/micropython/LICENSE` |
| JavaScript | [QuickJS](https://bellard.org/quickjs/) 2026-06-04 | Fabrice Bellard, Charlie Gordon | MIT | `third_party/quickjs/LICENSE` |
| Lisp | [uLisp](http://www.ulisp.com) ARM 4.9c | David Johnson-Davies | MIT | `third_party/ulisp/LICENSE` |
| Pascal | [p2c](https://github.com/FranklinChen/p2c) 2.02.1 (the translator; its run time `p2clib.c`, `p2c.h` leaves programs free) | Dave Gillespie, Free Software Foundation | GPL-2.0-or-later | `third_party/p2c/COPYING` |
| Forth | [pForth](https://github.com/philburk/pforth) | Phil Burk and contributors | 0BSD | `third_party/pforth/license.txt` |
| Wren | [Wren](https://wren.io) 0.4 | Robert Nystrom and contributors | MIT | `third_party/wren/LICENSE` |
| Java | [miniJVM](https://github.com/digitalgust/miniJVM) (the interpreter; `minijvm_rt.jar`, its class library) | Gust (digitalgust) and contributors | MIT; the class library GPL-2.0 with the Classpath exception, its licences in the jar's META-INF | `third_party/minijvm/LICENSE` |
| Perl | [Perl 5](https://www.perl.org) 5.40.2 (miniperl, and its library's modules written in Perl) | Larry Wall and the Perl 5 Porters | Artistic 1.0 or GPL-1.0-or-later | `third_party/perl/Artistic`, `third_party/perl/Copying` |
| Tcl | [Jim Tcl](https://jim.tcl-lang.org) 0.84 (its single-file `jimsh0.c` with the standard extensions) | Steve Bennett, Salvatore Sanfilippo and contributors | BSD-2-Clause | `third_party/jimtcl/LICENSE` |
| Berry | [Berry](https://github.com/berry-lang/berry) | Guan Wenliang and contributors | MIT | `third_party/berry/LICENSE` |
| Scheme | [s7](https://ccrma.stanford.edu/software/snd/snd/s7.html) | Bill Schottstaedt | 0BSD | `third_party/s7/LICENSE` |
| (Pascal's Graph unit) | Borland's BGI stroked fonts (Triplex, Small, Sans Serif, Gothic and TP 7's six), as decoded by [SDL_bgi](https://sdl-bgi.sourceforge.io) and packaged by [bgi-stroked-fonts](https://github.com/sunsided/bgi-stroked-fonts) | Guido Gonzato; Marco Diego Aurélio Mesquita | zlib | `third_party/bgifonts/LICENSE` |
| (Pascal's Graph unit) | The IBM PC's 8x8 BIOS font, from [the Ultimate Oldschool PC Font Pack](https://int10h.org/oldschool-pc-fonts/) (Bm437 IBM BIOS) | VileR | CC BY-SA 4.0 | `third_party/oldschool-pc-fonts/LICENSE.TXT` |

