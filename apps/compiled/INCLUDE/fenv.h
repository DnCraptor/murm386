/* frank-dev: <fenv.h>: the rounding is always to nearest */
#ifndef _FENV_H
#define _FENV_H
#ifdef __cplusplus
extern "C" {
#endif
#define FE_TONEAREST 0
#define FE_DOWNWARD 1
#define FE_UPWARD 2
#define FE_TOWARDZERO 3
#define fegetround() FE_TONEAREST
#define fesetround(r) ((r) == FE_TONEAREST ? 0 : -1)
#ifdef __cplusplus
}
#endif
#endif
