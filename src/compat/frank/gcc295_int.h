#ifndef MURM386_FRANK_GCC295_INT_H
#define MURM386_FRANK_GCC295_INT_H

/* Legacy Thumb/COFF integer helper ABI.  These are separate from the
 * modern EABI entry points, e.g. __aeabi_idivmod returns two registers. */
#include <stdint.h>

static int32_t fk_g295_div32(int32_t a, int32_t b)
{
    if (!b) frank_abort();
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
static int32_t fk_g295_mod32(int32_t a, int32_t b)
{
    if (!b) frank_abort();
    if (a == INT32_MIN && b == -1) return 0;
    return a % b;
}
static uint32_t fk_g295_udiv32(uint32_t a, uint32_t b)
{
    if (!b) frank_abort();
    return a / b;
}
static uint32_t fk_g295_umod32(uint32_t a, uint32_t b)
{
    if (!b) frank_abort();
    return a % b;
}
static uint64_t fk_g295_mul64(uint64_t a, uint64_t b) { return a*b; }
static int64_t fk_g295_div64(int64_t a, int64_t b)
{
    if (!b) frank_abort();
    if (a == INT64_MIN && b == -1) return INT64_MIN;
    return a / b;
}
static int64_t fk_g295_mod64(int64_t a, int64_t b)
{
    if (!b) frank_abort();
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}
static uint64_t fk_g295_udiv64(uint64_t a, uint64_t b)
{
    if (!b) frank_abort();
    return a / b;
}
static uint64_t fk_g295_umod64(uint64_t a, uint64_t b)
{
    if (!b) frank_abort();
    return a % b;
}
static uint64_t fk_g295_shl64(uint64_t a, unsigned b) { return b < 64 ? a<<b : 0; }
static uint64_t fk_g295_shr64(uint64_t a, unsigned b) { return b < 64 ? a>>b : 0; }
static int64_t fk_g295_sar64(int64_t a, unsigned b) { return b < 64 ? a>>b : (a < 0 ? -1 : 0); }
static uint64_t fk_g295_neg64(uint64_t a) { return 0-a; }
/* libgcc comparison convention: 0 less, 1 equal, 2 greater. */
static int fk_g295_cmp64(int64_t a, int64_t b) { return 1+(a>b)-(a<b); }
static int fk_g295_ucmp64(uint64_t a, uint64_t b) { return 1+(a>b)-(a<b); }

#define FRANK_GCC295_INT_EXPORTS(X) \
    X("__divsi3", fk_g295_div32), X("__modsi3", fk_g295_mod32), \
    X("__udivsi3", fk_g295_udiv32), X("__umodsi3", fk_g295_umod32), \
    X("__muldi3", fk_g295_mul64), X("__divdi3", fk_g295_div64), \
    X("__moddi3", fk_g295_mod64), X("__udivdi3", fk_g295_udiv64), \
    X("__umoddi3", fk_g295_umod64), X("__ashldi3", fk_g295_shl64), \
    X("__ashrdi3", fk_g295_sar64), X("__lshrdi3", fk_g295_shr64), \
    X("__negdi2", fk_g295_neg64), X("__cmpdi2", fk_g295_cmp64), \
    X("__ucmpdi2", fk_g295_ucmp64)

#endif
