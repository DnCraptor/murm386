#!/usr/bin/env bash
# CC1.EXE, the C compiler proper of GCC 2.95.3 for the board, from its sources.
#   tools/cc1_build/build.sh [OUT]          OUT: where CC1.EXE goes, by default the build directory
# It takes frank-dev at the commit below (its third_party/gcc-2.95.3 with the
# generated files, tools/gcc295 and the headers of src/cc/include), runs its
# tools/gcc295/build.sh, which makes cc1.elf, and converts that with elf2ez.
# Needs arm-none-eabi-gcc in PATH (14.2 was used), python3, git, cmake.
# README.md has what was checked.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
rev=2d2c4c8fa77087b5edc42ab1616d78aec192b3b4
work="${CC1_WORK:-$root/build/cc1}"
mkdir -p "$work"
if [[ ! -d "$work/frank-dev/.git" ]]; then
    git clone --filter=blob:none --no-checkout https://github.com/rh1tech/frank-dev "$work/frank-dev"
fi
git -C "$work/frank-dev" fetch -q origin "$rev" 2>/dev/null || true
git -C "$work/frank-dev" checkout -q "$rev" -- third_party/gcc-2.95.3 tools/gcc295 tools/fkcc src/cc src/api src/net src/media
bash "$work/frank-dev/tools/gcc295/build.sh"
[[ -x "$root/tools/elf2ez" ]] || (cd "$root/apps/elf2ez" && ./build-host.sh >/dev/null)
out="${1:-$work}"
"$root/tools/elf2ez" /y -o "$out/CC1.EXE" "$work/frank-dev/build-gcc295/cc1.elf"
ls -l "$out/CC1.EXE"
