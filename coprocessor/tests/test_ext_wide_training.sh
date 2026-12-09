#!/bin/sh
# Run from any directory; no Pico SDK required.
set -eu
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cc=${CC:-cc}
flags=${CFLAGS:--O2}
$cc -std=c11 $flags -Wall -Wextra -Werror coprocessor/tests/test_ext_forward_plan.c -o "$work/plan"
"$work/plan"
$cc -std=c11 $flags -Wall -Wextra -Werror coprocessor/tests/test_ext_wide_discovery.c -o "$work/discovery"
"$work/discovery"
for board in M1 M2; do
    $cc -std=c11 $flags -Wall -Wextra -Werror -DEXT_WIDE_TRAIN_TEST=1 -DBOARD_$board=1 \
        coprocessor/tests/test_ext_wide_training.c -o "$work/train-$board"
    "$work/train-$board"
done
