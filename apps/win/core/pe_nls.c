/*
 * pe_nls.c - a Win32 program's text: code pages, locales, Unicode strings.
 *
 * WINN's ANSI is Windows-1251, its OEM code page 866 (truetype.c,
 * gdi_text.c): what a program asks of code pages is answered so, and its
 * Unicode strings (a Win32 program's resources are Unicode) become the
 * characters WINN draws. A letter 1251 has not, but its base has (an e
 * with an accent), becomes that one. The language and the formats are
 * WIN.INI's [intl], as Win32s' own are Windows 3.1's.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stdlib.h>
#include <string.h>
#if defined(__arm__) || defined(__thumb__) || defined(WINN_NE_HOST)
#include "wincore.h"
#include "pe_w32.h"

#define ARG(i) pe_arg(a, (i))

/* ---------------------------------------------------------------- characters */

/* C0h..FFh of Latin 1 without their accents */
static const char latin_base[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo:ouuuuyty";

char pe_narrow(uint16_t u)
{
    if (u < 0x80)
        return (char)u;
    int c = win_unicode_ansi(u);
    if (c >= 0)
        return (char)c;
    if (u >= 0xc0 && u <= 0xff)
        return latin_base[u - 0xc0];
    switch (u) {
    case 0x2010: case 0x2011: case 0x2012: case 0x2015: case 0x2212: return '-';
    case 0x2002: case 0x2003: case 0x2009: return ' ';
    case 0x2032: case 0xb4: return '\'';
    case 0x2033: return '"';
    case 0xa1: return '!';
    case 0xbf: return '?';
    }
    return u >= 0xff01 && u <= 0xff5e ? (char)(u - 0xfee0) : '?';
}

static int is_upper(uint16_t u)
{
    return (u >= 'A' && u <= 'Z') || (u >= 0xc0 && u <= 0xde && u != 0xd7) ||
           (u >= 0x391 && u <= 0x3a9) || (u >= 0x400 && u <= 0x42f) || u == 0x490 ||
           (u >= 0x100 && u < 0x138 && !(u & 1));
}

static int is_lower(uint16_t u)
{
    return (u >= 'a' && u <= 'z') || (u >= 0xdf && u <= 0xff && u != 0xf7) ||
           (u >= 0x3b1 && u <= 0x3c9) || (u >= 0x430 && u <= 0x45f) || u == 0x491 ||
           (u >= 0x100 && u < 0x138 && (u & 1));
}

static uint16_t lower(uint16_t u)
{
    if (!is_upper(u))
        return u;
    if (u >= 0x400 && u < 0x410)
        return (uint16_t)(u + 0x50);
    if (u == 0x490 || (u >= 0x100 && u < 0x138))
        return (uint16_t)(u + 1);
    return (uint16_t)(u + 0x20);
}

static uint16_t upper(uint16_t u)
{
    if (!is_lower(u) || u == 0xdf || u == 0xff || u == 0x3c2)
        return u;
    if (u >= 0x450 && u <= 0x45f)
        return (uint16_t)(u - 0x50);
    if (u == 0x491 || (u >= 0x100 && u < 0x138))
        return (uint16_t)(u - 1);
    return (uint16_t)(u - 0x20);
}

/* GetStringType's CT_CTYPE1: C1_UPPER 1, LOWER 2, DIGIT 4, SPACE 8, PUNCT
 * 10h, CNTRL 20h, BLANK 40h, XDIGIT 80h, ALPHA 100h */
static unsigned ctype1(uint16_t u)
{
    unsigned t = 0;
    if (is_upper(u)) t |= 0x101;
    if (is_lower(u)) t |= 0x102;
    if (u >= '0' && u <= '9') t |= 0x84;
    if (u == ' ' || (u >= 9 && u <= 13) || u == 0xa0) t |= 0x08;
    if (u == ' ' || u == 9 || u == 0xa0) t |= 0x40;
    if (u < 32 || (u >= 0x7f && u < 0xa0)) t |= 0x20;
    if ((u >= 'A' && u <= 'F') || (u >= 'a' && u <= 'f')) t |= 0x80;
    if ((u > 32 && u < 127 && !(t & 0x104)) || (u > 0xa0 && u < 0xc0) || u == 0xd7 || u == 0xf7 ||
        (u >= 0x2010 && u < 0x2100) || u == 0x2116 || u == 0x2122)
        t |= 0x10;
    return t;
}

/* CT_CTYPE2 (the direction), CT_CTYPE3 (text processing) */
static unsigned ctype_of(uint32_t type, uint16_t u)
{
    unsigned t = ctype1(u);
    if (type == 1)
        return t;
    if (type == 2)
        return (t & 0x100) ? 1 : (t & 4) ? 3 : u == ',' || u == '.' || u == ':' ? 7 :
               u == '+' || u == '-' || u == '/' ? 4 : u == '#' || u == '$' || u == '%' ? 5 :
               u == 9 ? 9 : u == 10 || u == 13 ? 8 : (t & 0x40) ? 10 : (t & 0x20) ? 0 : 11;
    return (t & 0x100) ? 0x8000u : (t & 0x50) ? 8u : 0;
}

/* ---------------------------------------------------------------- strings */

/* the program's Unicode string's length (up to its NUL) */
static int wide_len(pe_args *a, uint32_t addr, uint32_t *n)
{
    const uint8_t *c;
    for (*n = 0; (c = (const uint8_t *)pe_buf(a, addr + 2u * *n, 2)) != NULL; ++*n)
        if (!pe_rd16(c))
            return 1;
    return 0;
}

char *pe_narrow_str(pe_args *a, uint32_t addr, int32_t n, uint32_t *len)
{
    uint32_t k = (uint32_t)n;
    if (!addr || (n < 0 && !wide_len(a, addr, &k)))
        return NULL;
    const uint8_t *w = k ? (const uint8_t *)pe_buf(a, addr, 2u * k) : NULL;
    if (k && !w)
        return NULL;
    char *s = (char *)win_alloc(k + 1u);
    if (!s)
        return NULL;
    for (uint32_t i = 0; i < k; i++)
        s[i] = pe_narrow(pe_rd16(w + 2 * i));
    if (len)
        *len = k;
    return s;
}

int pe_widen(pe_args *a, uint32_t addr, const char *s, uint32_t n)
{
    uint8_t *d = n ? (uint8_t *)pe_buf(a, addr, 2u * n) : NULL;
    for (uint32_t i = 0; d && i < n; i++)
        pe_wr16(d + 2 * i, win_ansi_unicode((uint8_t)s[i]));
    return d != NULL;
}

/* characters of a string of the program's, ANSI or Unicode: how many (len
 * of them, below 0 up to the NUL and with it), where */
typedef struct { const uint8_t *p; uint32_t n; int wide; } text;

static int text_in(pe_args *a, text *t, uint32_t addr, int32_t len, int wide)
{
    t->wide = wide;
    t->n = (uint32_t)len;
    if (len < 0) {
        if (wide) {
            if (!wide_len(a, addr, &t->n))
                return 0;
        } else {
            const char *s = pe_str(a, addr);
            if (!s)
                return 0;
            t->n = (uint32_t)strlen(s);
        }
        t->n++;
    }
    t->p = t->n ? (const uint8_t *)pe_buf(a, addr, wide ? 2u * t->n : t->n) : (const uint8_t *)"";
    return t->p != NULL;
}

static uint16_t text_at(const text *t, uint32_t i)
{
    return t->wide ? pe_rd16(t->p + 2 * i) : win_ansi_unicode(t->p[i]);
}

/* CompareString: 1, 2, 3 (less, equal, greater); letters by their order,
 * the case only when they are the same but for it (small letters first) */
static uint32_t compare(const text *s, const text *t, uint32_t flags)
{
    int tie = 0;
    for (uint32_t i = 0; i < s->n && i < t->n; i++) {
        uint16_t c1 = text_at(s, i), c2 = text_at(t, i), l1 = lower(c1), l2 = lower(c2);
        if (l1 == l2) {
            if (!tie && c1 != c2)
                tie = is_lower(c1) ? -1 : 1;
            continue;
        }
        /* the punctuation, the digits, the letters */
        unsigned t1 = ctype1(l1), t2 = ctype1(l2);
        int r1 = (t1 & 0x100) ? 2 : (t1 & 4) ? 1 : 0, r2 = (t2 & 0x100) ? 2 : (t2 & 4) ? 1 : 0;
        /* io after ie */
        unsigned o1 = l1 == 0x451 ? 0x435u * 2 + 1 : l1 * 2u;
        unsigned o2 = l2 == 0x451 ? 0x435u * 2 + 1 : l2 * 2u;
        return (r1 != r2 ? r1 < r2 : o1 < o2) ? 1 : 3;
    }
    if (s->n != t->n)
        return s->n < t->n ? 1 : 3;
    return (flags & 1u) || !tie ? 2 : tie < 0 ? 1 : 3;      /* NORM_IGNORECASE */
}

/* the lengths a CompareString is given leave their NULs out */
static uint32_t compare_strings(pe_args *a, int wide)
{
    text s, t;
    if (!ARG(2) || !ARG(4) || !text_in(a, &s, ARG(2), (int32_t)ARG(3), wide) ||
        !text_in(a, &t, ARG(4), (int32_t)ARG(5), wide)) {
        a->ctx->last_error = ERROR_INVALID_PARAMETER;
        return 0;
    }
    if ((int32_t)ARG(3) < 0) s.n--;
    if ((int32_t)ARG(5) < 0) t.n--;
    return compare(&s, &t, ARG(1));
}

/* LCMapString: LCMAP_LOWERCASE 100h, UPPERCASE 200h, SORTKEY 400h (each
 * character its two bytes, small ones: strcmp orders them) */
static uint32_t map_string(pe_args *a, int wide)
{
    uint32_t flags = ARG(1), dst = ARG(4);
    int32_t size = (int32_t)ARG(5);
    text s;
    if (!ARG(2) || !text_in(a, &s, ARG(2), (int32_t)ARG(3), wide))
        return 0;
    int key = (flags & 0x400u) != 0;
    uint32_t need = key ? 2u * s.n + 1u : s.n;
    if (!size)
        return need;
    if (size < 0 || (uint32_t)size < need) {
        a->ctx->last_error = ERROR_INSUFFICIENT_BUFFER;
        return 0;
    }
    uint8_t *d = (uint8_t *)pe_buf(a, dst, wide && !key ? 2u * need : need);
    if (!d)
        return 0;
    if (key) {
        uint32_t n = 0;
        for (uint32_t i = 0; i < s.n; i++) {
            uint16_t c = text_at(&s, i);
            if (!c)
                break;
            c = (flags & 1u) || is_upper(c) ? lower(c) : c;
            d[n++] = (uint8_t)((c >> 7) + 2u);
            d[n++] = (uint8_t)((c & 0x7fu) + 1u);
        }
        memset(d + n, 0, need - n);
        return n + 1u;
    }
    for (uint32_t i = 0; i < s.n; i++) {
        uint16_t c = text_at(&s, i), m = c;
        if (flags & 0x100u)
            m = lower(c);
        else if (flags & 0x200u)
            m = upper(c);
        if (wide)
            pe_wr16(d + 2 * i, m);
        else
            d[i] = m == c ? s.p[i] : (uint8_t)pe_narrow(m);
    }
    return s.n;
}

static uint32_t string_type(pe_args *a, uint32_t type, uint32_t src, int32_t len, uint32_t out,
                            int wide)
{
    text s;
    if (type < 1 || type > 4 || type == 3 || !src || !text_in(a, &s, src, len, wide)) {
        a->ctx->last_error = ERROR_INVALID_PARAMETER;
        return 0;
    }
    uint8_t *o = (uint8_t *)pe_buf(a, out, 2u * s.n);
    for (uint32_t i = 0; o && i < s.n; i++)
        pe_wr16(o + 2 * i, (uint16_t)ctype_of(type, text_at(&s, i)));
    return o != NULL;
}

/* ---------------------------------------------------------------- code pages */

static const uint16_t pages[] = { 1251, 866, 437, 1252, 20127, 65001 };

/* a code page's own number: CP_ACP, CP_OEMCP, CP_MACCP, CP_THREAD_ACP */
static uint32_t page_of(uint32_t cp)
{
    return cp == 0 || cp == 2 || cp == 3 ? 1251 : cp == 1 ? 866 : cp;
}

static int page_known(uint32_t cp)
{
    for (unsigned i = 0; i < sizeof(pages) / sizeof(pages[0]); i++)
        if (pages[i] == cp)
            return 1;
    return 0;
}

static uint16_t page_unicode(uint32_t cp, uint8_t c)
{
    return cp == 1252 ? c : win_ansi_unicode(cp == 866 || cp == 437 ? win_oem_to_ansi(c) : c);
}

/* -1: the code page has it not */
static int page_char(uint32_t cp, uint16_t u)
{
    if (u < 0x80)
        return u;
    if (cp == 1252)
        return u < 0x100 ? u : -1;
    int c = win_unicode_ansi(u);
    return c < 0 || (cp != 866 && cp != 437) ? c : win_ansi_to_oem((uint8_t)c);
}

/* a character of UTF-8 text (n bytes left): how many bytes it takes */
static uint32_t utf8_at(const uint8_t *s, uint32_t n, uint32_t *c)
{
    uint32_t k = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] < 0xe0 ? 2 : (s[0] & 0xf0) == 0xe0 ? 3 :
                 s[0] >= 0xf0 && s[0] < 0xf5 ? 4 : 0;
    *c = 0xfffd;
    if (!k || k > n)
        return 1;
    uint32_t v = k == 1 ? s[0] : s[0] & (0xffu >> (k + 1));
    for (uint32_t i = 1; i < k; i++) {
        if ((s[i] & 0xc0) != 0x80)
            return 1;
        v = v << 6 | (s[i] & 0x3fu);
    }
    *c = v;
    return k;
}

