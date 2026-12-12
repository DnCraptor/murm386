# Frank text stage 3b

`FKTEXT.ELF` exercises direct screen cells, OEM glyph mapping, attributes,
window-relative cursor coordinates, scrolling, basic ANSI and palette. Press
any key to finish. Run `FKTEXT.ELF r > FKOUT.TXT` for redirection; the file must
contain UTF-8 (C2 BD) and literal ESC sequences, with DOS CRLF line endings.
`FKTEXT.ELF` returns 42 when the window cursor test passes.

Host tests (empty `pico.h` stub, no hardware access):

```
cc -DPICO_RP2350=1 -I<stub-dir> -Wall -Wextra -Werror \
  -fsanitize=address,undefined tools/frank_test/text_host_test.c -o text_host_test
./text_host_test
```

Limitations: VGA text modes only; the loaded font must match the DOS code page.
CP437 and CP866 are supported, other pages fall back to CP437; unrepresentable
Unicode glyphs become `?`. No private Frank font or full VT100 emulation.
