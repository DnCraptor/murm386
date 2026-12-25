/* The x87 as fpu.c and fast32_m33.S have it: offsets in struct FPU. */
#ifndef FPU_STATE_H
#define FPU_STATE_H
#define FPU_MODE  0             /* FPSCR with the rounding of CW */
#define FPU_WIDE  4             /* registers that are not in FPU_F; the next byte: more than 24 bits */
#define FPU_TOP   6             /* and FPU_TOP + 1: the rounding of CW */
#define FPU_CW    8
#define FPU_SW    10
#define FPU_F     12            /* the registers as floats */
#endif