static uint32_t to_wide(pe_args *a)
{
    uint32_t cp = page_of(ARG(0)), src = ARG(2);
    int32_t size = (int32_t)ARG(5);
    text s;
    if (!src || !text_in(a, &s, src, (int32_t)ARG(3), 0)) {
        a->ctx->last_error = ERROR_INVALID_PARAMETER;
        return 0;
    }
    uint32_t n = s.n;
    if (cp == 65001) {
        n = 0;
        for (uint32_t i = 0, c; i < s.n; n += c > 0xffff ? 2 : 1)
            i += utf8_at(s.p + i, s.n - i, &c);
    }
    if (!size)
        return n;
    if (size < 0 || (uint32_t)size < n) {
        a->ctx->last_error = ERROR_INSUFFICIENT_BUFFER;
        return 0;
    }
    uint8_t *d = n ? (uint8_t *)pe_buf(a, ARG(4), 2u * n) : NULL;
    if (!d)
        return 0;
    if (cp != 65001) {
        for (uint32_t i = 0; i < n; i++)
            pe_wr16(d + 2 * i, page_unicode(cp, s.p[i]));
        return n;
    }
    for (uint32_t i = 0, c; i < s.n;) {
        i += utf8_at(s.p + i, s.n - i, &c);
        if (c > 0xffff) {
            pe_wr16(d, (uint16_t)(0xd800u + ((c - 0x10000u) >> 10)));
            d += 2;
            c = 0xdc00u + ((c - 0x10000u) & 0x3ffu);
        }
        pe_wr16(d, (uint16_t)c);
        d += 2;
    }
    return n;
}

