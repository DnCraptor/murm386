# FRANK UTF-8 output

`FKTEXT.ELF` exercises direct screen cells, mixed scripts, attributes,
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

The two sample programs use the strings from frank-dev hello.c and gfx.c.
FKTEXT.ELF displays Привет, Ελλάδα, ½ + ¼ = ¾ and Ёё Іі Її Єє Ґґ € №.
FKGFX.ELF draws Cyrillic, Greek and fractions on each graphics page.

FRANK stdout/stderr and fk_text_* leave the DOS character and attribute in
VRAM. The active OEM page (437 or 866) determines the byte read back by
DOS. Unrepresentable code points use '?' there. A separate per-cell tag
selects the Unicode bitmap at scanout. BIOS scrolling copies the tags.
Rewriting a character through the VGA odd/even text aperture drops its tag
even for the same byte. Changing just the attribute preserves it. DOS
fonts, including downloaded fonts, are never patched. A BIOS mode set
clears the tags. A DOS program that saves and redraws the page from raw
character bytes can therefore only restore the OEM representation.

One BIOS page can use 64 groups of 32 tagged cells within a 4096-cell
window. All of 80x25 fits. Taller screens can use tags anywhere in the
window until the group pool fills. The resident 8x16 font supplies А–Я,
а–я and the CP866 B0h..DFh graphics. Up to 56 additional glyph/OEM-byte
pairs (including Ё/ё) can be visible at once. Overflow uses the VGA font.
No guest font plane or JIT memory is borrowed. The bitmap cache and tags
use 3252 bytes including counters, with no heap allocation. The linker
places three cold libgcc unwinder members in HIGH_FLASH_AREA. Check the
final RAM usage against a clean build with the same toolchain and flags.
Graphics use the full table directly. ASCII retains the existing fonts.
The 1378-entry table includes the replacement glyph for missing characters.
Input layouts and DOS filenames are unchanged.

To regenerate the 1-bit font, run
`python tools/frank_test/import_font.py /path/to/frank-dev` with
rh1tech/frank-dev at d6eff8d7. Font attribution and license are in
`src/compat/frank/OFL.txt`.

To exercise legacy DOS output after FKTEXT.ELF, run RUTEST.COM in mode 03h
on page 0. It writes 18 identical lines beginning with CP866 and Привет, мир!
directly to B800:0000, waits for a key and exits. It does not reset the
video mode or load a font. The visible letters depend on the active DOS
font. Compare the output before and after FKTEXT.ELF with the same font.
