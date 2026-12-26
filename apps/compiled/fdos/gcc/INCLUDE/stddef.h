/* frank-dev: <stddef.h> for programs compiled on the board. */
#ifndef _STDDEF_H
#define _STDDEF_H
#ifdef __cplusplus
extern "C" {
#endif
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
typedef __WCHAR_TYPE__ wchar_t;
typedef int ssize_t;
#ifndef NULL
#ifdef __cplusplus
#define NULL 0
#else
#define NULL ((void *)0)
#endif
#endif
#define offsetof(type, field) ((size_t) & ((type *)0)->field)
typedef union { long long ll; double d; } max_align_t;
#ifdef __cplusplus
}
#endif
#endif
