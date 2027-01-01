/* frank-dev: <stdarg.h>, for TinyCC and gcc 2.95 on the board and for gcc on a PC.
 * TinyCC's Thumb-2 code: a variadic function's arguments lie on the stack one
 * after another, va_list points at the next one. gcc: its built-ins. Both are
 * the AAPCS va_list, one pointer, so the firmware's vprintf takes either.
 * gcc 2.95 (the gcc command, __GCC295__): its own built-in for the first one. */
#ifndef _STDARG_H
#define _STDARG_H
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__GCC295__)
typedef char *va_list;
#define va_start(ap, last) (ap = (va_list)__builtin_next_arg(last))
#define va_arg(ap, type) (*(type *)((ap += ((sizeof(type) + 3) & ~3)) - ((sizeof(type) + 3) & ~3)))
#define va_copy(dest, src) (dest) = (src)
#define va_end(ap) ((void)0)
#elif defined(__GNUC__) && !defined(__TINYC__)
typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#define va_end(ap) __builtin_va_end(ap)
#else
typedef char *va_list;
#define __fk_alignof(type) ((int)&((struct { char c; type x; } *)0)->x)
#define __fk_align(addr, type) (((unsigned)(addr) + __fk_alignof(type) - 1) & ~(__fk_alignof(type) - 1))
#define va_start(ap, last) ap = ((char *)&(last)) + ((sizeof(last) + 3) & ~3)
#define va_arg(ap, type) \
    (ap = (void *)((__fk_align(ap, type) + sizeof(type) + 3) & ~3), *(type *)(ap - ((sizeof(type) + 3) & ~3)))
#define va_copy(dest, src) (dest) = (src)
#define va_end(ap) ((void)0)
#endif
typedef va_list __gnuc_va_list;
#ifdef __cplusplus
}
#endif
#endif
