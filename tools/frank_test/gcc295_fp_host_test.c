/* Host regression for the legacy comparisons. Build with:
 * cc -std=c11 -O2 -Wall -Wextra -Werror gcc295_fp_host_test.c -o fp_test
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../src/compat/frank/gcc295_fp.h"

#define TEST(type, ftype, suffix, sign, infinity, quietnan) do { \
    const type values[] = {0, sign, 1, (sign)|1, \
        (infinity)-1, (sign)|((infinity)-1), infinity, \
        (sign)|(infinity), quietnan, (sign)|(quietnan), \
        (infinity)|1, (sign)|(infinity)|1}; \
    for (unsigned i = 0; i < sizeof values / sizeof values[0]; ++i) \
        for (unsigned j = 0; j < sizeof values / sizeof values[0]; ++j) { \
            type x = values[i], y = values[j]; \
            ftype a, b; memcpy(&a, &x, sizeof a); memcpy(&b, &y, sizeof b); \
            assert((fk_g295_eq##suffix(x,y) == 0) == (a == b)); \
            assert((fk_g295_eq##suffix(x,y) != 0) == (a != b)); \
            assert((fk_g295_lt##suffix(x,y) < 0) == (a < b)); \
            assert((fk_g295_lt##suffix(x,y) <= 0) == (a <= b)); \
            assert((fk_g295_gt##suffix(x,y) > 0) == (a > b)); \
            assert((fk_g295_gt##suffix(x,y) >= 0) == (a >= b)); \
        } \
} while (0)

int main(void)
{
    _Static_assert(sizeof(float)==4 && sizeof(double)==8, "IEEE host required");
    TEST(uint32_t, float, sf, UINT32_C(0x80000000), UINT32_C(0x7f800000), UINT32_C(0x7fc00000));
    TEST(uint64_t, double, df, UINT64_C(0x8000000000000000), UINT64_C(0x7ff0000000000000), UINT64_C(0x7ff8000000000000));
    puts("gcc295 comparisons: PASS");
    return 0;
}
