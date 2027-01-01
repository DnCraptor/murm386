#!/bin/bash
# frank-dev — MicroPython (the port "frank") as build-lang/micropython.elf
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
make -j8 ${OUT:+OUT=$OUT} "$@"
