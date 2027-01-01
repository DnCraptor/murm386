/* Frank application ABI, backed by the native FreeDOS runtime.
 * API names and signatures follow frank-dev, Copyright (c) 2026
 * Mikhail Matveev <xtreme@rh1.tech> (https://github.com/rh1tech/frank-dev).
 * The stdio ABI is implemented in a separate per-process module.
 */
#include "exports.h"
#include "../../../apps/api/dos_frank.h"
#include "frank_stdio.h"
#include "frank_input.h"
#include "frank_text.h"
#include "frank_gfx.h"
#include "frank_pcm.h"
#include <pico.h>

#if defined(PICO_RP2350) && PICO_RP2350
#include <pico/time.h>
#include "../../misc.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <errno.h>
#include <time.h>

extern unsigned long dos_api_table_ptrs[];
extern void *dos_api_memcpy(void *dst, const void *src, size_t size);
extern void *nf_memset(void *dst, int c, size_t size);
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

extern void arm_elf_process_exit(int status) __attribute__((noreturn));

#include "threads.h"

/* Use the native child's recovery frame, never firmware libc abort().
 * Console output must go through Frank's DOS-aware stdio adapter. */
static void frank_abort(void)
{
    typedef int (*print_fn)(const char *, ...);
    print_fn print = (print_fn)frank_stdio_lookup("printf");
    if (print) print("\nabort()\n");
    frank_thread_leave();
    arm_elf_process_exit(-2);
}
static void frank_assert_fail(const char *expr, const char *file, int line)
{
    typedef int (*print_fn)(const char *, ...);
    print_fn print = (print_fn)frank_stdio_lookup("printf");
    if (print) print("\n%s:%d: assertion failed: %s\n", file, line, expr);
    frank_thread_leave();
    arm_elf_process_exit(-3);
}

/* GCC 2.95 Thumb/COFF emits this constructor hook even for plain C.
 * Standalone C objects have no COFF constructor list. */
static void frank_gccmain(void) {}

#include "gcc295_int.h"
#include "gcc295_fp.h"
#include "gcc295_via.h"

/* Where a program waits, its other threads have their turn (threads.h). */
static void frank_yield(void) { (void)arm_elf_yield(); frank_thread_next(); }
static void frank_thread_join(int thread)
{
    while (frank_thread_alive(thread) && thread != frank_thread_self() && !terminate_requested())
        frank_yield();
}
/* The main program's exit is the program's. */
static void frank_thread_exit(void)
{
    if (frank_thread_self() == 0) arm_elf_process_exit(0);
    frank_thread_over();
}
/* exit() from a thread: back to the main program's stack (threads.h). */
static void frank_exit(int status)
{
    frank_thread_leave();
    ((void (*)(int))dos_api_table_ptrs[11])(status);
}
static unsigned long long frank_time_us(void) { return time_us_64(); }
static void frank_sleep_ms(unsigned ms)
{
    const uint64_t start = time_us_64();
    const uint64_t duration = (uint64_t)ms * 1000u;
    while (time_us_64() - start < duration && !terminate_requested())
        frank_yield();
}
static uintptr_t frank_lookup_supported(const char *name);
static void *frank_sym(const char *name) { return (void *)frank_lookup_supported(name); }

/* Match the Frank process API, not the firmware's libc process state. */
static unsigned frank_sleep(unsigned seconds)
{
    const uint64_t start = time_us_64();
    const uint64_t duration = (uint64_t)seconds * 1000000u;
    while (time_us_64() - start < duration && !terminate_requested())
        frank_yield();
    return 0; /* upstream's cooperative sleep return convention */
}
static int frank_usleep(unsigned long us)
{
    const uint64_t start = time_us_64();
    /* Frank rounds microsecond requests up to milliseconds. */
    const uint64_t duration = (((uint64_t)us + 999u) / 1000u) * 1000u;
    while (time_us_64() - start < duration && !terminate_requested())
        frank_yield();
    return 0;
}
static unsigned long frank_clock(void) { return (unsigned long)(time_us_64() / 1000u); }

/* Frank time_t is signed 64-bit, even on ARM32. Do not expose newlib's
 * timeval layout or its independent wall-clock state. */
