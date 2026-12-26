/* frank-dev: <alloca.h> */
#ifndef _ALLOCA_H
#define _ALLOCA_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__GNUC__) && !defined(__TINYC__)
#define alloca(n) __builtin_alloca(n)
#else
void *alloca(size_t n);
#endif
#ifdef __cplusplus
}
#endif
#endif