static uint32_t from_wide(pe_args *a)
{
    uint32_t cp = page_of(ARG(0)), src = ARG(2);
    int32_t size = (int32_t)ARG(5);
    text s;
    if (!src || !text_in(a, &s, src, (int32_t)ARG(3), 1)) {
        a->ctx->last_error = ERROR_INVALID_PARAMETER;
        return 0;
    }
    uint32_t n = s.n;
    if (cp == 65001) {
        n = 0;
        for (uint32_t i = 0; i < s.n; i++) {
            uint16_t c = text_at(&s, i);
            n += c < 0x80 ? 1 : c < 0x800 ? 2 : (c & 0xf800) == 0xd800 ? 2 : 3;
        }
    }
    if (!size)
        return n;
    if (size < 0 || (uint32_t)size < n) {
        a->ctx->last_error = ERROR_INSUFFICIENT_BUFFER;
        return 0;
    }
    uint8_t *d = n ? (uint8_t *)pe_buf(a, ARG(4), n) : NULL;
    if (!d)
        return 0;
    if (cp == 65001) {
        for (uint32_t i = 0; i < s.n; i++) {
            uint32_t c = text_at(&s, i);
            if ((c & 0xfc00) == 0xd800 && i + 1 < s.n) {
                c = 0x10000u + ((c & 0x3ffu) << 10) + (text_at(&s, ++i) & 0x3ffu);
                *d++ = (uint8_t)(0xf0 | c >> 18);
                *d++ = (uint8_t)(0x80 | ((c >> 12) & 0x3f));
                *d++ = (uint8_t)(0x80 | ((c >> 6) & 0x3f));
                *d++ = (uint8_t)(0x80 | (c & 0x3f));
            } else if (c < 0x80) {
                *d++ = (uint8_t)c;
            } else if (c < 0x800 || (c & 0xf800) == 0xd800) {
                if (c >= 0x800)
                    c = '?';                /* half a pair: two bytes, as counted */
                *d++ = (uint8_t)(0xc0 | c >> 6);
                *d++ = (uint8_t)(0x80 | (c & 0x3f));
            } else {
                *d++ = (uint8_t)(0xe0 | c >> 12);
                *d++ = (uint8_t)(0x80 | ((c >> 6) & 0x3f));
                *d++ = (uint8_t)(0x80 | (c & 0x3f));
            }
        }
        return n;
    }
    const uint8_t *def = ARG(6) ? (const uint8_t *)pe_buf(a, ARG(6), 1) : NULL;
    uint32_t missed = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t u = text_at(&s, i);
        int c = page_char(cp, u);
        if (c < 0) {
            char near = pe_narrow(u);       /* a similar one; else the default */
            missed |= near == '?';
            c = near != '?' || !def ? (uint8_t)near : *def;
        }
        d[i] = (uint8_t)c;
    }
    uint8_t *used = ARG(7) ? (uint8_t *)pe_buf(a, ARG(7), 4) : NULL;
    if (used)
        pe_wr32(used, missed);
    return n;
}

/* ---------------------------------------------------------------- the locale */

/* WIN.INI's sLanguage, the language's identifier, name, country, its code
 * and telephone prefix */
static const struct { char abbrev[4]; uint16_t id; const char *language, *country; uint8_t code[2]; }
langs[] = {
    { "enu", 0x0409, "English", "United States", "US" },
    { "eng", 0x0809, "English", "United Kingdom", "GB" },
    { "rus", 0x0419, "Russian", "Russia", "RU" }, { "ukr", 0x0422, "Ukrainian", "Ukraine", "UA" },
    { "bel", 0x0423, "Belarusian", "Belarus", "BY" }, { "bgr", 0x0402, "Bulgarian", "Bulgaria", "BG" },
    { "deu", 0x0407, "German", "Germany", "DE" }, { "fra", 0x040c, "French", "France", "FR" },
    { "ita", 0x0410, "Italian", "Italy", "IT" }, { "esp", 0x040a, "Spanish", "Spain", "ES" },
    { "esn", 0x0c0a, "Spanish", "Spain", "ES" }, { "nld", 0x0413, "Dutch", "Netherlands", "NL" },
    { "ptb", 0x0416, "Portuguese", "Brazil", "BR" }, { "ptg", 0x0816, "Portuguese", "Portugal", "PT" },
    { "plk", 0x0415, "Polish", "Poland", "PL" }, { "csy", 0x0405, "Czech", "Czech Republic", "CZ" },
    { "hun", 0x040e, "Hungarian", "Hungary", "HU" }, { "sve", 0x041d, "Swedish", "Sweden", "SE" },
    { "dan", 0x0406, "Danish", "Denmark", "DK" }, { "nor", 0x0414, "Norwegian", "Norway", "NO" },
    { "fin", 0x040b, "Finnish", "Finland", "FI" }, { "trk", 0x041f, "Turkish", "Turkey", "TR" },
};
#define LANGS (sizeof(langs) / sizeof(langs[0]))

