/* Frank application ABI, backed by the native FreeDOS runtime.
 * API names and signatures follow frank-dev, Copyright (c) 2026
 * Mikhail Matveev <xtreme@rh1.tech> (https://github.com/rh1tech/frank-dev).
 * This first stage intentionally implements only the console/heap/time ABI.
 */
#include "exports.h"
#include <pico.h>

#if defined(PICO_RP2350) && PICO_RP2350
#include <pico/time.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned long dos_api_table_ptrs[];
extern void write_char_stdout(int c);
extern void *dos_api_memcpy(void *dst, const void *src, size_t size);
extern void *nf_memset(void *dst, int c, size_t size);
extern void *arm_native_app_malloc(size_t size);
extern void arm_native_app_free(void *ptr);
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

/* Use the child's DOS standard output (including redirection), not USB
 * debug stdio. This basic implementation emits bytes in DOS text mode. */
static int frank_putchar(int c)
{
    if ((unsigned char)c == '\n')
        write_char_stdout('\r');
    write_char_stdout((unsigned char)c);
    return (unsigned char)c;
}

static int frank_puts(const char *s)
{
    while (*s)
        frank_putchar((unsigned char)*s++);
    frank_putchar('\n');
    return 0;
}

static int frank_vprintf(const char *fmt, va_list ap)
{
    char local[256];
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(local, sizeof local, fmt, copy);
    va_end(copy);
    if (n < 0)
        return n;
    char *buf = local;
    if ((size_t)n >= sizeof local) {
        buf = arm_native_app_malloc((size_t)n + 1u);
        if (!buf)
            return -1;
        va_copy(copy, ap);
        int result = vsnprintf(buf, (size_t)n + 1u, fmt, copy);
        va_end(copy);
        if (result != n) {
            arm_native_app_free(buf);
            return -1;
        }
    }
    for (int i = 0; i < n; ++i)
        frank_putchar((unsigned char)buf[i]);
    if (buf != local)
        arm_native_app_free(buf);
    return n;
}

static int frank_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = frank_vprintf(fmt, ap);
    va_end(ap);
    return n;
}

static void frank_yield(void) { (void)arm_elf_yield(); }
static unsigned long long frank_time_us(void) { return time_us_64(); }
static void frank_sleep_ms(unsigned ms)
{
    const uint64_t start = time_us_64();
    const uint64_t duration = (uint64_t)ms * 1000u;
    while (time_us_64() - start < duration && !terminate_requested())
        frank_yield();
}
static int frank_break_requested(void) { return terminate_requested(); }
static void *frank_sym(const char *name) { return (void *)frank_elf_lookup(name); }

/* ARM EABI memory helpers differ from the C library signatures. */
static void frank_aeabi_memcpy(void *d, const void *s, size_t n)
{ (void)dos_api_memcpy(d, s, n); }
static void frank_aeabi_memset(void *d, size_t n, int c)
{ (void)nf_memset(d, c, n); }

/* Keep existing compiler-runtime entry points and their exact calling
 * convention (particularly the multi-register divmod helpers). */
static const struct { const char *name; unsigned slot; } dos_exports[] = {
    {"vsnprintf", 10}, {"exit", 11},
    {"trunc", 30}, {"floor", 31}, {"pow", 32}, {"sqrt", 33},
    {"sin", 34}, {"cos", 35}, {"tan", 36}, {"atan", 37},
    {"log", 38}, {"exp", 39}, {"powf", 40},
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
    {"__aeabi_dcmpgt", 67}, {"__aeabi_dcmple", 68},
    {"__aeabi_dcmplt", 69}, {"__aeabi_dcmpun", 70},
    {"__aeabi_f2d", 71}, {"__aeabi_d2f", 72},
    {"__aeabi_i2d", 73}, {"__aeabi_ui2d", 74},
    {"__aeabi_d2iz", 75}, {"__aeabi_d2uiz", 76},
    {"__aeabi_l2d", 77}, {"__aeabi_ul2d", 78},
    {"__aeabi_d2lz", 79}, {"__aeabi_d2ulz", 80},
    {"__aeabi_idivmod", 81}, {"__aeabi_idiv", 82},
    {"__aeabi_uidiv", 83}, {"__aeabi_uidivmod", 84},
    {"__aeabi_lmul", 85}, {"__aeabi_uldivmod", 86},
    {"__aeabi_ldivmod", 87}, {"__aeabi_llsr", 88},
    {"__aeabi_llsl", 89}, {"__aeabi_lasr", 90},
    {"vsscanf", 102}, {"memcpy", 103}, {"memset", 104},
    {"memcmp", 105}, {"memmove", 109},
    {"malloc", 111}, {"calloc", 112}, {"realloc", 113}, {"free", 114},
};

#define X(n, f) {n, (void *)(f)}
#define F(f) X(#f, f)
static const struct { const char *name; void *addr; } exports[] = {
    X("printf", frank_printf), X("vprintf", frank_vprintf),
    X("putchar", frank_putchar), X("puts", frank_puts),
    X("fk_yield", frank_yield), X("fk_time_us", frank_time_us),
    X("fk_sleep_ms", frank_sleep_ms), X("fk_sym", frank_sym),
    X("fk_break_requested", frank_break_requested),
    X("__aeabi_memcpy", frank_aeabi_memcpy),
    X("__aeabi_memcpy4", frank_aeabi_memcpy),
    X("__aeabi_memcpy8", frank_aeabi_memcpy),
    X("__aeabi_memset", frank_aeabi_memset),
    F(strlen), F(strcpy), F(strncpy), F(strcat), F(strncat), F(strcmp),
    F(strncmp), F(strchr), F(strrchr), F(strstr), F(memchr),
    F(atoi), F(atol), F(strtol), F(strtoul), F(abs), F(labs),
    F(snprintf), F(sscanf),
};
#undef F
#undef X
#endif

uintptr_t frank_elf_lookup(const char *name)
{
#if defined(PICO_RP2350) && PICO_RP2350
    if (name) {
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
