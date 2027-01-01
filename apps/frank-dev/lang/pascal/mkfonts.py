#!/usr/bin/env python3
"""lang/pascal/mkfonts.py: the BGI's stroked fonts for the Graph unit, one file each.

  lang/pascal/mkfonts.py OUTDIR      OUTDIR/trip.fnt, litt.fnt ... (the card's /frankdev/lang/pascal/bgi)

From third_party/bgifonts (Borland's .CHR fonts decoded by SDL_bgi: each
glyph's strokes as x1, y1, x2, y2, y down, the baseline at the bottom of "H").
The Graph unit reads a font when a program first asks for it (SetTextStyle),
as the BGI read its .CHR files. A file:

  "FKBF", version 1, baseline, cap height, descender (signed bytes),
  the glyphs' count (16 bits; the first is ' '),
  their widths (a byte each; then a zero byte if that ends at an odd place),
  where each one's strokes start (16 bits, in
  strokes, one more than the glyphs), the strokes (four signed bytes each).

Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "..", "third_party", "bgifonts")
# Turbo Pascal's font numbers 1..10 (TP 5.5 has 1..4, TP 7 the rest)
FONTS = ["trip", "litt", "sans", "goth", "scri", "simp", "tscr", "lcom", "euro", "bold"]
GLYPHS = 223    # ' ' .. chr(254)


def glyphs(name):
    h = open(os.path.join(SRC, name + ".h")).read()
    out = []
    for k in range(1, GLYPHS + 1):
        w = int(re.search(rf"#define {name}_{k}_width (\d+)", h).group(1))
        body = re.search(rf"static const char {name}_{k}\[\] = {{(.*?)}};", h, re.S).group(1)
        v = [int(x) for x in re.findall(r"-?\d+", body)]
        out.append((w, [tuple(v[i:i + 4]) for i in range(0, len(v) - 3, 4)]))
    return out


def ys(gl, ch):
    return [y for s in gl[ord(ch) - 32][1] for y in (s[1], s[3])]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.split("\n\n")[0])
    os.makedirs(sys.argv[1], exist_ok=True)
    for name in FONTS:
        gl = glyphs(name)
        h = ys(gl, "H")
        base, cap = max(h), max(h) - min(h)
        dec = max(ys(gl, "g") + ys(gl, "p")) - base
        widths, offs, strokes = bytearray(), [0], bytearray()
        for w, segs in gl:
            widths.append(w)
            for s in segs:
                strokes += struct.pack("<4b", *s)
            offs.append(offs[-1] + len(segs))
        data = b"FKBF" + struct.pack("<BbbbH", 1, base, cap, dec, GLYPHS) + bytes(widths)
        data += b"\0" * (len(data) & 1)   # the offsets at an even place
        data += struct.pack(f"<{len(offs)}H", *offs) + bytes(strokes)
        open(os.path.join(sys.argv[1], name + ".fnt"), "wb").write(data)


if __name__ == "__main__":
    main()