typedef struct {
    int64_t tv_sec;
    int32_t tv_usec;
} FrankTimeval;
_Static_assert(sizeof(CmosRtcDate) == 24, "Frank RTC date ABI");
_Static_assert(offsetof(FrankTimeval, tv_usec) == 8, "Frank timeval ABI");
static int64_t frank_time(int64_t *out)
{
    const int64_t now = cmos_rtc_snapshot(NULL);
    if (out) *out = now;
    return now;
}
static int frank_gettimeofday(FrankTimeval *out, void *tz)
{
    (void)tz;
    if (out) {
        uint32_t usec;
        out->tv_sec = cmos_rtc_snapshot(&usec);
        out->tv_usec = (int32_t)usec;
    }
    return 0;
}
/* Frank's time_t is signed 64-bit and its tm is exactly nine ints.
 * The virtual clock is local already: no second timezone adjustment. */
typedef struct {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year;
    int tm_wday, tm_yday, tm_isdst;
} FrankTm;
_Static_assert(sizeof(FrankTm) == 36, "Frank tm ABI");

static FrankTm *frank_gmtime_r(const int64_t *t, FrankTm *out)
{
    /* Bound the civil conversion to years 1..9999, independently of RTC's
     * 32-bit seconds and of newlib's time_t width. */
    if (!t || !out || *t < -62135596800LL || *t > 253402300799LL)
        return NULL;
    int64_t days = *t / 86400;
    int tod = (int)(*t % 86400);
    if (tod < 0) { tod += 86400; --days; }
    int32_t y;
    uint32_t m, d;
    rtc_civil_from_days((int32_t)days, &y, &m, &d);
    int wday = (int)((days + 4) % 7);
    if (wday < 0) wday += 7;
    *out = (FrankTm){tod % 60, tod / 60 % 60, tod / 3600,
                     (int)d, (int)m - 1, y - 1900, wday,
                     (int)(days - rtc_days_from_civil(y, 1, 1)), 0};
    return out;
}
static FrankTm *frank_gmtime(const int64_t *t)
{
    static FrankTm result;
    return frank_gmtime_r(t, &result);
}
static int64_t frank_mktime(FrankTm *tm)
{
    if (!tm) return -1;
    int64_t year = (int64_t)tm->tm_year + 1900 + tm->tm_mon / 12;
    int mon = tm->tm_mon % 12;
    if (mon < 0) { mon += 12; --year; }
    if (year < 1 || year > 9999) return -1;
    const int64_t days = (int64_t)rtc_days_from_civil((int32_t)year,
                                                    (uint32_t)mon + 1, 1)
                         + (int64_t)tm->tm_mday - 1;
    const int64_t t = days * 86400 + (int64_t)tm->tm_hour * 3600
                      + (int64_t)tm->tm_min * 60 + tm->tm_sec;
    return frank_gmtime_r(&t, tm) ? t : -1;
}
static double frank_difftime(int64_t a, int64_t b)
{
    /* Subtract before converting to double, without signed overflow. */
    if (a >= b) return (double)((uint64_t)a - (uint64_t)b);
    return -(double)((uint64_t)b - (uint64_t)a);
}
static char *frank_asctime(const FrankTm *tm)
{
    static char text[26];
    static const char days[] = "SunMonTueWedThuFriSat";
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (!tm || (unsigned)tm->tm_wday > 6 || (unsigned)tm->tm_mon > 11 ||
        tm->tm_year < -1899 || tm->tm_year > 8099 ||
        tm->tm_mday < 1 || tm->tm_mday > 31 ||
        (unsigned)tm->tm_hour > 23 || (unsigned)tm->tm_min > 59 ||
        (unsigned)tm->tm_sec > 60) return NULL;
    int n = snprintf(text, sizeof text, "%.3s %.3s %2d %02d:%02d:%02d %04d\n",
                     days + tm->tm_wday * 3, months + tm->tm_mon * 3,
                     tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec,
                     tm->tm_year + 1900);
    return n == 25 ? text : NULL;
}
static char *frank_ctime(const int64_t *t)
{
    FrankTm tm;
    return frank_gmtime_r(t, &tm) ? frank_asctime(&tm) : NULL;
}

/* Pass a real newlib struct tm, never the application's ABI struct.
 * No timezone conversion: both APIs receive the supplied calendar fields. */
