#!/usr/bin/env bash
# The Game Blaster (src/cms.c) on the host.
set -euo pipefail
cd "$(dirname "$0")"
out="${TMPDIR:-/tmp}/cms_test"
cc -O2 -Wall -Wextra -DSOUND_FREQUENCY=44100 cms_test.c ../../src/cms.c -o "$out"
"$out"
