/*
 * printf of doubles for Frank programs (src/compat/frank/format.h) against
 * the C library of the host: random values and formats.
 *   tools/format_test/run.sh
 * Up to 17 significant digits every character must be the same. Beyond
 * that a double has no more, the C library goes on with the exact value and
 * we with zeros: those are only counted.
 */
#include <stdlib.h>
#include "../../src/compat/frank/format.h"

static int ours(char *out, size_t room, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = frank_vsnprintf(out, room, fmt, ap);
    va_end(ap);
    return n;
}
static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }

int main(void)
{
    static const double fixed[] = { 0, 1, 42, 0.1, 0.5, 1.5, 2.5, 100, 1e5, 1e6, 123456789, 1e-4, 1e-5, 9.9999, 0.000123456,
                                    3.14159265358979, 1e21, 1e22, 1e23, 1e100, 1e-100, 5e-324, 1.7976931348623157e308,
                                    999999.5, 0.999999, 9.5, 0.05, 1234.5678, 65536, 4294967296.0 };
    unsigned bad = 0, last = 0, cases = 0;
    for (unsigned k = 0; k < 400000 && bad < 20; ++k) {
        double v;
        if (k < 30 * 64) v = fixed[k / 64 % 30];
        else if (k & 1) { uint64_t bits = rnd(); memcpy(&v, &bits, 8); if (isnan(v) || isinf(v)) continue; }
        else v = (double)(int64_t)(rnd() % 2000000) / (double)(1 + rnd() % 1000);
        if (rnd() & 1) v = -v;
        char fmt[40], a[700], b[700];
        const char kind = "eEfFgG"[rnd() % 6];
        const int precision = (int)(rnd() % 19) - 1;
        static const char *const flag[] = { "", "-", "+", " ", "#", "0", "-+", "+0", "#0" };
        char *f = fmt;
        f += sprintf(f, "<%%%s", flag[rnd() % 9]);
        if (rnd() & 1) f += sprintf(f, "%u", (unsigned)(rnd() % 30));
        if (precision >= 0) f += sprintf(f, ".%d", precision);
        sprintf(f, "%c|%%d|%%s>", kind);
        if ((kind == 'f' || kind == 'F') && fabs(v) >= 1e17) continue;      /* more digits than a double has */
        const int na = ours(a, sizeof a, fmt, v, 7, "x"), nb = snprintf(b, sizeof b, fmt, v, 7, "x");
        ++cases;
        if (na == nb && !strcmp(a, b)) continue;
        /* how many significant digits were asked for */
        int digits = precision < 0 ? 6 : precision;
        if (kind == 'e' || kind == 'E') digits++;
        if (kind == 'f' || kind == 'F') digits += fabs(v) >= 1 ? (int)floor(log10(fabs(v))) + 1 : 0;
        if (digits > 17) { ++last; continue; }
        ++bad;
        printf("format %s of %.17g: ours %s, the library's %s\n", fmt, v, a, b);
    }
    /* a format without a double is the firmware's own, and the count of a long one is right */
    char small[8];
    if (ours(small, sizeof small, "%s %g", "abcdefgh", 1.5) != 12 || strcmp(small, "abcdefg")) { puts("truncation"); ++bad; }
    printf("format_test: %u cases, %u differ; %u more behind the 17th digit\n", cases, bad, last);
    return bad != 0;
}