static unsigned lang_now(void)
{
    char s[8];
    GetProfileString("intl", "sLanguage", "enu", s, sizeof(s));
    for (unsigned i = 0; i < LANGS; i++)
        if (!lstrcmpi(s, langs[i].abbrev))
            return i;
    return 0;
}

uint16_t pe_langid(void) { return langs[lang_now()].id; }

static const char *const months[] = { "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December" };
static const char *const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday",
    "Friday", "Saturday" };

/* the values of WIN.INI's [intl] */
static const struct { uint8_t type; const char *key, *def; } intl[] = {
    { 0x05, "iCountry", "1" }, { 0x06, "sCountry", "United States" }, { 0x0c, "sList", "," },
    { 0x0d, "iMeasure", "1" }, { 0x0e, "sDecimal", "." }, { 0x0f, "sThousand", "," },
    { 0x11, "iDigits", "2" }, { 0x12, "iLZero", "1" }, { 0x14, "sCurrency", "$" },
    { 0x16, "sDecimal", "." }, { 0x17, "sThousand", "," },
    { 0x19, "iCurrDigits", "2" }, { 0x1a, "iCurrDigits", "2" }, { 0x1b, "iCurrency", "0" },
    { 0x1c, "iNegCurr", "0" }, { 0x1d, "sDate", "/" }, { 0x1e, "sTime", ":" },
    { 0x1f, "sShortDate", "M/d/yy" }, { 0x20, "sLongDate", "dddd, MMMM dd, yyyy" },
    { 0x21, "iDate", "0" }, { 0x23, "iTime", "0" }, { 0x25, "iTLZero", "0" },
    { 0x28, "s1159", "AM" }, { 0x29, "s2359", "PM" },
};

int pe_locale_info(uint32_t type, char *out, size_t cap)
{
    type &= 0xffffu;
    if (type >= 0x2a && type <= 0x37) {     /* the days, Monday first */
        const char *d = days[((type - 0x2a) % 7 + 1) % 7];
        pe_fmt(out, cap, type < 0x31 ? "%s" : "%.3s", d);
        return 1;
    }
    if (type >= 0x38 && type <= 0x4f) {
        pe_fmt(out, cap, type < 0x44 ? "%s" : "%.3s", months[(type - 0x38) % 12]);
        return 1;
    }
    for (unsigned i = 0; i < sizeof(intl) / sizeof(intl[0]); i++)
        if (intl[i].type == type) {
            GetProfileString("intl", intl[i].key, intl[i].def, out, (int)cap);
            return 1;
        }
    unsigned l = lang_now();
    const char *s = NULL;
    switch (type) {
    case 0x01: case 0x09: pe_fmt(out, cap, "%04x", langs[l].id); return 1;
    case 0x02: pe_fmt(out, cap, "%s (%s)", langs[l].language, langs[l].country); return 1;
    case 0x03:                              /* LOCALE_SABBREVLANGNAME */
        pe_fmt(out, cap, "%c%c%c", langs[l].abbrev[0] & 0xdf, langs[l].abbrev[1] & 0xdf,
               langs[l].abbrev[2] & 0xdf);
        return 1;
    case 0x04: case 0x1001: s = langs[l].language; break;
    case 0x07: s = l ? langs[l].country : "USA"; break;
    case 0x08: case 0x1002: s = langs[l].country; break;
    case 0x0a: GetProfileString("intl", "iCountry", "1", out, (int)cap); return 1;
    case 0x0b: s = "866"; break;
    case 0x1004: s = "1251"; break;
    case 0x10: case 0x18: s = "3;0"; break;
    case 0x13: s = "0123456789"; break;
    case 0x15: s = l ? "" : "USD"; break;
    case 0x22: case 0x24: s = "0"; break;
    case 0x26: case 0x27: s = "0"; break;
    case 0x50: s = ""; break;               /* the signs */
    case 0x51: s = "-"; break;
    case 0x59: case 0x5a:                   /* ISO 639, 3166 */
        pe_fmt(out, cap, "%c%c", type == 0x5a ? langs[l].code[0] : langs[l].abbrev[0],
               type == 0x5a ? langs[l].code[1] : langs[l].abbrev[1]);
        return 1;
    case 0x1003: {                          /* LOCALE_STIMEFORMAT */
        char sep[4], h24[4], zero[4];
        GetProfileString("intl", "sTime", ":", sep, sizeof(sep));
        GetProfileString("intl", "iTime", "0", h24, sizeof(h24));
        GetProfileString("intl", "iTLZero", "0", zero, sizeof(zero));
        const char *h = h24[0] == '1' ? (zero[0] == '1' ? "HH" : "H") : zero[0] == '1' ? "hh" : "h";
        pe_fmt(out, cap, "%s%smm%sss%s", h, sep, sep, h24[0] == '1' ? "" : " tt");
        return 1;
    }
    case 0x1009: case 0x100a: s = "1"; break;   /* the Gregorian calendar */
    case 0x100b: s = "0"; break;
    }
    if (!s)
        return 0;
    pe_fmt(out, cap, "%s", s);
    return 1;
}

