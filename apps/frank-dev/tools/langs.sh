#!/bin/bash
# frank-dev — the languages on the card: each interpreter built (lang/*/build.sh)
# and the card's /frankdev/lang laid out.
#   tools/langs.sh [lang...]        (none: all of them)
# murm386: laid out in apps/compiled/frankdev/lang, which is \FRANKDEV\LANG of
# the disk; the rest is frank-dev's. Needs arm-none-eabi-gcc, python3, a C
# compiler (Perl), javac and jar (Java's class library; without them no jar).
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/.."
ALL="bbcbasic micropython quickjs ulisp pascal forth wren java perl tcl berry scheme"
LANGS=${*:-$ALL}
for l in $LANGS; do
    echo "== $l"
    bash lang/$l/build.sh 2>&1 | grep -E "^fkcc|error" || true
done
C=../compiled/frankdev/lang
rm -rf "$C"
mkdir -p "$C/out" "$C/pascal" "$C/forth" "$C/java" "$C/perl/site" "$C/berry"
cp lang/languages.ini "$C/"
for e in bbcbasic micropython quickjs ulisp p2c pforth wren java perl tcl berry scheme; do
    [ -f build-lang/$e.elf ] && cp build-lang/$e.elf "$C/"
done
# Pascal: p2c's configuration, the Turbo units' headers and their run time
cp lang/pascal/p2crc lang/pascal/loc.p2crc lang/pascal/turbo.imp third_party/p2c/system.imp \
   third_party/p2c/string.pas "$C/pascal/"
cp -R lang/pascal/include "$C/pascal/"
[ -f build-lang/pascalrt.o ] && cp build-lang/pascalrt.o "$C/pascal/"
# and the BGI's stroked fonts, which the Graph unit reads when asked for
python3 lang/pascal/mkfonts.py "$C/pascal/bgi"
# Forth: the sources its dictionary is built from on the board (once), and fk.fth
cp -R third_party/pforth/fth "$C/forth/"
cp lang/forth/fk.fth "$C/forth/"
# Berry: fk.be, the module import fk finds
[ -f build-lang/berry/fk.be ] && cp build-lang/berry/fk.be "$C/berry/"
# Perl: its library (modules written in Perl, FK.pm); site/ for one's own
[ -d build-lang/perl/lib ] && cp -R build-lang/perl/lib "$C/perl/"
# Java: the class library (with the package fk)
[ -f build-lang/minijvm_rt.jar ] && cp build-lang/minijvm_rt.jar "$C/java/"
echo "what the languages translate and build, made on the board (Pascal's C, assembly's .elf)" > "$C/out/README.txt"
echo "$C: $(find "$C" -type f | wc -l | tr -d ' ') files, $(du -sk "$C" | cut -f1) KB"