static size_t frank_strftime(char *dst, size_t cap, const char *fmt, const FrankTm *src)
{
    if (!src) return 0;
    struct tm tm = {0};
    tm.tm_sec = src->tm_sec; tm.tm_min = src->tm_min;
    tm.tm_hour = src->tm_hour; tm.tm_mday = src->tm_mday;
    tm.tm_mon = src->tm_mon; tm.tm_year = src->tm_year;
    tm.tm_wday = src->tm_wday; tm.tm_yday = src->tm_yday;
    tm.tm_isdst = src->tm_isdst;
    return strftime(dst, cap, fmt, &tm);
}

static int frank_isatty(int fd) { return fd >= 0 && fd <= 2; }
static char *frank_getenv(const char *name)
{
    if (!name) return NULL;
    if (!strcmp(name, "HOME")) return "/";
    if (!strcmp(name, "TMPDIR") || !strcmp(name, "TMP") || !strcmp(name, "TEMP"))
        return "/frankdev/tmp";
    return NULL;
}
static int frank_system(const char *cmd) { return cmd ? -1 : 0; }

/* ARM EABI memory helpers differ from the C library signatures. */
static void frank_aeabi_memcpy(void *d, const void *s, size_t n)
{ (void)dos_api_memcpy(d, s, n); }
static void frank_aeabi_memset(void *d, size_t n, int c)
{ (void)nf_memset(d, c, n); }
static void frank_aeabi_memmove(void *d, const void *s, size_t n)
{ (void)memmove(d, s, n); }

static void frank_aeabi_memclr(void *d, size_t n)
{ (void)nf_memset(d, 0, n); }

/* Frank jmp_buf: 26 words, in upstream's register order. These are
 * direct Thumb entry points, not C wrappers with a transient stack frame. */
__asm__(".syntax unified\n.thumb\n.text\n.align 1\n"
        ".global murm_frank_setjmp\n.type murm_frank_setjmp, %function\n"
        ".thumb_func\nmurm_frank_setjmp:\n"
        "mov ip, sp\n"
        "stmia r0!, {r4-r11, ip, lr}\n"
        "vstmia r0!, {d8-d15}\n"
        "movs r0, #0\nbx lr\n"
        ".size murm_frank_setjmp, .-murm_frank_setjmp\n"
        ".global murm_frank_longjmp\n.type murm_frank_longjmp, %function\n"
        ".thumb_func\nmurm_frank_longjmp:\n"
        "ldmia r0!, {r4-r11, ip, lr}\n"
        "vldmia r0!, {d8-d15}\n"
        "mov sp, ip\nmovs r0, r1\nit eq\nmoveq r0, #1\nbx lr\n"
        ".size murm_frank_longjmp, .-murm_frank_longjmp\n");
extern int murm_frank_setjmp(int env[26]);
extern void murm_frank_longjmp(int env[26], int value);

/* Small, locale-independent string helpers; no new libc archive members. */
static size_t fk_strspn(const char *s, const char *accept)
{
    const char *p = s;
    while (*p && strchr(accept, (unsigned char)*p)) ++p;
    return (size_t)(p-s);
}
static size_t fk_strcspn(const char *s, const char *reject)
{
    const char *p = s;
    while (*p && !strchr(reject, (unsigned char)*p)) ++p;
    return (size_t)(p-s);
}
static char *fk_strpbrk(const char *s, const char *accept)
{
    s += fk_strcspn(s, accept);
    return *s ? (char *)s : NULL;
}
static char *fk_strtok_r(char *s, const char *delim, char **save)
{
    if (!s) s = *save;
    if (!s) return NULL;
    s += fk_strspn(s, delim);
    if (!*s) { *save = s; return NULL; }
    char *end = s + fk_strcspn(s, delim);
    if (*end) *end++ = '\0';
    *save = end;
    return s;
}
static char *fk_strtok(char *s, const char *delim)
{
    static char *save;
    return fk_strtok_r(s, delim, &save);
}
static char *fk_strsep(char **s, const char *delim)
{
    char *start = *s;
    if (!start) return NULL;
    char *end = start + fk_strcspn(start, delim);
    if (*end) { *end = '\0'; *s = end+1; }
    else *s = NULL;
    return start;
}
static size_t fk_strlcpy(char *d, const char *s, size_t n)
{
    const size_t len = strlen(s);
    if (n) {
        const size_t count = len < n-1 ? len : n-1;
        for (size_t i=0; i<count; ++i) d[i]=s[i];
        d[count]='\0';
    }
    return len;
}
static size_t fk_strlcat(char *d, const char *s, size_t n)
{
    size_t len = 0;
    while (len<n && d[len]) ++len;
    return len + (len==n ? strlen(s) : fk_strlcpy(d+len,s,n-len));
}
static void *fk_memrchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    while (n) { --n; if (p[n]==(unsigned char)c) return (void *)(p+n); }
    return NULL;
}

