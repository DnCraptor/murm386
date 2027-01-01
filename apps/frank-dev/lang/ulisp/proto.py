#!/usr/bin/env python3
"""lang/ulisp/proto.py IN.ino OUT.cpp: the sketch with the prototypes the
Arduino IDE would have made (its functions are used before they are
defined), put before its first function.
SPDX-License-Identifier: GPL-3.0-or-later"""
import re
import sys

src = open(sys.argv[1]).read()
lines = src.split("\n")
DEF = re.compile(r"^(?:inline\s+)?((?:const\s+)?(?:unsigned\s+)?[A-Za-z_][A-Za-z0-9_]*\s*\**)\s*\b([A-Za-z_][A-Za-z0-9_]*)\s*\(([^;{}]*)\)\s*\{")
protos, first = [], None
depth = 0
in_comment = False


def code(l):
    """the line without strings, characters and comments (for counting braces)"""
    global in_comment
    out, i = [], 0
    while i < len(l):
        if in_comment:
            j = l.find("*/", i)
            if j < 0:
                return "".join(out)
            in_comment, i = False, j + 2
        elif l.startswith("/*", i):
            in_comment, i = True, i + 2
        elif l.startswith("//", i):
            break
        elif l[i] in "\"'":
            q, i = l[i], i + 1
            while i < len(l) and l[i] != q:
                i += 2 if l[i] == "\\" else 1
            i += 1
        else:
            out.append(l[i])
            i += 1
    return "".join(out)


for i, l in enumerate(lines):
    if depth == 0:
        m = DEF.match(l)
        if m and m.group(1).strip() not in ("return", "else", "if", "while", "for", "switch", "typedef", "struct"):
            protos.append(f"{m.group(1).strip()} {m.group(2)} ({m.group(3).strip()});")
            if first is None:
                first = i
    c = code(l)
    depth += c.count("{") - c.count("}")
    if depth < 0:
        depth = 0
lines.insert(first, "// prototypes (made by lang/ulisp/proto.py, as the Arduino IDE does)\n" + "\n".join(
    re.sub(r"=[^,)]*", "", p) for p in protos) + "\n")
open(sys.argv[2], "w").write("\n".join(lines))
