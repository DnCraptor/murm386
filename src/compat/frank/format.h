/* printf for Frank programs: %e, %f and %g of a double as C has them.
 *
 * The firmware's own vsnprintf (the Pico SDK's) gives a double nine
 * decimals at most and zeros after them, and %g keeps its trailing zeros:
 * Wren's and Lua's "%.14g" printed 42 as 42.000000000000, and 0.1 lost
 * what is behind the ninth place. So these conversions are made here, with
 * up to 17 significant digits; all others go to the firmware's vsnprintf,
 * one at a time. A format without e, f or g goes there as a whole.
 *
 * The digits come from a multiplication or division by a power of ten that
 * keeps what a double loses, and a conversion to a 64-bit integer, rounded
 * to the nearest and a half to the even digit, as C does. tools/format_test
 * compares it with the C library of the host. No memory is allocated.
 * Included by stdio.c, and by tools/format_test on the host.
 */
#ifndef MURM_FRANK_FORMAT_H
#define MURM_FRANK_FORMAT_H
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FRANK_DIGITS 17

/* v * 10^k as a sum of two doubles, high and *rest: each step by a power of
 * ten up to 1e22, which a double has exactly, keeps in *rest what the
 * product or quotient lost (fma), so the sum is right to some 30 digits. */
static double frank_scale10(double v, int k, double *rest)
{
    static const double ten[] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11,
                                  1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
    double high = v, low = 0;
    while (k) {
        const int step = k > 22 ? 22 : k < -22 ? -22 : k;
        const double by = ten[step < 0 ? -step : step];
        if (step > 0) {
            const double product = high * by;
            low = low * by + fma(high, by, -product);
            high = product;
        } else {
            const double quotient = high / by;
            low = (fma(-quotient, by, high) + low) / by;
            high = quotient;
        }
        k -= step;
    }
    *rest = low;
    return high;
}

/* high + rest >= 0 to the nearest integer, a half to the even one */
static uint64_t frank_nearest(double high, double rest)
{
    uint64_t m = (uint64_t)high;
    double part = (high - (double)m) + rest;
    const double whole = floor(part);       /* (above 2^53 high has no fraction and rest is more than one) */
    m += (uint64_t)(int64_t)whole;
    part -= whole;
    if (part > 0.5 || (part == 0.5 && (m & 1u))) ++m;
    return m;
}

/* The first n digits (1..17) of v > 0, rounded; returns the decimal exponent
 * of the first one. */
static int frank_decimal(double v, int n, char digits[FRANK_DIGITS + 1])
{
    int binary;
    (void)frexp(v, &binary);
    int x = (int)floor((binary - 1) * 0.30102999566398120);
    uint64_t top = 1;
    for (int i = 0; i < n; ++i) top *= 10u;
    uint64_t m;
    for (int tries = 0; ; ++tries) {
        double rest;
        const double high = frank_scale10(v, n - 1 - x, &rest);
        m = frank_nearest(high, rest);
        if (m >= top && tries < 3) ++x;
        else if (m < top / 10u && tries < 3) --x;
        else break;
    }
    if (m >= top) m = top - 1u;
    for (int i = n - 1; i >= 0; --i) { digits[i] = (char)('0' + m % 10u); m /= 10u; }
    digits[n] = 0;
    return x;
}

typedef struct { char *out; size_t room, count; } frank_sink;
static void frank_put(frank_sink *s, char c)
{
    if (s->count + 1u < s->room) s->out[s->count] = c;
    s->count++;
}
static void frank_pad(frank_sink *s, char c, int n) { while (n-- > 0) frank_put(s, c); }

