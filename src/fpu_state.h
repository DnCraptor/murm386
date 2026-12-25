/* The x87 as fpu.c and fast32_m33.S have it: offsets in struct FPU. */
#ifndef FPU_STATE_H
#define FPU_STATE_H
#define FPU_MODE  0             /* FPSCR with the rounding of CW */
#define FPU_WIDE  4             /* registers that are not in FPU_F; the next byte: more than 24 bits */
#define FPU_CW    6
#define FPU_SW    8
#define FPU_TOP   12
#define FPU_F     16            /* the registers as floats */
#endif
