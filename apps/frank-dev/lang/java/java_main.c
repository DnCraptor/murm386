/*
 * frank-dev — miniJVM's launcher (third_party/minijvm/c/main.c) as it is,
 * its main renamed: java_frank.c's main calls it with the options.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define main minijvm_main
#include "../../third_party/minijvm/c/main.c"
