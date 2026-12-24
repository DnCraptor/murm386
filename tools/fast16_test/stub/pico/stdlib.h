/* Host stubs for tools/fast16_test: the few SDK names src/xrip386 uses. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define __time_critical_func(name) name
#define __not_in_flash_func(name) name
#define __not_in_flash(group)
#define __force_inline inline __attribute__((always_inline))
#ifndef likely
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif
typedef unsigned int uint;
void panic(const char *format, ...) __attribute__((noreturn));
#define hard_assert(x) ((void)(x))