/* Frank's ctype.h specifies ASCII, independent of the firmware locale.
 * Use unsigned ranges to avoid signed overflow even for invalid inputs. */
static int fk_c_digit(int c) { return (unsigned)c-'0' < 10u; }
static int fk_c_lower(int c) { return (unsigned)c-'a' < 26u; }
static int fk_c_upper(int c) { return (unsigned)c-'A' < 26u; }
static int fk_c_alpha(int c) { return ((unsigned)c | 32u)-'a' < 26u; }
static int fk_c_alnum(int c) { return fk_c_alpha(c) || fk_c_digit(c); }
static int fk_c_cntrl(int c) { return (unsigned)c < 32u || c == 127; }
static int fk_c_graph(int c) { return (unsigned)c-33u < 94u; }
static int fk_c_print(int c) { return (unsigned)c-32u < 95u; }
static int fk_c_punct(int c) { return fk_c_graph(c) && !fk_c_alnum(c); }
static int fk_c_space(int c) { return c == ' ' || (unsigned)c-9u < 5u; }
static int fk_c_xdigit(int c) { return fk_c_digit(c) || (((unsigned)c | 32u)-'a' < 6u); }
static int fk_c_tolower(int c) { return fk_c_upper(c) ? c+32 : c; }

/* Math calls use the firmware's softfp ABI, but not its errno namespace.
 * Keep the DOS API table unchanged; only Frank's name resolver uses these
 * wrappers. Do not clear an application's errno after successful calls. */
static void frank_math_errno(int saved)
{
    const int e = errno;
    errno = saved;
    if (e) {
        int *app_errno = (int *)frank_stdio_lookup("errno");
        if (app_errno)
            *app_errno = e == EDOM ? 33 : e == ERANGE ? 34 : e == EINVAL ? 22 : 5;
    }
}

/* Single source of truth for the signatures and exported names. */
#define FRANK_MATH_LIST(U, B, T) \
    U(sin, double, double) \
    U(cos, double, double) \
    U(tan, double, double) \
    U(asin, double, double) \
    U(acos, double, double) \
    U(atan, double, double) \
    U(sinh, double, double) \
    U(cosh, double, double) \
    U(tanh, double, double) \
    U(exp, double, double) \
    U(exp2, double, double) \
    U(log, double, double) \
    U(log2, double, double) \
    U(log10, double, double) \
    U(sqrt, double, double) \
    U(cbrt, double, double) \
    U(fabs, double, double) \
    U(floor, double, double) \
    U(ceil, double, double) \
    U(round, double, double) \
    U(trunc, double, double) \
    U(expm1, double, double) \
    U(log1p, double, double) \
    U(asinh, double, double) \
    U(acosh, double, double) \
    U(atanh, double, double) \
    U(rint, double, double) \
    U(nearbyint, double, double) \
    U(logb, double, double) \
    B(atan2, double, double, double) \
    B(pow, double, double, double) \
    B(hypot, double, double, double) \
    B(fmod, double, double, double) \
    B(fmin, double, double, double) \
    B(fmax, double, double, double) \
    B(copysign, double, double, double) \
    B(nextafter, double, double, double) \
    B(remainder, double, double, double) \
    B(fdim, double, double, double) \
    U(sinf, float, float) \
    U(cosf, float, float) \
    U(tanf, float, float) \
    U(asinf, float, float) \
    U(acosf, float, float) \
    U(atanf, float, float) \
    U(expf, float, float) \
    U(logf, float, float) \
    U(log10f, float, float) \
    U(sqrtf, float, float) \
    U(fabsf, float, float) \
    U(floorf, float, float) \
    U(ceilf, float, float) \
    U(roundf, float, float) \
    U(truncf, float, float) \
    U(exp2f, float, float) \
    U(log2f, float, float) \
    U(sinhf, float, float) \
    U(coshf, float, float) \
    U(tanhf, float, float) \
    U(cbrtf, float, float) \
    U(rintf, float, float) \
    B(atan2f, float, float, float) \
    B(powf, float, float, float) \
    B(fmodf, float, float, float) \
    B(hypotf, float, float, float) \
    B(copysignf, float, float, float) \
    B(fminf, float, float, float) \
    B(fmaxf, float, float, float) \
    B(nextafterf, float, float, float) \
    B(ldexp, double, double, int) \
    B(frexp, double, double, int *) \
    B(modf, double, double, double *) \
    B(scalbn, double, double, int) \
    B(ldexpf, float, float, int) \
    B(frexpf, float, float, int *) \
    B(modff, float, float, float *) \
    T(fma, double, double, double, double) \
    U(ilogb, int, double) \
    U(lround, long, double) \
    U(lrint, long, double) \
    U(llround, long long, double) \
    U(llrint, long long, double) \
    U(lroundf, long, float)

