/* frank-dev — the board's <inttypes.h> and the pointer-sized formats (32 bits) */
#ifndef FRANK_COMPAT_INTTYPES_H
#define FRANK_COMPAT_INTTYPES_H
#include_next <inttypes.h>
#ifndef PRIdPTR
#define PRIdPTR "d"
#define PRIiPTR "i"
#define PRIuPTR "u"
#define PRIxPTR "x"
#define PRIXPTR "X"
#endif
#endif