/* GetDateFormat's and GetTimeFormat's pictures */
void pe_format_time(const SYSTEMTIME_N *t, const char *pic, char *out, size_t cap)
{
    size_t n = 0;
    while (*pic && n + 16 < cap) {
        char c = *pic;
        int run = 1;
        while (pic[run] == c)
            run++;
        if (c == '\'') {
            pic++;
            while (*pic && *pic != '\'' && n + 1 < cap)
                out[n++] = *pic++;
            if (*pic)
                pic++;
            continue;
        }
        char v[32] = "";
        switch (c) {
        case 'd':
            if (run >= 4) pe_fmt(v, sizeof(v), "%s", days[t->wDayOfWeek % 7]);
            else if (run == 3) pe_fmt(v, sizeof(v), "%.3s", days[t->wDayOfWeek % 7]);
            else pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", t->wDay);
            break;
        case 'M':
            if (run >= 4) pe_fmt(v, sizeof(v), "%s", months[(t->wMonth + 11) % 12]);
            else if (run == 3) pe_fmt(v, sizeof(v), "%.3s", months[(t->wMonth + 11) % 12]);
            else pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", t->wMonth);
            break;
        case 'y':
            pe_fmt(v, sizeof(v), run >= 3 ? "%u" : run == 2 ? "%02u" : "%u",
                     run >= 3 ? t->wYear : t->wYear % 100u);
            break;
        case 'h': pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", (t->wHour + 11) % 12 + 1); break;
        case 'H': pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", t->wHour); break;
        case 'm': pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", t->wMinute); break;
        case 's': pe_fmt(v, sizeof(v), run == 2 ? "%02u" : "%u", t->wSecond); break;
        case 't': {
            char half[8];
            pe_locale_info(t->wHour < 12 ? 0x28 : 0x29, half, sizeof(half));
            pe_fmt(v, sizeof(v), "%.*s", run == 1 ? 1 : 7, half);
            break;
        }
        default:
            pe_fmt(v, sizeof(v), "%.*s", run < 31 ? run : 31, pic);
            break;
        }
        pic += run;
        for (const char *p = v; *p && n + 1 < cap; p++)
            out[n++] = *p;
    }
    out[n] = 0;
}

/* a result string into the program's buffer of size characters (0: how many
 * it needs): its length with the NUL, 0 too small */
static uint32_t put_text(pe_args *a, uint32_t buf, uint32_t size, const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1u;
    if (!size)
        return n;
    char *d = size >= n ? (char *)pe_buf(a, buf, n) : NULL;
    if (size < n)
        a->ctx->last_error = ERROR_INSUFFICIENT_BUFFER;
    if (!d)
        return 0;
    memcpy(d, s, n);
    return n;
}

/* GetNumberFormatA, GetCurrencyFormatA(lcid, flags, value, format, out,
 * size): a NUMBERFMT is NumDigits, LeadingZero, Grouping, the two
 * separators, NegativeOrder; a CURRENCYFMT PositiveOrder and the symbol
 * after it */
static uint32_t format_number(pe_args *a, int money)
{
    const char *s = pe_str(a, ARG(2));
    uint32_t v[8] = { 2, 1, 3, 0, 0, money ? 0 : 1, 0, 0 };
    char dec[8], sep[8], sym[12], num[8], out[128], digits[96];
    pe_locale_info(money ? 0x19 : 0x11, num, sizeof(num));
    v[0] = (uint32_t)atoi(num);
    pe_locale_info(0x12, num, sizeof(num));
    v[1] = num[0] != '0';
    pe_locale_info(money ? 0x16 : 0x0e, dec, sizeof(dec));
    pe_locale_info(money ? 0x17 : 0x0f, sep, sizeof(sep));
    pe_locale_info(0x14, sym, sizeof(sym));
    if (money) {
        pe_locale_info(0x1b, num, sizeof(num));
        v[6] = (uint32_t)atoi(num);
        pe_locale_info(0x1c, num, sizeof(num));
        v[5] = (uint32_t)atoi(num);
    }
    if (ARG(3)) {
        const uint8_t *f = (const uint8_t *)pe_buf(a, ARG(3), money ? 32 : 24);
        if (!f)
            return 0;
        for (unsigned i = 0; i < (money ? 8u : 6u); i++)
            v[i] = pe_rd32(f + 4 * i);
        const char *d = pe_str(a, v[3]), *t = pe_str(a, v[4]), *y = money ? pe_str(a, v[7]) : NULL;
        pe_fmt(dec, sizeof(dec), "%s", d ? d : ".");
        pe_fmt(sep, sizeof(sep), "%s", t ? t : "");
        if (y)
            pe_fmt(sym, sizeof(sym), "%s", y);
    }
    if (!s || a->bad)
        return 0;
    int neg = *s == '-', whole = 0, frac = 0, up = 0;
    s += neg;
    while (*s == '0' && s[1] >= '0' && s[1] <= '9')
        s++;
    while (s[whole] >= '0' && s[whole] <= '9')
        whole++;
    const char *f = s[whole] == '.' ? s + whole + 1 : "";
    while (f[frac] >= '0' && f[frac] <= '9')
        frac++;
    if ((s[whole] && s[whole] != '.') || f[frac] || whole > 60) {
        a->ctx->last_error = ERROR_INVALID_PARAMETER;
        return 0;
    }
    int keep = v[0] > 9 ? 9 : (int)v[0], n = 0;
    digits[n++] = '0';                      /* a carry's place */
    for (int i = 0; i < whole; i++)
        digits[n++] = s[i];
    for (int i = 0; i < keep; i++)
        digits[n++] = i < frac ? f[i] : '0';
    up = keep < frac && f[keep] >= '5';
    for (int i = n - 1; up && i >= 0; i--) {
        up = digits[i] == '9';
        digits[i] = up ? '0' : (char)(digits[i] + 1);
    }
    int first = digits[0] == '0', ip = n - keep;       /* the whole part: first..ip */
    if (ip - first == 1 && digits[first] == '0' && !v[1] && keep)
        first++;
    char text[96];
    size_t k = 0;
    unsigned group = v[2] == 32 ? 3 : v[2] > 9 ? 3 : v[2];
    for (int i = first; i < ip; i++) {
        text[k++] = digits[i];
        if (group && i + 1 < ip && (unsigned)(ip - i - 1) % group == 0)
            for (const char *q = sep; *q && k < 80; q++)
                text[k++] = *q;
    }
    if (keep)
        for (const char *q = dec; *q && k < 82; q++)
            text[k++] = *q;
    for (int i = ip; i < n; i++)
        text[k++] = digits[i];
    text[k] = 0;
    /* the orders' pictures: $ the symbol, 1 the number */
    static const char *const neg_num[] = { "(1)", "-1", "- 1", "1-", "1 -" };
    static const char *const pos_cur[] = { "$1", "1$", "$ 1", "1 $" };
    static const char *const neg_cur[] = { "($1)", "-$1", "$-1", "$1-", "(1$)", "-1$", "1-$", "1$-",
        "-1 $", "-$ 1", "1 $-", "$ 1-", "$ -1", "1- $", "($ 1)", "(1 $)" };
    const char *pic = !money ? (neg ? neg_num[v[5] < 5 ? v[5] : 1] : "1") :
                      neg ? neg_cur[v[5] & 15] : pos_cur[v[6] & 3];
    size_t m = 0;
    for (; *pic; pic++) {
        char one[2] = { *pic, 0 };
        for (const char *q = *pic == '1' ? text : *pic == '$' ? sym : one; *q && m + 1 < sizeof(out); q++)
            out[m++] = *q;
    }
    out[m] = 0;
    return put_text(a, ARG(4), ARG(5), out);
}

