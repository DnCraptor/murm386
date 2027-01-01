#!/bin/bash
# frank-dev — Perl: miniperl (Perl 5 without dynamic loading: the language
# whole, the modules written in Perl) as build-lang/perl.elf, and its library
# for the card in build-lang/perl/lib
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
P=$(cd "${PERL_SRC:-third_party/perl}" && pwd)
B=build-lang/perl
OUT=${1:-build-lang/perl.elf}
mkdir -p "$B"
# config.h from lang/perl/config.sh (lang/perl/mkconfig.py), by Perl's own config_h.SH
cp -f lang/perl/config.sh "$B/config.sh"
cp -f "$P/config_h.SH" "$B/" && chmod u+w "$B/config_h.SH"
(cd "$B" && sh config_h.SH >/dev/null)   # (run by a path, it writes beside itself)
# the tables Perl's build makes with a program of its own (on this machine)
cc -o "$B/generate_uudmap" "$P/generate_uudmap.c" -I"$P"
(cd "$B" && ./generate_uudmap uudmap.h bitcount.h mg_data.h)
printf '/* frank-dev: not a git checkout */\n#define PERL_PATCHNUM "5.40.2"\n#define PERL_GIT_UNPUSHED_COMMITS /*leave-this-comment*/\n' > "$B/git_version.h"
# miniperl's own variants of three files
for f in op perl universal; do
    printf '#define PERL_IS_MINIPERL\n#define PERL_EXTERNAL_GLOB\n#include "%s.c"\n' $f > "$B/${f}mini.c"
done
# the board's API: FK's XS and FK.pm, from <fk.h>
python3 lang/common/fkapi.py perl "$B/fkp_gen.h" "$B/FK.pm"
SRC=""
for s in av builtin caretx class deb doio doop dquote dump globals gv hv keywords locale mathoms mg mro_core \
         numeric pad peep perlio perly pp pp_ctl pp_hot pp_pack pp_sort pp_sys reentr regcomp regcomp_debug \
         regcomp_invlist regcomp_study regcomp_trie regexec run scope sv taint time64 toke utf8 util; do
    SRC="$SRC $P/$s.c"
done
tools/fkcc ${PERL_OPT:--O2} -o "$OUT" -I"$B" -I"$P" -Ilang/common/posix/include \
    $SRC "$B/opmini.c" "$B/perlmini.c" "$B/universalmini.c" lang/perl/perl_frank.c lang/common/posix/posix_frank.c lang/perl/fk_perl.c \
    -- -DPERL_CORE -DNO_LOCALE -w
# the library: Perl's own modules written in Perl (third_party/perl/lib), frank-dev's
# (lang/perl/lib: List::Util, Scalar::Util and the stand-ins for the compiled ones) and FK.pm
rm -rf "$B/lib" && mkdir -p "$B/lib"
cp -R "$P/lib/." lang/perl/lib/. "$B/lib/"
cp "$B/FK.pm" "$B/lib/"
echo "$B/lib: $(find "$B/lib" -type f | wc -l | tr -d ' ') files"
