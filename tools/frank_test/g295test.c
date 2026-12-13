/* Build with the on-device GCC driver, not a modern cross compiler:
 * gcc -v -O2 g295test.c -o g295test.elf
 * g295test.elf
 * Also convert the ELF using elf2ez and run the resulting EZ image.
 */
#include <stdio.h>
#include <stdint.h>

static volatile float sf_a = 7.5f, sf_b = 2.5f;
static volatile double df_a = 9.0, df_b = 2.0;
static volatile int si = -17;
static volatile unsigned int ui = 17;
static volatile long long di = -4294967296LL;
static volatile unsigned long long udi = 4294967296ULL;
static volatile union { uint32_t u; float f; } sf_nan = {0x7fc00000U};
static volatile union { uint64_t u; double d; } df_nan = {0x7ff8000000000000ULL};
static int failures;
#define CHECK(expr) do { if (!(expr)) { puts("FAIL: " #expr); ++failures; } } while (0)

static int combine(int a, int b, int c, int d) { return a + 2*b + 4*c + 8*d; }
static int (*volatile indirect)(int,int,int,int) = combine;

int main(void)
{
    CHECK(sf_a + sf_b == 10.0f);
    CHECK(sf_a - sf_b == 5.0f);
    CHECK(sf_a * sf_b == 18.75f);
    CHECK(sf_a / sf_b == 3.0f);
    CHECK(-sf_a == -7.5f);
    CHECK(df_a + df_b == 11.0);
    CHECK(df_a - df_b == 7.0);
    CHECK(df_a * df_b == 18.0);
    CHECK(df_a / df_b == 4.5);
    CHECK(-df_a == -9.0);
    CHECK((float)si == -17.0f);
    CHECK((double)si == -17.0);
    CHECK((int)sf_a == 7);
    CHECK((unsigned)sf_a == 7U);
    CHECK((int)df_a == 9);
    CHECK((unsigned)df_a == 9U);
    CHECK((long long)sf_a == 7LL);
    CHECK((unsigned long long)sf_a == 7ULL);
    CHECK((long long)df_a == 9LL);
    CHECK((unsigned long long)df_a == 9ULL);
    CHECK((float)di == -4294967296.0f);
    CHECK((double)di == -4294967296.0);
    CHECK((double)sf_a == 7.5);
    CHECK((float)df_a == 9.0f);
    CHECK(sf_a > sf_b && sf_a >= sf_b && sf_b < sf_a && sf_b <= sf_a);
    CHECK(df_a > df_b && df_a >= df_b && df_b < df_a && df_b <= df_a);
    CHECK(sf_nan.f != sf_a && !(sf_nan.f == sf_a));
    CHECK(!(sf_nan.f < sf_a) && !(sf_nan.f <= sf_a));
    CHECK(!(sf_nan.f > sf_a) && !(sf_nan.f >= sf_a));
    CHECK(df_nan.d != df_a && !(df_nan.d == df_a));
    CHECK(!(df_nan.d < df_a) && !(df_nan.d <= df_a));
    CHECK(!(df_nan.d > df_a) && !(df_nan.d >= df_a));
    CHECK(si / 3 == -5 && si % 3 == -2);
    CHECK(ui / 3U == 5U && ui % 3U == 2U);
    CHECK(di / 3LL == -1431655765LL && di % 3LL == -1LL);
    CHECK(udi / 3ULL == 1431655765ULL && udi % 3ULL == 1ULL);
    CHECK(indirect(1, 2, 3, 4) == 49);
    printf("gcc295 runtime: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