/* ---------------------------------------------------------------- messages */

/* FORMAT_MESSAGE_FROM_SYSTEM: the errors programs show */
static const struct { uint16_t code; const char *text; } errors[] = {
    { 0, "The operation completed successfully." }, { 1, "Incorrect function." },
    { 2, "The system cannot find the file specified." },
    { 3, "The system cannot find the path specified." }, { 4, "The system cannot open the file." },
    { 5, "Access is denied." }, { 6, "The handle is invalid." },
    { 8, "Not enough storage is available to process this command." },
    { 11, "An attempt was made to load a program with an incorrect format." },
    { 15, "The system cannot find the drive specified." }, { 18, "There are no more files." },
    { 19, "The media is write protected." }, { 21, "The device is not ready." },
    { 32, "The process cannot access the file because it is being used by another process." },
    { 39, "The disk is full." }, { 50, "The network request is not supported." },
    { 80, "The file exists." }, { 87, "The parameter is incorrect." },
    { 112, "There is not enough space on the disk." },
    { 120, "This function is only valid in Win32 mode." },
    { 122, "The data area passed to a system call is too small." },
    { 123, "The filename, directory name, or volume label syntax is incorrect." },
    { 126, "The specified module could not be found." },
    { 127, "The specified procedure could not be found." },
    { 145, "The directory is not empty." }, { 161, "The specified path is invalid." },
    { 183, "Cannot create a file when that file already exists." },
    { 193, "%1 is not a valid Win32 application." },
    { 203, "The system could not find the environment option that was entered." },
    { 259, "No more data is available." }, { 487, "Attempt to access invalid address." },
    { 995, "The I/O operation has been aborted." }, { 1400, "Invalid window handle." },
    { 1411, "Class does not exist." }, { 1812, "The specified image file did not contain a resource section." },
    { 1813, "The specified resource type cannot be found in the image file." },
    { 1814, "The specified resource name cannot be found in the image file." },
};

/* a message of a module's message table (RT_MESSAGETABLE): blocks of
 * numbers, each entry its size, flags (1: Unicode) and text */
static int table_message(pe_args *a, uint32_t module, uint32_t id, char *out, size_t cap)
{
    uint32_t at = 0, size = 0;
    int m = module ? pe_module_of_instance(a->ctx, module) : 0;
    if (m < 0 || !win_pe_resource(a->ctx->img, m, (const char *)11, (const char *)1, &at, &size) ||
        size < 4)
        return 0;
    const uint8_t *d = (const uint8_t *)win_pe_ptr(a->ctx->img, at, size);
    uint32_t n = d ? pe_rd32(d) : 0;
    for (uint32_t i = 0; i < n && 16u + 12u * i <= size; i++) {
        const uint8_t *b = d + 4 + 12 * i;
        uint32_t lo = pe_rd32(b), hi = pe_rd32(b + 4), off = pe_rd32(b + 8);
        if (id < lo || id > hi)
            continue;
        for (uint32_t k = lo; off + 4u <= size; k++) {
            uint32_t len = pe_rd16(d + off);
            if (len < 4 || off + len > size)
                return 0;
            if (k == id) {
                int wide = pe_rd16(d + off + 2) & 1;
                size_t o = 0;
                for (uint32_t q = 4; q + (wide ? 2u : 1u) <= len && o + 1 < cap; q += wide ? 2 : 1) {
                    char c = wide ? pe_narrow(pe_rd16(d + off + q)) : (char)d[off + q];
                    if (!c)
                        break;
                    out[o++] = c;
                }
                out[o] = 0;
                return 1;
            }
            off += len;
        }
        return 0;
    }
    return 0;
}

/* FormatMessage(flags, source, id, language, buffer, size, arguments) */
static __attribute__((noinline)) uint32_t format_message(pe_args *a, int wide)
{
    win_pe_ctx *ctx = a->ctx;
    uint32_t flags = ARG(0), id = ARG(2), buf = ARG(4), size = ARG(5), list = ARG(6);
    enum { MAX = 2048 };
    char *src = (char *)win_alloc(2 * MAX), *out = src ? src + MAX : NULL;
    uint32_t n = 0, v = 0;
    if (!src) {
        ctx->last_error = ERROR_NOT_ENOUGH_MEMORY;
        return 0;
    }
    int found = 0;
    if (flags & 0x400u) {                   /* FROM_STRING */
        char *w = wide ? pe_narrow_str(a, ARG(1), -1, NULL) : NULL;
        const char *s = wide ? w : pe_str(a, ARG(1));
        if (s)
            pe_fmt(src, MAX, "%s", s);
        found = s != NULL;
        win_free(w);
    }
    if (!found && (flags & 0x800u))         /* FROM_HMODULE */
        found = table_message(a, ARG(1), id, src, MAX);
    for (unsigned i = 0; !found && (flags & 0x1000u) && i < sizeof(errors) / sizeof(errors[0]); i++)
        if (errors[i].code == id) {
            pe_fmt(src, MAX, "%s\r\n", errors[i].text);
            found = 1;
        }
    if (!found) {
        ctx->last_error = 317;              /* ERROR_MR_MID_NOT_FOUND */
        win_free(src);
        return 0;
    }
    if (list && !(flags & 0x2000u)) {       /* a va_list's address, not an array */
        const uint8_t *p = (const uint8_t *)pe_buf(a, list, 4);
        list = p ? pe_rd32(p) : 0;
    }
    int breaks = (flags & 0xffu) == 0;      /* else the lines are the program's to break */
    for (const char *p = src; *p && n + 2 < MAX; ) {
        char c = *p++;
        if (c == '\r' || c == '\n') {
            if (c == '\r' && *p == '\n')
                p++;
            if (breaks)
                out[n++] = '\r', out[n++] = '\n';
            else if (n && out[n - 1] != ' ')
                out[n++] = ' ';
            continue;
        }
        if (c != '%' || !*p) {
            out[n++] = c;
            continue;
        }
        if (*p >= '1' && *p <= '9' && (flags & 0x200u)) {
            out[n++] = c;                   /* IGNORE_INSERTS: left as they are */
            continue;
        }
        c = *p++;
        if (c == '0')
            break;                          /* the end, without a new line */
        if (c == 'n' || c == 'r') {
            out[n++] = '\r';
            if (c == 'n')
                out[n++] = '\n';
        } else if (c == 'b') {
            out[n++] = ' ';
        } else if (c >= '1' && c <= '9') {
            unsigned k = (unsigned)(c - '0');
            char spec[28] = "%s";
            if (*p >= '0' && *p <= '9')
                k = 10u * k + (unsigned)(*p++ - '0');
            if (*p == '!') {
                size_t o = 1;
                for (p++; *p && *p != '!' && o + 1 < sizeof(spec); p++)
                    spec[o++] = *p;
                spec[o] = 0;
                if (*p == '!')
                    p++;
            }
            if (list)
                n += pe_format(a, out + n, MAX - n, spec, list + 4u * (k - 1u), wide);
        } else {
            out[n++] = c;
        }
    }
    out[n] = 0;
    if (flags & 0x100u) {                   /* ALLOCATE_BUFFER */
        uint8_t *pp = (uint8_t *)pe_buf(a, buf, 4);
        uint32_t need = n + 1u > size ? n + 1u : size;
        buf = pp ? pe_heap_alloc(ctx, ctx->heap, wide ? 2u * need : need, 0) : 0;
        if (pp)
            pe_wr32(pp, buf);
    } else if (size <= n) {
        ctx->last_error = ERROR_INSUFFICIENT_BUFFER;
        buf = 0;
    }
    if (buf && n) {
        if (wide) {
            v = pe_widen(a, buf, out, n + 1u) ? n : 0;
        } else {
            char *d = (char *)pe_buf(a, buf, n + 1u);
            if (d)
                memcpy(d, out, n + 1u);
            v = d ? n : 0;
        }
    }
    win_free(src);
    return v;
}

