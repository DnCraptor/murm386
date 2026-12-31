/* frank-dev: <stdbool.h> */
#ifndef _STDBOOL_H
#define _STDBOOL_H
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__GCC295__)   /* gcc 2.95 has no _Bool: one byte, as the firmware's */
#define _Bool unsigned char
#endif
#define bool _Bool
#define true 1
#define false 0
#define __bool_true_false_are_defined 1
#ifdef __cplusplus
}
#endif
#endif
