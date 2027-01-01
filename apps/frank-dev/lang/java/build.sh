#!/bin/bash
# frank-dev — Java: miniJVM (third_party/minijvm) as build-lang/java.elf, and its class
# library, build-lang/minijvm_rt.jar (javac from a JDK: 8, or newer with --release 8)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/../.."
T=third_party/minijvm/c
B=build-lang/java
OUT=${1:-build-lang/java.elf}
mkdir -p "$B"
# the POSIX part, against the board's own headers
tools/fkcc -c -O2 -o "$B/posix.o" lang/java/posix_frank.c lang/java/net_frank.c lang/java/jvm_heap.c -- -w
# the board's API: natives (fkj_gen.h) and the package fk, from <fk.h>
python3 lang/common/fkapi.py java "$B/fkj_gen.h" "$B/fksrc"
# the JVM, against lang/java/compat's POSIX headers first
J=$T/jvm
U=$T/utils
tools/fkcc -O2 -o "$OUT" -Ilang/java/compat -I$T -I"$B" \
    $J/class_load.c $J/class.c $J/garbage.c $J/global.c $J/immix.c $J/interpreter.c $J/jni_io.c \
    $J/jni_reflect.c $J/jni_std.c $J/jvm_util.c $J/jvm.c $J/os_posix.c $J/runtime.c $J/jdwp.c $J/jit.c \
    $J/heapdump_hprof.c $U/arraylist.c $U/bytebuf.c $U/d_type.c $U/hashset.c $U/hashtable.c $U/linkedlist.c \
    $U/miniz_wrapper.c $U/miniz.c $U/tinycthread.c $U/utf8_string.c lang/java/java_main.c lang/java/java_frank.c lang/java/fk_java.c \
    "$B/posix.o" -- -w -include stdint.h -fno-strict-aliasing -fwrapv
# the class library
if command -v javac >/dev/null; then
    rm -rf "$B/classes" && mkdir -p "$B/classes"
    find third_party/minijvm/java/src/main/java "$B/fksrc" -name "*.java" > "$B/src.txt"
    V=$(javac -version 2>&1 | sed 's/javac \([0-9]*\).*/\1/')
    if [ "$V" = 1 ]; then javac -nowarn -bootclasspath . -encoding utf-8 -d "$B/classes" @"$B/src.txt" 2>/dev/null
    else javac -nowarn --release 8 -encoding utf-8 -d "$B/classes" @"$B/src.txt" 2>/dev/null; fi
    [ -d third_party/minijvm/java/src/main/resource ] && cp -R third_party/minijvm/java/src/main/resource/. "$B/classes/"
    # its licences go with it (third_party/minijvm/LICENSE)
    mkdir -p "$B/classes/META-INF"
    cp third_party/minijvm/java/LICENSE third_party/minijvm/java/MIT_LICENSE \
       third_party/minijvm/java/CLASSPATH_EXCEPTION "$B/classes/META-INF/"
    (cd "$B/classes" && jar cf ../../minijvm_rt.jar .)
    echo "build-lang/minijvm_rt.jar: $(wc -c < build-lang/minijvm_rt.jar) bytes"
fi