/* ---------------------------------------------------------------- the calls */

/* an enumeration's strings to its procedure (BOOL proc(LPTSTR)) */
static uint32_t enum_strings(pe_args *a, uint32_t proc, const char *const *s, unsigned n, int wide)
{
    for (unsigned i = 0; i < n; i++) {
        uint8_t blob[96];
        uint32_t len = 0;
        memset(blob, 0, sizeof(blob));
        for (const char *q = s[i]; *q && len + 4 <= sizeof(blob); q++) {
            blob[len] = (uint8_t)*q;
            len += wide ? 2 : 1;
        }
        uint32_t at = win_pe_blob(a->ctx, sizeof(blob));
        if (!at)
            return 0;
        if (!win_pe_call(a->ctx, proc, &at, 1, blob, sizeof(blob), NULL))
            break;
    }
    return 1;
}

int pe_nls_api(pe_args *a, uint16_t service, uint32_t *v)
{
    win_pe_ctx *ctx = a->ctx;
    *v = 0;
    switch (service) {
    case PEF_GetACP: *v = 1251; break;
    case PEF_GetOEMCP: *v = 866; break;
    case PEF_IsValidCodePage: *v = (uint32_t)page_known(ARG(0)); break;
    case PEF_GetCPInfo: {
        uint8_t *c = page_known(page_of(ARG(0))) ? (uint8_t *)pe_buf(a, ARG(1), 20) : NULL;
        if (c) {
            memset(c, 0, 20);
            pe_wr32(c, page_of(ARG(0)) == 65001 ? 4 : 1);
            c[4] = '?';
        }
        *v = c != NULL;
        break;
    }
    case PEF_IsDBCSLeadByte: break;
    case PEF_MultiByteToWideChar: *v = to_wide(a); break;
    case PEF_WideCharToMultiByte: *v = from_wide(a); break;
    case PEF_GetStringTypeA:                /* (lcid, type, src, n, out) */
        *v = string_type(a, ARG(1), ARG(2), (int32_t)ARG(3), ARG(4), 0);
        break;
    case PEF_GetStringTypeW:                /* (type, src, n, out) */
        *v = string_type(a, ARG(0), ARG(1), (int32_t)ARG(2), ARG(3), 1);
        break;
    case PEF_LCMapStringA: *v = map_string(a, 0); break;
    case PEF_LCMapStringW: *v = map_string(a, 1); break;
    case PEF_CompareStringA: *v = compare_strings(a, 0); break;
    case PEF_GetLocaleInfoA: {
        char s[96];
        if (!pe_locale_info(ARG(1), s, sizeof(s)))
            ctx->last_error = ERROR_INVALID_FLAGS;
        else
            *v = put_text(a, ARG(2), ARG(3), s);
        break;
    }
    case PEF_FormatMessageA: *v = format_message(a, 0); break;
    case PEF_GetSystemDefaultLangID:
    case PEF_GetUserDefaultLangID:
    case PEF_GetSystemDefaultLCID:
    case PEF_GetUserDefaultLCID:
    case PEF_GetThreadLocale:
        *v = pe_langid();
        break;
    default:
        return 0;
    }
    return 1;
}

/* lstrcpyW, lstrcpynW, lstrcatW: at most cap characters with the NUL */
static uint32_t copy_wide(pe_args *a, uint32_t dst, uint32_t src, uint32_t cap, int append)
{
    uint32_t n = 0, at = 0;
    if (!dst || !cap || (src && !wide_len(a, src, &n)) || (append && !wide_len(a, dst, &at)))
        return 0;
    if (n > cap - 1u)
        n = cap - 1u;
    uint8_t *d = (uint8_t *)pe_buf(a, dst + 2u * at, 2u * n + 2u);
    const uint8_t *s = n ? (const uint8_t *)pe_buf(a, src, 2u * n) : NULL;
    if (!d || (n && !s))
        return 0;
    if (n)
        memmove(d, s, 2u * n);
    pe_wr16(d + 2 * n, 0);
    return dst;
}

/* CharUpperW, CharLowerW: a character (below 10000h) or a string */
static uint32_t char_case(pe_args *a, uint32_t s, int32_t len, int up)
{
    if (s < 0x10000u)
        return up ? upper((uint16_t)s) : lower((uint16_t)s);
    uint32_t n = (uint32_t)len;
    if (len < 0 && !wide_len(a, s, &n))
        return 0;
    uint8_t *p = n ? (uint8_t *)pe_buf(a, s, 2u * n) : NULL;
    for (uint32_t i = 0; p && i < n; i++)
        pe_wr16(p + 2 * i, up ? upper(pe_rd16(p + 2 * i)) : lower(pe_rd16(p + 2 * i)));
    return len < 0 ? s : n;
}

