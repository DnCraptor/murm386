# Pictures and sound files in frank-dev

Taken as they are, from their own repositories (not from PicoMite's copies, which carry MMBasic's changes):

| file | from | commit | licence |
|---|---|---|---|
| `stb_image.h` | Sean Barrett's [stb](https://github.com/nothings/stb) | `6b5799b` (2026-11-19) | public domain or MIT |
| `picojpeg.c`, `.h` | Rich Geldreich's [picojpeg](https://github.com/richgel999/picojpeg) | `8ab33a9` (2020-03-23) | public domain |
| `dr_mp3.h`, `dr_flac.h`, `dr_wav.h` | David Reid's [dr_libs](https://github.com/mackron/dr_libs) | `dfbebc3` (2026-11-27) | public domain or MIT-0 |
| `hxcmod.c`, `.h` | Jean-François Del Nero's [HxCModPlayer](https://github.com/jfdelnero/HxCModPlayer) | `cb5c9f5` (2026-01-29) | public domain (`LICENSE.hxcmod`) |

PicoMite V8 uses picojpeg, upng, the dr_ decoders and HxCMod for LOAD JPG/PNG and PLAY MP3/FLAC/WAV/MODFILE.
Here stb_image decodes PNG, JPEG (progressive too), BMP and GIF into PSRAM, and picojpeg makes a JPEG too big for
that smaller as it decodes (src/media/image.c); the sound files play through src/media/music.c.
