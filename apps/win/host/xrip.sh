#!/usr/bin/env bash
# WINN's host tests on the CPU core of the firmware, XRIP with its fast
# interpreters fast16 and fast32, instead of src/i386.c: ARM code under
# qemu-arm (packages gcc-arm-linux-gnueabihf, qemu-user).
#   ./xrip.sh                                the NE programs of `make check`
#   ./xrip.sh scripts/ow32.txt PROGMAN       a script on winhost, as ./winhost
#   ./xrip.sh -b                             builds both only
#   ./xrip.sh -t ...                         the same with the traces (JITMODE 2)
# XRIP_STATS=1: at the end, how much of the guest the fast interpreters ran.
# The build is in $TMPDIR/winn-xrip (all sources are links there).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
out="${TMPDIR:-/tmp}/winn-xrip" traces=
[[ "${1:-}" != -t ]] || { traces=TRACES=1; out+=-traces; shift; }
mkdir -p "$out/apps/win/host"
ln -sfn "$root/src" "$out/src"
ln -sfn "$root/tools" "$out/tools"
for d in "$root"/apps/*/; do d="${d%/}"; [[ "$d" == */win ]] || ln -sfn "$d" "$out/apps/${d##*/}"; done
for d in "$here"/../*; do [[ "$d" == */host ]] || ln -sfn "$(readlink -f "$d")" "$out/apps/win/${d##*/}"; done
( cd "$here" && git ls-files --cached --others --exclude-standard | cut -d/ -f1 | sort -u ) | while read -r f; do
    ln -sfn "$here/$f" "$out/apps/win/host/$f"
done
cd "$out/apps/win/host"
make -s XRIP=1 $traces -j"$(nproc)" test_ne_run winhost HOSTWIN 2>&1 | grep -v "Warray-bounds\|^ \|^In \|inlined from" >&2 || true
[[ "${1:-}" != -b ]] || exit 0
if [[ $# == 0 ]]; then
    exec qemu-arm ./test_ne_run NEDIALOG.EXE NELOOP-fixture.exe NEFAULT.EXE NEHANG.EXE NESTACK.EXE NECLI.EXE \
        NEOUT.EXE NECR0.EXE NEHLT.EXE NEFPU.EXE NEUNDEF.EXE OWHELLO.EXE OWBUSY.EXE OWSEGS.EXE
fi
exec qemu-arm ./winhost "$@"