int pe_nls(pe_args *a, unsigned fn, uint32_t *v)
{
    win_pe_ctx *ctx = a->ctx;
    text s, t;
    uint32_t n;
    switch (fn) {
    case W_CompareStringW: *v = compare_strings(a, 1); break;
    case W_FoldStringA:
    case W_FoldStringW: {                   /* the characters are composed ones already */
        int wide = fn == W_FoldStringW;
        uint32_t size = ARG(4);
        if (!ARG(1) || !text_in(a, &s, ARG(1), (int32_t)ARG(2), wide))
            break;
        uint8_t *d = size >= s.n && size ? (uint8_t *)pe_buf(a, ARG(3), wide ? 2u * s.n : s.n) : NULL;
        if (d)
            memcpy(d, s.p, wide ? 2u * s.n : s.n);
        *v = d || !size ? s.n : 0;
        break;
    }
    case W_GetStringTypeExW: *v = string_type(a, ARG(1), ARG(2), (int32_t)ARG(3), ARG(4), 1); break;
    case W_IsDBCSLeadByteEx: break;
    case W_lstrlenW: *v = ARG(0) && wide_len(a, ARG(0), &n) ? n : 0; break;
    case W_lstrcpyW: *v = copy_wide(a, ARG(0), ARG(1), 0x100000u, 0); break;
    case W_lstrcpynW: *v = copy_wide(a, ARG(0), ARG(1), ARG(2), 0); break;
    case W_lstrcatW: *v = copy_wide(a, ARG(0), ARG(1), 0x100000u, 1); break;
    case W_lstrcmpW:
    case W_lstrcmpiW:
        if (ARG(0) && ARG(1) && text_in(a, &s, ARG(0), -1, 1) && text_in(a, &t, ARG(1), -1, 1)) {
            s.n--;
            t.n--;
            *v = compare(&s, &t, fn == W_lstrcmpiW) - 2u;
        }
        break;
    case W_IsBadStringPtrW: *v = !win_pe_ptr(ctx->img, ARG(0), 2); break;
    case W_EnumSystemCodePagesA:
    case W_EnumSystemCodePagesW: {
        static const char *const cp[] = { "1251", "866", "437", "1252" };
        *v = enum_strings(a, ARG(0), cp, 4, fn == W_EnumSystemCodePagesW);
        break;
    }
    case W_EnumSystemLocalesA:
    case W_EnumSystemLocalesW: {
        char id[12];
        const char *const one[] = { id };
        pe_fmt(id, sizeof(id), "%08x", pe_langid());
        *v = enum_strings(a, ARG(0), one, 1, fn == W_EnumSystemLocalesW);
        break;
    }
    case W_EnumCalendarInfoA: {             /* (proc, lcid, calendar, type) */
        uint32_t type = ARG(3);
        char one[40];
        const char *const list[] = { one };
        if (type == 1)                      /* CAL_ICALINTVALUE */
            pe_fmt(one, sizeof(one), "1");
        else if (type == 2)
            pe_fmt(one, sizeof(one), "Gregorian Calendar");
        else if (type == 5 || type == 6)
            pe_locale_info(type == 5 ? 0x1f : 0x20, one, sizeof(one));
        else if (type >= 7 && type <= 0x2c && type != 0x21 && type != 0x2e)
            pe_locale_info(type - 7u + 0x2a, one, sizeof(one));
        else {
            ctx->last_error = ERROR_INVALID_FLAGS;
            break;
        }
        *v = enum_strings(a, ARG(0), list, 1, 0);
        break;
    }
    case W_EnumDateFormatsA:                /* (proc, lcid, flags: DATE_LONGDATE 2) */
    case W_EnumTimeFormatsA: {
        char one[64];
        const char *const list[] = { one };
        pe_locale_info(fn == W_EnumTimeFormatsA ? 0x1003 : (ARG(2) & 2u) ? 0x20 : 0x1f, one,
                       sizeof(one));
        *v = enum_strings(a, ARG(0), list, 1, 0);
        break;
    }
    case W_GetNumberFormatA: *v = format_number(a, 0); break;
    case W_GetCurrencyFormatA: *v = format_number(a, 1); break;
    case W_SetLocaleInfoA: {                /* WIN.INI's, as Control Panel sets them */
        const char *val = pe_str(a, ARG(2));
        uint32_t type = ARG(1) & 0xffffu;
        for (unsigned i = 0; val && i < sizeof(intl) / sizeof(intl[0]); i++)
            if (intl[i].type == type) {
                *v = WriteProfileString("intl", intl[i].key, val) != 0;
                break;
            }
        if (!*v)
            ctx->last_error = ERROR_INVALID_FLAGS;
        break;
    }
    case W_SetThreadLocale: *v = 1; break;
    case W_ConvertDefaultLocale:
        *v = ARG(0) == 0 || ARG(0) == 0x400 || ARG(0) == 0x800 ? pe_langid() : ARG(0);
        break;
    case W_FormatMessageW: *v = format_message(a, 1); break;
    case W_CharUpperW: *v = char_case(a, ARG(0), -1, 1); break;
    case W_CharLowerW: *v = char_case(a, ARG(0), -1, 0); break;
    case W_CharUpperBuffW: *v = ARG(0) ? char_case(a, ARG(0), (int32_t)(ARG(1) & 0x7fffffffu), 1) : 0; break;
    case W_CharLowerBuffW: *v = ARG(0) ? char_case(a, ARG(0), (int32_t)(ARG(1) & 0x7fffffffu), 0) : 0; break;
    case W_CharNextW: {
        const uint8_t *p = (const uint8_t *)pe_buf(a, ARG(0), 2);
        *v = p && pe_rd16(p) ? ARG(0) + 2u : ARG(0);
        break;
    }
    case W_CharPrevW: *v = ARG(1) > ARG(0) ? ARG(1) - 2u : ARG(0); break;
    case W_CharNextExA: {                   /* (code page, string, flags) */
        const char *p = (const char *)pe_buf(a, ARG(1), 1);
        *v = p && *p ? ARG(1) + 1u : ARG(1);
        break;
    }
    case W_CharPrevExA: *v = ARG(2) > ARG(1) ? ARG(2) - 1u : ARG(1); break;
    case W_IsCharAlphaW: *v = (ctype1((uint16_t)ARG(0)) & 0x100u) != 0; break;
    case W_IsCharAlphaNumericW: *v = (ctype1((uint16_t)ARG(0)) & 0x104u) != 0; break;
    case W_IsCharUpperW: *v = is_upper((uint16_t)ARG(0)) != 0; break;
    case W_IsCharLowerW: *v = is_lower((uint16_t)ARG(0)) != 0; break;
    default:
        return 0;
    }
    return 1;
}
#endif