#define FK_MATH1(n, r, a) \
    static r fk_math_##n(a x) { \
        int saved = errno; errno = 0; \
        r result = n(x); frank_math_errno(saved); return result; \
    }
#define FK_MATH2(n, r, a, b) \
    static r fk_math_##n(a x, b y) { \
        int saved = errno; errno = 0; \
        r result = n(x, y); frank_math_errno(saved); return result; \
    }
#define FK_MATH3(n, r, a, b, c) \
    static r fk_math_##n(a x, b y, c z) { \
        int saved = errno; errno = 0; \
        r result = n(x, y, z); frank_math_errno(saved); return result; \
    }
FRANK_MATH_LIST(FK_MATH1, FK_MATH2, FK_MATH3)
#undef FK_MATH1
#undef FK_MATH2
#undef FK_MATH3

/* Frank errno.h assigns POSIX/Linux numbers, not newlib's numbers. */
static char *frank_strerror(int e)
{
    switch (e) {
    case 0: return "Success";
    case 1: return "Operation not permitted";
    case 2: return "No such file or directory";
    case 4: return "Interrupted system call";
    case 5: return "Input/output error";
    case 9: return "Bad file descriptor";
    case 11: return "Resource temporarily unavailable";
    case 12: return "Cannot allocate memory";
    case 13: return "Permission denied";
    case 16: return "Device or resource busy";
    case 17: return "File exists";
    case 18: return "Invalid cross-device link";
    case 20: return "Not a directory";
    case 21: return "Is a directory";
    case 22: return "Invalid argument";
    case 24: return "Too many open files";
    case 28: return "No space left on device";
    case 32: return "Broken pipe";
    case 33: return "Numerical argument out of domain";
    case 34: return "Numerical result out of range";
    case 36: return "File name too long";
    case 38: return "Function not implemented";
    case 39: return "Directory not empty";
    case 95: return "Operation not supported";
    case 98: return "Address already in use";
    case 104: return "Connection reset by peer";
    case 107: return "Transport endpoint is not connected";
    case 110: return "Connection timed out";
    case 111: return "Connection refused";
    case 115: return "Operation now in progress";
    default: return "Unknown error";
    }
}

/* Keep existing compiler-runtime entry points and their exact calling
 * convention (particularly the multi-register divmod helpers). */
