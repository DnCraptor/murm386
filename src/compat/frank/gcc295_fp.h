#ifndef MURM386_FRANK_GCC295_FP_H
#define MURM386_FRANK_GCC295_FP_H

#include <stdint.h>

/* GCC 2.95 Thumb/COFF (little-endian IEEE binary32/binary64 in core
 * registers) and our soft-float EABI have identical argument/result layouts
 * for these operations and conversions. Reuse the firmware math slots. */
#define FRANK_GCC295_FP_SLOTS \
    {"__addsf3", 41}, {"__subsf3", 42}, {"__mulsf3", 43}, \
    {"__divsf3", 44}, {"__negsf2", 45}, \
    {"__floatsisf", 52}, {"__fixsfsi", 54}, {"__fixunssfsi", 55}, \
    {"__floatdisf", 56}, {"__fixsfdi", 58}, {"__fixunssfdi", 59}, \
    {"__adddf3", 60}, {"__subdf3", 61}, {"__muldf3", 62}, \
    {"__divdf3", 63}, {"__negdf2", 64}, \
    {"__extendsfdf2", 71}, {"__truncdfsf2", 72}, \
    {"__floatsidf", 73}, {"__fixdfsi", 75}, {"__fixunsdfsi", 76}, \
    {"__floatdidf", 77}, {"__fixdfdi", 79}, {"__fixunsdfdi", 80}

/* Legacy libgcc comparisons return an ordering, NOT the EABI boolean.
 * Decode the IEEE representation in integer registers: no FP-mode/flush-to-
 * zero dependence, and both signs of zero compare equal. For unordered
 * operands, LT/LE require a positive result and GT/GE a negative result.
 * The integer argument types deliberately describe the soft-float ABI bits. */
#define FK_G295_ORDER(name, type, sign, infinity) \
static int name(type a, type b, int unordered) \
{ \
    const type ma = a & ((sign) - 1), mb = b & ((sign) - 1); \
    if (ma > (infinity) || mb > (infinity)) return unordered; \
    if (!(ma | mb) || a == b) return 0; \
    if ((a ^ b) & (sign)) return (a & (sign)) ? -1 : 1; \
    const int cmp = (ma > mb) - (ma < mb); \
    return (a & (sign)) ? -cmp : cmp; \
}
FK_G295_ORDER(fk_g295_sf_order, uint32_t, UINT32_C(0x80000000), UINT32_C(0x7f800000))
FK_G295_ORDER(fk_g295_df_order, uint64_t, UINT64_C(0x8000000000000000), UINT64_C(0x7ff0000000000000))
#undef FK_G295_ORDER

#define FK_G295_COMPARE(suffix, type) \
static int fk_g295_eq##suffix(type a, type b) { return fk_g295_##suffix##_order(a, b, 1) != 0; } \
static int fk_g295_lt##suffix(type a, type b) { return fk_g295_##suffix##_order(a, b, 1); } \
static int fk_g295_gt##suffix(type a, type b) { return fk_g295_##suffix##_order(a, b, -1); }
FK_G295_COMPARE(sf, uint32_t)
FK_G295_COMPARE(df, uint64_t)
#undef FK_G295_COMPARE

#define FRANK_GCC295_FP_EXPORTS(X) \
    X("__eqsf2", fk_g295_eqsf), X("__nesf2", fk_g295_eqsf), \
    X("__ltsf2", fk_g295_ltsf), X("__lesf2", fk_g295_ltsf), \
    X("__gtsf2", fk_g295_gtsf), X("__gesf2", fk_g295_gtsf), \
    X("__eqdf2", fk_g295_eqdf), X("__nedf2", fk_g295_eqdf), \
    X("__ltdf2", fk_g295_ltdf), X("__ledf2", fk_g295_ltdf), \
    X("__gtdf2", fk_g295_gtdf), X("__gedf2", fk_g295_gtdf)

#endif