/* One of e, f, g with its flags: "-+ #0", width and precision (-1: none). */
static void frank_double(frank_sink *s, double v, char kind, const char *flags, int width, int precision)
{
    const int upper = kind == 'E' || kind == 'F' || kind == 'G';
    const int left = strchr(flags, '-') != NULL, alt = strchr(flags, '#') != NULL;
    char body[400], *b = body;
    char sign = signbit(v) ? '-' : strchr(flags, '+') ? '+' : strchr(flags, ' ') ? ' ' : 0;
    int zeros = strchr(flags, '0') != NULL && !left;
    if (isnan(v) || isinf(v)) {
        strcpy(body, isnan(v) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf"));
        b += 3;
        zeros = 0;
        if (isnan(v)) sign = 0;
    } else {
        char style = (char)(kind | 0x20);
        char digits[FRANK_DIGITS + 1];
        if (precision < 0) precision = 6;
        if (precision > 300) precision = 300;
        v = fabs(v);
        int x = 0, n = 1, strip = 0;
        if (style == 'g') {
            if (!precision) precision = 1;
            n = precision > FRANK_DIGITS ? FRANK_DIGITS : precision;
            if (v != 0) x = frank_decimal(v, n, digits);
            else memset(digits, '0', (size_t)n), digits[n] = 0;
            strip = !alt;
            if (x < -4 || x >= precision) { style = 'e'; precision--; }
            else { style = 'f'; precision -= x + 1; }
        } else if (style == 'e') {
            n = precision + 1 > FRANK_DIGITS ? FRANK_DIGITS : precision + 1;
            if (v != 0) x = frank_decimal(v, n, digits);
            else memset(digits, '0', (size_t)n), digits[n] = 0;
        } else {
            if (v != 0) {
                int binary;
                (void)frexp(v, &binary);
                x = (int)floor((binary - 1) * 0.30102999566398120);       /* (one too small at times) */
                n = x + 2 + precision;
                if (n > FRANK_DIGITS) n = FRANK_DIGITS;
                if (n >= 1) {
                    x = frank_decimal(v, n, digits);
                    /* the count of digits follows the exponent that came out */
                    const int wanted = x + 1 + precision > FRANK_DIGITS ? FRANK_DIGITS : x + 1 + precision;
                    if (wanted >= 1 && wanted != n) x = frank_decimal(v, n = wanted, digits);
                    else if (wanted < 1) n = 0;
                }
                if (n < 1) {            /* below the last place: 0 or, rounded up, 1 there */
                    double rest;
                    const double high = frank_scale10(v, precision, &rest);
                    digits[0] = frank_nearest(high, rest) ? '1' : '0';
                    digits[1] = 0; n = 1; x = -precision;
                    if (digits[0] == '0') x = 0;
                }
            } else { digits[0] = '0'; digits[1] = 0; }
        }
        if (style == 'e') {
            *b++ = digits[0];
            char *dot = b;
            if (precision > 0 || alt) *b++ = '.';
            for (int i = 1; i <= precision; ++i) *b++ = i < n ? digits[i] : '0';
            if (strip) { while (b > dot && b[-1] == '0') --b; if (b > dot && b[-1] == '.') --b; }
            *b++ = upper ? 'E' : 'e';
            *b++ = x < 0 ? '-' : '+';
            const unsigned ax = (unsigned)(x < 0 ? -x : x);
            if (ax >= 100u) *b++ = (char)('0' + ax / 100u);
            *b++ = (char)('0' + ax / 10u % 10u);
            *b++ = (char)('0' + ax % 10u);
        } else {
            /* digit i stands at the power x - i; from the power max(x, 0) down to -precision */
            for (int power = x > 0 ? x : 0; power >= 0; --power) {
                const int i = x - power;
                *b++ = i >= 0 && i < n ? digits[i] : '0';
            }
            char *dot = b;
            if (precision > 0 || alt) *b++ = '.';
            for (int power = -1; power >= -precision; --power) {
                const int i = x - power;
                *b++ = i >= 0 && i < n ? digits[i] : '0';
            }
            if (strip && b > dot) { while (b > dot + 1 && b[-1] == '0') --b; if (b[-1] == '.') --b; }
        }
    }
    const int length = (int)(b - body) + (sign != 0);
    if (!left && !zeros) frank_pad(s, ' ', width - length);
    if (sign) frank_put(s, sign);
    if (zeros) frank_pad(s, '0', width - length);
    for (const char *p = body; p < b; ++p) frank_put(s, *p);
    if (left) frank_pad(s, ' ', width - length);
}

static int frank_has_double(const char *fmt)
{
    for (; *fmt; ++fmt) {
        if (*fmt != '%') continue;
        ++fmt;
        while (*fmt && strchr("-+ #0123456789.*hlLzjt", *fmt)) ++fmt;
        if (!*fmt) break;
        if (strchr("eEfFgG", *fmt)) return 1;
    }
    return 0;
}

static int frank_vsnprintf(char *out, size_t room, const char *fmt, va_list ap)
{
    if (!frank_has_double(fmt)) return vsnprintf(out, room, fmt, ap);
    frank_sink s = { out, room, 0 };
    while (*fmt) {
        if (*fmt != '%') { frank_put(&s, *fmt++); continue; }
        char spec[48], flags[8], *sp = spec;
        unsigned nflags = 0;
        int width = -1, precision = -1, size = 0;       /* size: -2 hh, -1 h, 1 l, 2 ll, 3 z or t, 4 j, 5 L */
        ++fmt;
        while (*fmt && strchr("-+ #0", *fmt)) { if (nflags < sizeof flags - 2) flags[nflags++] = *fmt; ++fmt; }
        if (*fmt == '*') { width = va_arg(ap, int); ++fmt; if (width < 0) { width = -width; flags[nflags++] = '-'; } }
        else if (*fmt >= '0' && *fmt <= '9') { width = 0; while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0'); }
        flags[nflags] = 0;
        if (*fmt == '.') {
            ++fmt; precision = 0;
            if (*fmt == '*') { precision = va_arg(ap, int); ++fmt; }
            else while (*fmt >= '0' && *fmt <= '9') precision = precision * 10 + (*fmt++ - '0');
        }
        for (;; ++fmt) {
            if (*fmt == 'h') size = size == -1 ? -2 : -1;
            else if (*fmt == 'l') size = size == 1 ? 2 : 1;
            else if (*fmt == 'z' || *fmt == 't') size = 3;
            else if (*fmt == 'j') size = 4;
            else if (*fmt == 'L') size = 5;
            else break;
        }
        const char kind = *fmt;
        if (!kind) break;
        ++fmt;
        if (kind == '%') { frank_put(&s, '%'); continue; }
        if (strchr("eEfFgG", kind)) { frank_double(&s, va_arg(ap, double), kind, flags, width, precision); continue; }
        if (kind == 'n') { int *count = va_arg(ap, int *); if (count) *count = (int)s.count; continue; }
        /* the same conversion for the firmware's own: flags, width, precision, size, kind */
        *sp++ = '%';
        memcpy(sp, flags, nflags); sp += nflags;
        if (width >= 0) sp += sprintf(sp, "%d", width);
        if (precision >= 0) sp += sprintf(sp, ".%d", precision);
        if (size == 2 || size == 4) { *sp++ = 'l'; *sp++ = 'l'; }
        else if (size == 1) *sp++ = 'l';
        else if (size == 3) *sp++ = 'z';
        else if (size == -1) *sp++ = 'h';
        else if (size == -2) { *sp++ = 'h'; *sp++ = 'h'; }
        *sp++ = kind; *sp = 0;
        char *const at = s.count < s.room ? s.out + s.count : NULL;
        const size_t left = s.count < s.room ? s.room - s.count : 0;
        int n;
        if (kind == 's') n = snprintf(at, left, spec, va_arg(ap, const char *));
        else if (kind == 'p') n = snprintf(at, left, spec, va_arg(ap, void *));
        else if (kind == 'c') n = snprintf(at, left, spec, va_arg(ap, int));
        else if (size == 2 || size == 4) n = snprintf(at, left, spec, va_arg(ap, long long));
        else if (size == 1) n = snprintf(at, left, spec, va_arg(ap, long));
        else if (size == 3) n = snprintf(at, left, spec, va_arg(ap, size_t));
        else n = snprintf(at, left, spec, va_arg(ap, int));
        if (n > 0) s.count += (size_t)n;
    }
    if (s.room) s.out[s.count < s.room ? s.count : s.room - 1u] = 0;
    return (int)s.count;
}
#endif