static const struct { const char *name; unsigned slot; } dos_exports[] = {
    {"__aeabi_fadd", 41}, {"__aeabi_fsub", 42},
    {"__aeabi_fmul", 43}, {"__aeabi_fdiv", 44},
    {"__aeabi_fcmpeq", 46}, {"__aeabi_fcmpge", 47},
    {"__aeabi_fcmpgt", 48}, {"__aeabi_fcmple", 49},
    {"__aeabi_fcmplt", 50}, {"__aeabi_fcmpun", 51},
    {"__aeabi_i2f", 52}, {"__aeabi_ui2f", 53},
    {"__aeabi_f2iz", 54}, {"__aeabi_f2uiz", 55},
    {"__aeabi_l2f", 56}, {"__aeabi_ul2f", 57},
    {"__aeabi_f2lz", 58}, {"__aeabi_f2ulz", 59},
    {"__aeabi_dadd", 60}, {"__aeabi_dsub", 61},
    {"__aeabi_dmul", 62}, {"__aeabi_ddiv", 63},
    {"__aeabi_dcmpeq", 65}, {"__aeabi_dcmpge", 66},
    /* (the table has lt, gt, le here: src/dos_api.c) */
    {"__aeabi_dcmplt", 67}, {"__aeabi_dcmpgt", 68},
    {"__aeabi_dcmple", 69}, {"__aeabi_dcmpun", 70},
    {"__aeabi_f2d", 71}, {"__aeabi_d2f", 72},
    {"__aeabi_i2d", 73}, {"__aeabi_ui2d", 74},
    {"__aeabi_d2iz", 75}, {"__aeabi_d2uiz", 76},
    {"__aeabi_l2d", 77}, {"__aeabi_ul2d", 78},
    {"__aeabi_d2lz", 79}, {"__aeabi_d2ulz", 80},
    FRANK_GCC295_FP_SLOTS,
    {"__aeabi_idivmod", 81}, {"__aeabi_idiv", 82},
    {"__aeabi_uidiv", 83}, {"__aeabi_uidivmod", 84},
    {"__aeabi_lmul", 85}, {"__aeabi_uldivmod", 86},
    {"__aeabi_ldivmod", 87}, {"__aeabi_llsr", 88},
    {"__aeabi_llsl", 89}, {"__aeabi_lasr", 90},
    {"vsscanf", 102}, {"memcpy", 103}, {"memset", 104},
    {"memcmp", 105}, {"memmove", 109},
    {"malloc", 111}, {"calloc", 112}, {"realloc", 113}, {"free", 114},
};

#include "optional.h"

#define X(n, f) {n, (void *)(f)}
#define F(f) X(#f, f)
static const struct { const char *name; void *addr; } exports[] = {
    X("fk_yield", frank_yield), X("fk_time_us", frank_time_us),
    X("fk_sleep_ms", frank_sleep_ms), X("fk_sym", frank_sym),
    X("fk_thread_yield", frank_yield), X("fk_thread_self", frank_thread_self),
    X("fk_thread_alive", frank_thread_alive), X("fk_thread_join", frank_thread_join),
    X("fk_thread_exit", frank_thread_exit), X("fk_thread_start", frank_thread_start),
    X("exit", frank_exit),
    X("sleep", frank_sleep), X("usleep", frank_usleep), X("clock", frank_clock),
    X("time", frank_time), X("gettimeofday", frank_gettimeofday),
    X("fk_rtc_get", cmos_rtc_get_date), X("fk_rtc_set", cmos_rtc_set_date),
    X("gmtime", frank_gmtime), X("localtime", frank_gmtime),
    X("gmtime_r", frank_gmtime_r), X("localtime_r", frank_gmtime_r),
    X("mktime", frank_mktime), X("difftime", frank_difftime),
    X("asctime", frank_asctime), X("ctime", frank_ctime),
    X("strftime", frank_strftime),
    X("isatty", frank_isatty), X("getenv", frank_getenv), X("system", frank_system),
    X("abort", frank_abort), X("__fk_assert_fail", frank_assert_fail),
    X("__gccmain", frank_gccmain), X("__main", frank_gccmain),
    FRANK_GCC295_INT_EXPORTS(X),
    FRANK_GCC295_FP_EXPORTS(X),
    FRANK_GCC295_VIA_EXPORTS(X),
    X("__aeabi_memcpy", frank_aeabi_memcpy),
    X("__aeabi_memcpy4", frank_aeabi_memcpy),
    X("__aeabi_memcpy8", frank_aeabi_memcpy),
    X("__aeabi_memset", frank_aeabi_memset),
    X("__aeabi_memmove", frank_aeabi_memmove),
    X("setjmp", murm_frank_setjmp), X("longjmp", murm_frank_longjmp),
    X("__aeabi_memmove4", frank_aeabi_memmove),
    X("__aeabi_memmove8", frank_aeabi_memmove),
    X("__aeabi_memset4", frank_aeabi_memset),
    X("__aeabi_memset8", frank_aeabi_memset),
    X("__aeabi_memclr", frank_aeabi_memclr),
    X("__aeabi_memclr4", frank_aeabi_memclr),
    X("__aeabi_memclr8", frank_aeabi_memclr),
    X("strspn", fk_strspn), X("strcspn", fk_strcspn),
    X("strpbrk", fk_strpbrk), X("strtok", fk_strtok),
    X("strtok_r", fk_strtok_r), X("strsep", fk_strsep),
    X("strlcpy", fk_strlcpy), X("strlcat", fk_strlcat),
    X("memrchr", fk_memrchr),
    F(strlen), F(strcpy), F(strncpy), F(strcat), F(strncat), F(strcmp),
    F(strncmp), F(strchr), F(strrchr), F(strstr), F(memchr),
    F(atoi), F(atol), F(abs), F(labs),
    F(llabs), F(div), F(ldiv), F(lldiv),
    F(qsort), F(bsearch),
    F(rand), F(srand), F(rand_r),
    F(strcoll), F(strxfrm),
    X("isalnum", fk_c_alnum), X("isalpha", fk_c_alpha),
    X("iscntrl", fk_c_cntrl), X("isdigit", fk_c_digit),
    X("isgraph", fk_c_graph), X("islower", fk_c_lower),
    X("isprint", fk_c_print), X("ispunct", fk_c_punct),
    X("isspace", fk_c_space), X("isupper", fk_c_upper),
    X("isxdigit", fk_c_xdigit), X("tolower", fk_c_tolower),
    F(sscanf),
    /* Already linked in the RP2350 HSTX build. Preserve the SDK's
     * --wrap selection by taking the normal C function address. */
    F(strcasecmp), F(strncasecmp), F(strnlen), F(toupper),
    X("strerror", frank_strerror),
#define FK_MATH_EXPORT(n, ...) X(#n, fk_math_##n),
    FRANK_MATH_LIST(FK_MATH_EXPORT, FK_MATH_EXPORT, FK_MATH_EXPORT)
#undef FK_MATH_EXPORT
#undef FRANK_MATH_LIST
};
#undef F
#undef X
#endif

