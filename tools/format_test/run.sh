#!/usr/bin/env bash
# printf of doubles for Frank programs (src/compat/frank/format.h) on the host.
set -euo pipefail
cd "$(dirname "$0")"
out="${TMPDIR:-/tmp}/format_test"
cc -O2 -Wall -Wextra -Wno-format-security -Wno-format-nonliteral format_test.c -lm -o "$out"
"$out"
