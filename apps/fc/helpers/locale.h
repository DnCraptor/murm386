/* Murm386 FRANK applications only support the C locale. */
#pragma once
#define LC_ALL 0
#define LC_COLLATE 1
#define LC_CTYPE 2
#define LC_MONETARY 3
#define LC_NUMERIC 4
#define LC_TIME 5
#define setlocale(cat, name) ((char *)"C")
struct lconv { char *decimal_point; };
static inline struct lconv *localeconv(void) {
    static struct lconv loc = { "." };
    return &loc;
}