static uintptr_t frank_lookup_supported(const char *name)
{
#if defined(PICO_RP2350) && PICO_RP2350
    if (name) {
        uintptr_t addr = frank_stdio_lookup(name);
        if (addr) return addr;
        addr = frank_input_lookup(name);
        if (addr) return addr;
        addr = frank_text_lookup(name);
        if (addr) return addr;
        addr = frank_gfx_lookup(name);
        if (addr) return addr;
        addr = frank_pcm_lookup(name);
        if (addr) return addr;
        for (size_t i = 0; i < sizeof exports / sizeof exports[0]; ++i)
            if (!strcmp(name, exports[i].name))
                return (uintptr_t)exports[i].addr;
        for (size_t i = 0; i < sizeof dos_exports / sizeof dos_exports[0]; ++i)
            if (!strcmp(name, dos_exports[i].name))
                return (uintptr_t)dos_api_table_ptrs[dos_exports[i].slot];
    }
#else
    (void)name;
#endif
    return 0;
}

#if defined(PICO_RP2350) && PICO_RP2350
/* Do not expose the FRANK process-unwind ABI to the native CRT. Other named
 * imports retain their original signatures and are not native libc aliases. */
static void *frank_native_sym(const char *name)
{
    if (!name || !strcmp(name,"exit") || !strcmp(name,"abort") ||
        !strcmp(name,"__fk_assert_fail") || !strcmp(name,"fk_thread_exit")) return NULL;
    if (!strcmp(name,"fk_sym")) return (void *)frank_native_sym;
    return (void *)frank_lookup_supported(name);
}
int frank_native_bind(dos_frank_api *api)
{
    *api=(dos_frank_api){0};
#define BIND(r,n,a) api->n=(r (*)a)frank_lookup_supported(#n); if (!api->n) return 0;
    DOS_FRANK_API_FIELDS(BIND)
#undef BIND
    api->fk_sym=frank_native_sym;
    api->size=sizeof(*api);api->version=1;
    return 1;
}
#endif

/* Real implementations always win. Optional imports are accepted only by
 * the ELF resolver, not advertised by fk_sym as working capabilities. */
uintptr_t frank_elf_lookup(const char *name)
{
    uintptr_t addr = frank_lookup_supported(name);
#if defined(PICO_RP2350) && PICO_RP2350
    if (!addr) addr = frank_optional_lookup(name);
#endif
    return addr;
}
