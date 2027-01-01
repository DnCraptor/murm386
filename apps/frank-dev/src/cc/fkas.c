/*
 * fkas — frank-dev's Thumb-1 assembler: the assembly gcc 2.95.3's cc1 writes
 * (target thumb-coff, "divided" syntax) to an ELF32 relocatable object for
 * TinyCC's linker. Not a general assembler: the instructions and directives
 * that compiler uses, checked against GNU as on DOOM's sources.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Two passes over the source: the first lays out the sections and places the
 * labels, the second encodes. A label in the same section is resolved here
 * (branches, loads from the literal pool); anything else becomes a relocation
 * against a symbol (REL: the addend stays in the code), as GNU as does.
 */
#include "fkas.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the object being built ---- */

enum { S_TEXT, S_DATA, S_BSS, S_RODATA, NSEC };
static const char *const sec_name[NSEC] = {".text", ".data", ".bss", ".rodata"};

typedef struct {
    uint8_t *data;   /* NULL for .bss */
    uint32_t size, cap, align;
} section_t;

enum { SYM_UNDEF = -1, SYM_COMMON = -2 };

typedef struct {
    uint32_t name;     /* in as_t.names */
    int next;          /* the next one in its hash chain, -1 */
    int sec;           /* S_*, SYM_UNDEF or SYM_COMMON */
    uint32_t value;    /* the offset in the section; the size of a common one */
    uint32_t align;    /* of a common symbol */
    unsigned global : 1, func : 1, used : 1, defined : 1;
    int index;         /* in .symtab */
} symbol_t;

typedef struct {
    int sec;           /* the section patched */
    uint32_t offset;
    int sym;           /* symbol index in syms[], or -1 - section for a section symbol */
    int type;          /* R_ARM_* */
} reloc_t;

#define R_ARM_ABS32 2
#define R_ARM_THM_CALL 10

#define HASH 1024

typedef struct {
    section_t sec[NSEC];
    symbol_t *syms;
    int nsyms, capsyms;
    char *names;           /* the symbols' names, one after another */
    uint32_t nnames, capnames;
    int hash[HASH];
    reloc_t *rel;
    int nrel, caprel;
    int cur;             /* the current section */
    int pass;            /* 1 or 2 */
    int line;
    const char *file;
    int errors;
    int thumb_func;      /* the next label is a Thumb function */
    char *err, *errp;    /* the error text */
    size_t errcap;
} as_t;

static void error(as_t *a, const char *fmt, ...) {
    if (a->pass != 2 && a->errors) return;
    a->errors++;
    if (a->errors > 20) return;
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    const size_t need = strlen(a->file) + strlen(msg) + 32, used = (size_t)(a->errp - a->err);
    if (used + need >= a->errcap) {
        const size_t cap = (a->errcap + need) * 2;
        char *n = realloc(a->err, cap);
        if (!n) return;
        a->errp = n + used, a->err = n, a->errcap = cap;
    }
    a->errp += sprintf(a->errp, "%s:%d: %s\n", a->file, a->line, msg);
}

#define NAME(a, i) ((a)->names + (a)->syms[i].name)

static int find_sym(as_t *a, const char *name, size_t n) {
    unsigned h = 5381;
    for (size_t i = 0; i < n; i++) h = h * 33 + (unsigned char)name[i];
    h &= HASH - 1;
    for (int i = a->hash[h]; i >= 0; i = a->syms[i].next)
        if (!strncmp(NAME(a, i), name, n) && !NAME(a, i)[n]) return i;
    if (a->nsyms == a->capsyms) {
        a->capsyms = a->capsyms ? a->capsyms * 2 : 256;
        a->syms = realloc(a->syms, (size_t)a->capsyms * sizeof *a->syms);
    }
    if (a->nnames + n + 1 > a->capnames) {
        uint32_t cap = a->capnames ? a->capnames * 2 : 16384;
        while (cap < a->nnames + n + 1) cap *= 2;
        a->names = realloc(a->names, cap);
        a->capnames = cap;
    }
    symbol_t *s = &a->syms[a->nsyms];
    memset(s, 0, sizeof *s);
    s->name = a->nnames;
    memcpy(a->names + a->nnames, name, n);
    a->names[a->nnames + n] = 0;
    a->nnames += (uint32_t)n + 1;
    s->sec = SYM_UNDEF;
    s->next = a->hash[h];
    a->hash[h] = a->nsyms;
    return a->nsyms++;
}

static int is_local_label(const char *name) { return name[0] == '.' && name[1] == 'L'; }

/* ---- emitting ---- */

static void emit(as_t *a, const void *p, uint32_t n) {
    section_t *s = &a->sec[a->cur];
    if (a->pass == 2 && a->cur != S_BSS) {
        if (s->size + n > s->cap) {
            uint32_t cap = s->cap ? s->cap * 2 : 1024;
            while (cap < s->size + n) cap *= 2;
            s->data = realloc(s->data, cap);
            s->cap = cap;
        }
        if (p) memcpy(s->data + s->size, p, n);
        else memset(s->data + s->size, 0, n);
    } else if (a->pass == 2 && a->cur == S_BSS && p) {
        error(a, "data in .bss");
    }
    s->size += n;
}

static void emit16(as_t *a, unsigned v) {
    const uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    emit(a, b, 2);
}

static void emit32(as_t *a, uint32_t v) {
    const uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    emit(a, b, 4);
}

static void add_reloc(as_t *a, uint32_t offset, int sym, int type) {
    if (a->pass != 2) return;
    if (a->nrel == a->caprel) {
        a->caprel = a->caprel ? a->caprel * 2 : 256;
        a->rel = realloc(a->rel, (size_t)a->caprel * sizeof *a->rel);
    }
    a->rel[a->nrel++] = (reloc_t){a->cur, offset, sym, type};
}

/* ---- parsing ---- */

static const char *skip(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

static int is_sym_char(int c) { return isalnum(c) || c == '_' || c == '.' || c == '$'; }

/* a register name; -1 if none */
static int reg(const char **pp) {
    const char *p = skip(*pp);
    static const struct { const char *n; int r; } names[] = {
        {"sl", 10}, {"fp", 11}, {"ip", 12}, {"sp", 13}, {"lr", 14}, {"pc", 15}};
    int r = -1, len = 0;
    if ((p[0] == 'r' || p[0] == 'R') && isdigit((unsigned char)p[1])) {
        r = p[1] - '0', len = 2;
        if (isdigit((unsigned char)p[2])) r = r * 10 + p[2] - '0', len = 3;
        if (r > 15) return -1;
    } else {
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++)
            if (!strncmp(p, names[i].n, 2)) {
                r = names[i].r, len = 2;
                break;
            }
    }
    if (r < 0 || is_sym_char((unsigned char)p[len])) return -1;
    *pp = p + len;
    return r;
}

static int expect(as_t *a, const char **pp, char c) {
    const char *p = skip(*pp);
    if (*p != c) {
        error(a, "expected '%c' at \"%.20s\"", c, p);
        return 0;
    }
    *pp = p + 1;
    return 1;
}

static int peek(const char **pp, char c) {
    const char *p = skip(*pp);
    if (*p == c) {
        *pp = p + 1;
        return 1;
    }
    return 0;
}

/* an expression: [symbol] [+|- number]... or a number; the symbol, -1 if none */
typedef struct {
    int sym;
    int32_t value;
} expr_t;

static int number(const char **pp, int32_t *v) {
    const char *p = skip(*pp);
    int neg = 0;
    if (*p == '-') neg = 1, p++;
    else if (*p == '+') p++;
    if (!isdigit((unsigned char)*p)) return 0;
    char *e;
    long long n = strtoll(p, &e, 0);
    *v = (int32_t)(neg ? -n : n);
    *pp = e;
    return 1;
}

static int expr(as_t *a, const char **pp, expr_t *x) {
    const char *p = skip(*pp);
    x->sym = -1, x->value = 0;
    if (*p == '#') p++;
    if (isalpha((unsigned char)*p) || *p == '_' || *p == '.' || *p == '$') {
        const char *s = p;
        while (is_sym_char((unsigned char)*p)) p++;
        x->sym = find_sym(a, s, (size_t)(p - s));
        a->syms[x->sym].used = 1;
    } else {
        if (!number(&p, &x->value)) {
            error(a, "expected a number at \"%.20s\"", p);
            return 0;
        }
    }
    for (;;) {
        const char *q = skip(p);
        if (*q != '+' && *q != '-') break;
        int32_t v;
        if (!number(&q, &v)) break;
        x->value += v;
        p = q;
    }
    *pp = p;
    return 1;
}

/* #imm, a constant */
static int imm(as_t *a, const char **pp, int32_t *v) {
    const char *p = skip(*pp);
    if (*p != '#') {
        error(a, "expected '#'");
        return 0;
    }
    expr_t x;
    p++;
    if (!expr(a, &p, &x)) return 0;
    if (x.sym >= 0) {
        error(a, "a symbol in an immediate");
        return 0;
    }
    *v = x.value;
    *pp = p;
    return 1;
}

static int end_of_line(as_t *a, const char *p) {
    p = skip(p);
    if (*p && *p != '@') {
        error(a, "junk at \"%.20s\"", p);
        return 0;
    }
    return 1;
}

/* where a symbol's value is known in this section: 1 and its offset */
static int local_target(as_t *a, int sym, uint32_t *off) {
    const symbol_t *s = &a->syms[sym];
    if (!s->defined || s->sec != a->cur) return 0;
    *off = s->value;
    return 1;
}

/* ---- instructions ---- */

static int low(int r) { return r >= 0 && r < 8; }

static void bad_operands(as_t *a, const char *op) { error(a, "bad operands for %s", op); }

/* push/pop/ldmia/stmia: {r0-r7, lr|pc} as a mask (bit 8: lr or pc) */
static int reglist(as_t *a, const char **pp, int extra) {
    const char *p = *pp;
    if (!expect(a, &p, '{')) return -1;
    int mask = 0;
    for (;;) {
        int r = reg(&p);
        if (r < 0) {
            error(a, "bad register list");
            return -1;
        }
        int r2 = r;
        if (peek(&p, '-')) r2 = reg(&p);
        for (int i = r; i <= r2; i++) {
            if (low(i)) mask |= 1 << i;
            else if (i == extra) mask |= 0x100;
            else {
                error(a, "register r%d not allowed in the list", i);
                return -1;
            }
        }
        if (!peek(&p, ',')) break;
    }
    if (!expect(a, &p, '}')) return -1;
    *pp = p;
    return mask;
}

static const char *const conds[] = {"eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc",
                                    "hi", "ls", "ge", "lt", "gt", "le", "hs", "lo"};

static int cond_code(const char *s) {
    for (int i = 0; i < 16; i++)
        if (!strcmp(s, conds[i])) return i < 14 ? i : (i == 14 ? 2 : 3);
    return -1;
}

/* branches: b, b<cond>, bl */
static void branch(as_t *a, const char *op, const char *p) {
    expr_t x;
    if (!expr(a, &p, &x) || x.sym < 0) {
        error(a, "%s needs a label", op);
        return;
    }
    end_of_line(a, p);
    const uint32_t pc = a->sec[a->cur].size;
    if (!strcmp(op, "bl")) {
        uint32_t t;
        int32_t off = -4;   /* GNU as: the addend for a call to a symbol */
        if (is_local_label(NAME(a, x.sym)) || (!a->syms[x.sym].global && local_target(a, x.sym, &t))) {
            if (a->pass == 2 && !local_target(a, x.sym, &t)) error(a, "bl to %s: not in this section", NAME(a, x.sym));
            else if (a->pass == 2) off = (int32_t)(t + (uint32_t)x.value) - (int32_t)(pc + 4);
        } else {
            add_reloc(a, pc, x.sym, R_ARM_THM_CALL);
            off += x.value;
        }
        if (a->pass == 2 && (off < -4194304 || off >= 4194304)) error(a, "bl out of range");
        const uint32_t v = (uint32_t)off >> 1;
        emit16(a, 0xF000 | ((v >> 11) & 0x7FF));
        emit16(a, 0xF800 | (v & 0x7FF));
        return;
    }
    uint32_t t = 0;
    if (a->pass == 2 && !local_target(a, x.sym, &t)) {
        error(a, "%s to %s: not in this section", op, NAME(a, x.sym));
        return;
    }
    const int32_t off = (int32_t)(t + (uint32_t)x.value) - (int32_t)(pc + 4);
    if (!strcmp(op, "b")) {
        if (a->pass == 2 && (off < -2048 || off > 2046)) error(a, "b out of range (%d)", (int)off);
        emit16(a, 0xE000 | (((uint32_t)off >> 1) & 0x7FF));
    } else {
        const int c = cond_code(op + 1);
        if (a->pass == 2 && (off < -256 || off > 254)) error(a, "%s out of range (%d)", op, (int)off);
        emit16(a, 0xD000 | (unsigned)c << 8 | (((uint32_t)off >> 1) & 0xFF));
    }
}

/* ldr/str and friends: [rn], [rn, #imm], [rn, rm], [sp, #imm], or a label (ldr only) */
static void mem(as_t *a, const char *op, const char *p) {
    static const struct { const char *op; int reg_opc, imm_base, scale; } ops[] = {
        {"str", 0, 0x6000, 4},   {"strh", 1, 0x8000, 2}, {"strb", 2, 0x7000, 1}, {"ldrsb", 3, -1, 0},
        {"ldr", 4, 0x6800, 4},   {"ldrh", 5, 0x8800, 2}, {"ldrb", 6, 0x7800, 1}, {"ldrsh", 7, -1, 0}};
    int k = -1;
    for (unsigned i = 0; i < sizeof ops / sizeof ops[0]; i++)
        if (!strcmp(op, ops[i].op)) k = (int)i;
    const int rd = reg(&p);
    if (!low(rd) || !expect(a, &p, ',')) {
        bad_operands(a, op);
        return;
    }
    if (!peek(&p, '[')) {
        /* ldr rd, label: from the literal pool, PC-relative */
        expr_t x;
        if (strcmp(op, "ldr") || !expr(a, &p, &x) || x.sym < 0) {
            bad_operands(a, op);
            return;
        }
        end_of_line(a, p);
        uint32_t t = 0, imm8 = 0;
        if (a->pass == 2) {
            if (!local_target(a, x.sym, &t)) error(a, "ldr from %s: not in this section", NAME(a, x.sym));
            const uint32_t base = (a->sec[a->cur].size + 4) & ~3u;
            const int32_t off = (int32_t)(t + (uint32_t)x.value) - (int32_t)base;
            if (off < 0 || off > 1020 || (off & 3)) error(a, "ldr from %s out of range (%d)", NAME(a, x.sym), (int)off);
            imm8 = (uint32_t)off >> 2;
        }
        emit16(a, 0x4800 | (unsigned)rd << 8 | (imm8 & 0xFF));
        return;
    }
    const int rn = reg(&p);
    int32_t v = 0;
    int rm = -1;
    if (peek(&p, ',')) {
        const char *q = skip(p);
        if (*q == '#') {
            if (!imm(a, &p, &v)) return;
        } else {
            rm = reg(&p);
            if (!low(rm)) {
                bad_operands(a, op);
                return;
            }
        }
    }
    if (!expect(a, &p, ']')) return;
    end_of_line(a, p);
    if (rm >= 0) {
        if (!low(rn)) {
            bad_operands(a, op);
            return;
        }
        emit16(a, 0x5000 | (unsigned)ops[k].reg_opc << 9 | (unsigned)rm << 6 | (unsigned)rn << 3 | (unsigned)rd);
        return;
    }
    if (rn == 13 && (!strcmp(op, "ldr") || !strcmp(op, "str"))) {
        if (v < 0 || v > 1020 || (v & 3)) error(a, "%s [sp, #%d]: out of range", op, (int)v);
        emit16(a, (op[0] == 'l' ? 0x9800 : 0x9000) | (unsigned)rd << 8 | ((unsigned)v >> 2 & 0xFF));
        return;
    }
    if (!low(rn) || ops[k].imm_base < 0) {
        bad_operands(a, op);
        return;
    }
    const int sc = ops[k].scale;
    if (v < 0 || v > 31 * sc || v % sc) error(a, "%s offset %d out of range", op, (int)v);
    emit16(a, (unsigned)ops[k].imm_base | ((unsigned)(v / sc) & 31) << 6 | (unsigned)rn << 3 | (unsigned)rd);
}

/* the data-processing instructions */
static void alu(as_t *a, const char *op, const char *p) {
    static const char *const regops[16] = {"and", "eor", "lsl", "lsr", "asr", "adc", "sbc", "ror",
                                           "tst", "neg", "cmp", "cmn", "orr", "mul", "bic", "mvn"};
    int r[3], n = 0;
    int32_t v = 0;
    int has_imm = 0;
    for (;;) {
        const char *q = skip(p);
        if (*q == '#') {
            if (!imm(a, &p, &v)) return;
            has_imm = 1;
        } else {
            if (n == 3 || (r[n] = reg(&p)) < 0) {
                bad_operands(a, op);
                return;
            }
            n++;
        }
        if (!peek(&p, ',')) break;
    }
    end_of_line(a, p);
    const int rd = n > 0 ? r[0] : -1;

    if (!strcmp(op, "mov")) {
        if (has_imm && n == 1 && low(rd) && v >= 0 && v <= 255) {
            emit16(a, 0x2000 | (unsigned)rd << 8 | (unsigned)v);
        } else if (!has_imm && n == 2 && low(rd) && low(r[1])) {
            emit16(a, 0x1C00 | (unsigned)r[1] << 3 | (unsigned)rd);   /* add rd, rs, #0 */
        } else if (!has_imm && n == 2) {
            emit16(a, 0x4600 | (rd & 8) << 4 | (unsigned)r[1] << 3 | (rd & 7));
        } else {
            bad_operands(a, op);
        }
        return;
    }
    if (!strcmp(op, "cmp") && has_imm) {
        if (n != 1 || !low(rd) || v < 0 || v > 255) bad_operands(a, op);
        else emit16(a, 0x2800 | (unsigned)rd << 8 | (unsigned)v);
        return;
    }
    if (!strcmp(op, "cmp") && n == 2 && !(low(r[0]) && low(r[1]))) {
        emit16(a, 0x4500 | (r[0] & 8) << 4 | (unsigned)r[1] << 3 | (r[0] & 7));
        return;
    }
    if (!strcmp(op, "add") || !strcmp(op, "sub")) {
        const int sub = op[0] == 's';
        if (has_imm) {
            int rn = n == 2 ? r[1] : rd;
            int32_t iv = v;
            int s = sub;
            if (iv < 0) iv = -iv, s = !s;
            if (rd == 13 && rn == 13) {
                if (iv > 508 || (iv & 3)) bad_operands(a, op);
                else emit16(a, (s ? 0xB080 : 0xB000) | (unsigned)iv >> 2);
            } else if (!s && low(rd) && (rn == 13 || rn == 15)) {
                if (iv > 1020 || (iv & 3)) bad_operands(a, op);
                else emit16(a, (rn == 13 ? 0xA800 : 0xA000) | (unsigned)rd << 8 | (unsigned)iv >> 2);
            } else if (low(rd) && low(rn) && iv <= 7 && rd != rn) {
                emit16(a, (s ? 0x1E00 : 0x1C00) | (unsigned)iv << 6 | (unsigned)rn << 3 | (unsigned)rd);
            } else if (low(rd) && rd == rn && iv <= 255) {
                emit16(a, (s ? 0x3800 : 0x3000) | (unsigned)rd << 8 | (unsigned)iv);
            } else {
                bad_operands(a, op);
            }
            return;
        }
        if (n == 3 && low(r[0]) && low(r[1]) && low(r[2])) {
            emit16(a, (sub ? 0x1A00 : 0x1800) | (unsigned)r[2] << 6 | (unsigned)r[1] << 3 | (unsigned)r[0]);
            return;
        }
        if (!sub && (n == 2 || (n == 3 && r[0] == r[1]))) {
            const int rm = r[n - 1];
            emit16(a, 0x4400 | (rd & 8) << 4 | (unsigned)rm << 3 | (rd & 7));
            return;
        }
        if (!sub && n == 3 && r[0] == r[2]) {
            emit16(a, 0x4400 | (rd & 8) << 4 | (unsigned)r[1] << 3 | (rd & 7));
            return;
        }
        bad_operands(a, op);
        return;
    }
    if ((!strcmp(op, "lsl") || !strcmp(op, "lsr") || !strcmp(op, "asr")) && has_imm) {
        const int rm = n == 2 ? r[1] : rd;
        const unsigned code = !strcmp(op, "lsl") ? 0 : !strcmp(op, "lsr") ? 1 : 2;
        if (!low(rd) || !low(rm) || v < 0 || v > 32 || (v == 32 && code == 0)) bad_operands(a, op);
        else emit16(a, code << 11 | ((unsigned)v & 31) << 6 | (unsigned)rm << 3 | (unsigned)rd);
        return;
    }
    if (has_imm) {
        bad_operands(a, op);
        return;
    }
    int k = -1;
    for (int i = 0; i < 16; i++)
        if (!strcmp(op, regops[i])) k = i;
    if (k < 0) {
        error(a, "unknown instruction %s", op);
        return;
    }
    /* rd, rm; or rd, rd, rm (rd, rm, rd for the commutative ones) */
    int rm;
    if (n == 2) rm = r[1];
    else if (n == 3 && r[0] == r[1]) rm = r[2];
    else if (n == 3 && r[0] == r[2] && (k == 0 || k == 1 || k == 5 || k == 12 || k == 13)) rm = r[1];
    else {
        bad_operands(a, op);
        return;
    }
    if (!low(rd) || !low(rm)) {
        bad_operands(a, op);
        return;
    }
    emit16(a, 0x4000 | (unsigned)k << 6 | (unsigned)rm << 3 | (unsigned)rd);
}

static void instruction(as_t *a, const char *op, const char *p) {
    if (!strcmp(op, "b") || !strcmp(op, "bl") || (op[0] == 'b' && strlen(op) == 3 && cond_code(op + 1) >= 0)) {
        branch(a, op, p);
    } else if (!strcmp(op, "bx")) {
        const int rm = reg(&p);
        end_of_line(a, p);
        if (rm < 0) bad_operands(a, op);
        else emit16(a, 0x4700 | (unsigned)rm << 3);
    } else if (!strcmp(op, "push") || !strcmp(op, "pop")) {
        const int m = reglist(a, &p, op[1] == 'u' ? 14 : 15);
        end_of_line(a, p);
        if (m >= 0) emit16(a, (op[1] == 'u' ? 0xB400 : 0xBC00) | (unsigned)m);
    } else if (!strcmp(op, "ldmia") || !strcmp(op, "stmia")) {
        const int rn = reg(&p);
        if (!low(rn) || !expect(a, &p, '!') || !expect(a, &p, ',')) {
            bad_operands(a, op);
            return;
        }
        const int m = reglist(a, &p, -1);
        end_of_line(a, p);
        if (m >= 0) emit16(a, (op[0] == 'l' ? 0xC800 : 0xC000) | (unsigned)rn << 8 | (unsigned)m);
    } else if (!strncmp(op, "ldr", 3) || !strncmp(op, "str", 3)) {
        mem(a, op, p);
    } else {
        alu(a, op, p);
    }
}

/* ---- directives ---- */

static void data(as_t *a, int size, const char *p) {
    for (;;) {
        expr_t x;
        if (!expr(a, &p, &x)) return;
        const uint32_t at = a->sec[a->cur].size;
        if (x.sym >= 0) {
            if (size != 4) {
                error(a, "a symbol in .byte or .short");
                return;
            }
            const symbol_t *s = &a->syms[x.sym];
            uint32_t v = (uint32_t)x.value;
            if (a->pass == 2) {
                if (s->defined && !s->global && !s->func) {
                    /* a local data label: against its section, the offset in the word */
                    v += s->value;
                    add_reloc(a, at, -1 - s->sec, R_ARM_ABS32);
                } else {
                    add_reloc(a, at, x.sym, R_ARM_ABS32);
                }
            }
            emit32(a, v);
        } else if (size == 4) {
            emit32(a, (uint32_t)x.value);
        } else if (size == 2) {
            emit16(a, (unsigned)x.value & 0xFFFF);
        } else {
            const uint8_t b = (uint8_t)x.value;
            emit(a, &b, 1);
        }
        if (!peek(&p, ',')) break;
    }
    end_of_line(a, p);
}

/* .ascii; .asciz and .string put a 0 after each string */
static void ascii(as_t *a, const char *p, bool z) {
    for (;;) {
        p = skip(p);
        if (*p != '"') {
            error(a, "expected a string");
            return;
        }
        p++;
        while (*p && *p != '"') {
            uint8_t c = (uint8_t)*p++;
            if (c == '\\') {
                c = (uint8_t)*p++;
                switch (c) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'f': c = '\f'; break;
                case 'b': c = '\b'; break;
                case 'v': c = '\v'; break;
                case 'a': c = 7; break;
                case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
                    unsigned v = c - '0';
                    for (int i = 0; i < 2 && *p >= '0' && *p <= '7'; i++) v = v * 8 + (unsigned)(*p++ - '0');
                    c = (uint8_t)v;
                    break;
                }
                case 'x': {
                    unsigned v = 0;
                    while (isxdigit((unsigned char)*p)) {
                        const int d = *p++;
                        v = v * 16 + (unsigned)(isdigit(d) ? d - '0' : (tolower(d) - 'a' + 10));
                    }
                    c = (uint8_t)v;
                    break;
                }
                default: break;   /* \\ \" and the rest: the character */
                }
            }
            emit(a, &c, 1);
        }
        if (*p != '"') {
            error(a, "unterminated string");
            return;
        }
        p++;
        if (z) {
            const uint8_t nul = 0;
            emit(a, &nul, 1);
        }
        if (!peek(&p, ',')) break;
    }
    end_of_line(a, p);
}

static void align_to(as_t *a, uint32_t al) {
    section_t *s = &a->sec[a->cur];
    if (al > s->align) s->align = al;
    while (s->size % al) {
        if (a->cur == S_TEXT && s->size % 2 == 0 && (s->size + 2) % al == 0) {
            emit16(a, 0x46C0);   /* nop (mov r8, r8), as GNU as pads code */
        } else {
            static const uint8_t z = 0;
            emit(a, a->cur == S_BSS ? NULL : &z, 1);
        }
    }
}

static int sym_name(as_t *a, const char **pp) {
    const char *p = skip(*pp), *s = p;
    while (is_sym_char((unsigned char)*p)) p++;
    if (p == s) {
        error(a, "expected a symbol");
        return -1;
    }
    *pp = p;
    return find_sym(a, s, (size_t)(p - s));
}

static void directive(as_t *a, const char *d, const char *p) {
    if (!strcmp(d, ".text")) a->cur = S_TEXT;
    else if (!strcmp(d, ".data")) a->cur = S_DATA;
    else if (!strcmp(d, ".bss")) a->cur = S_BSS;
    else if (!strcmp(d, ".section")) {
        p = skip(p);
        if (!strncmp(p, ".rdata", 6) || !strncmp(p, ".rodata", 7)) a->cur = S_RODATA;
        else if (!strncmp(p, ".text", 5)) a->cur = S_TEXT;
        else if (!strncmp(p, ".data", 5)) a->cur = S_DATA;
        else if (!strncmp(p, ".bss", 4)) a->cur = S_BSS;
        else error(a, "unknown section %.20s", p);
    } else if (!strcmp(d, ".align")) {
        int32_t n = 2;
        number(&p, &n);
        if (n < 0 || n > 12) error(a, ".align %d", (int)n);
        else align_to(a, 1u << n);
    } else if (!strcmp(d, ".word") || !strcmp(d, ".long")) data(a, 4, p);
    else if (!strcmp(d, ".short") || !strcmp(d, ".hword")) data(a, 2, p);
    else if (!strcmp(d, ".byte")) data(a, 1, p);
    else if (!strcmp(d, ".ascii")) ascii(a, p, false);
    else if (!strcmp(d, ".asciz") || !strcmp(d, ".string")) ascii(a, p, true);
    else if (!strcmp(d, ".space") || !strcmp(d, ".skip")) {
        int32_t n;
        if (!number(&p, &n) || n < 0) error(a, "bad .space");
        else emit(a, NULL, (uint32_t)n);
    } else if (!strcmp(d, ".globl") || !strcmp(d, ".global")) {
        const int s = sym_name(a, &p);
        if (s >= 0) a->syms[s].global = 1;
    } else if (!strcmp(d, ".thumb_func")) a->thumb_func = 1;
    else if (!strcmp(d, ".comm") || !strcmp(d, ".lcomm")) {
        const int s = sym_name(a, &p);
        int32_t size;
        if (s < 0 || !expect(a, &p, ',') || !number(&p, &size)) {
            error(a, "bad %s", d);
            return;
        }
        symbol_t *y = &a->syms[s];
        uint32_t al = 1;
        while (al < 8 && al < (uint32_t)size) al *= 2;
        if (d[1] == 'c') {
            if (a->pass == 1) {
                y->sec = SYM_COMMON, y->value = (uint32_t)size, y->align = al, y->global = 1, y->defined = 1;
            }
        } else if (a->pass == 1) {
            /* a local one: in .bss */
            const int keep = a->cur;
            a->cur = S_BSS;
            align_to(a, al);
            y->sec = S_BSS, y->value = a->sec[S_BSS].size, y->defined = 1;
            emit(a, NULL, (uint32_t)size);
            a->cur = keep;
        } else {
            const int keep = a->cur;
            a->cur = S_BSS;
            align_to(a, al);
            emit(a, NULL, (uint32_t)size);
            a->cur = keep;
        }
    } else if (!strcmp(d, ".code") || !strcmp(d, ".file") || !strcmp(d, ".ident") || !strcmp(d, ".thumb") ||
               !strcmp(d, ".syntax") || !strcmp(d, ".type") || !strcmp(d, ".size")) {
        /* nothing to do */
    } else {
        error(a, "unknown directive %s", d);
    }
}

/* ---- a line ---- */

static void define_label(as_t *a, const char *name, size_t n) {
    const int s = find_sym(a, name, n);
    symbol_t *y = &a->syms[s];
    if (a->pass == 1) {
        if (y->defined) error(a, "%s defined twice", NAME(a, s));
        y->sec = a->cur, y->value = a->sec[a->cur].size, y->defined = 1;
        if (a->thumb_func) y->func = 1;
    } else if (y->value != a->sec[a->cur].size) {
        error(a, "internal: %s moved between the passes", NAME(a, s));
    }
    a->thumb_func = 0;
}

static void line(as_t *a, const char *p) {
    p = skip(p);
    /* labels */
    for (;;) {
        const char *s = p;
        while (is_sym_char((unsigned char)*p)) p++;
        if (p > s && *p == ':') {
            define_label(a, s, (size_t)(p - s));
            p = skip(p + 1);
        } else {
            p = s;
            break;
        }
    }
    if (!*p || *p == '@' || *p == '\n') return;
    char op[16];
    int n = 0;
    while (*p && !isspace((unsigned char)*p) && n < 15) op[n++] = (char)tolower((unsigned char)*p++);
    op[n] = 0;
    if (op[0] == '.') directive(a, op, p);
    else instruction(a, op, p);
}

/* GNU as rounds the code up to its alignment with nops */
static void pad_sections(as_t *a) {
    const int keep = a->cur;
    a->cur = S_TEXT;
    align_to(a, a->sec[S_TEXT].align ? a->sec[S_TEXT].align : 1);
    a->cur = keep;
}

static void pass(as_t *a, const char *src) {
    for (int i = 0; i < NSEC; i++) a->sec[i].size = 0;
    a->cur = S_TEXT, a->line = 0, a->thumb_func = 0;
    char buf[1024];
    const char *p = src;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        a->line++;
        if (n >= sizeof buf) {
            error(a, "line too long");
            n = sizeof buf - 1;
        }
        memcpy(buf, p, n);
        buf[n] = 0;
        line(a, buf);
        p += e ? n + 1 : n;
    }
    pad_sections(a);
}

/* ---- the ELF object ---- */

typedef struct {
    uint8_t *p;
    uint32_t n, cap;
} buf_t;

static void put(buf_t *b, const void *p, uint32_t n) {
    if (b->n + n > b->cap) {
        uint32_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->n + n) cap *= 2;
        b->p = realloc(b->p, cap);
        b->cap = cap;
    }
    if (p) memcpy(b->p + b->n, p, n);
    else memset(b->p + b->n, 0, n);
    b->n += n;
}

static uint32_t put_str(buf_t *b, const char *s) {
    const uint32_t at = b->n;
    put(b, s, (uint32_t)strlen(s) + 1);
    return at;
}

static void pad4(buf_t *b) {
    while (b->n & 3) put(b, NULL, 1);
}

typedef struct {
    uint32_t name, type, flags, addr, offset, size, link, info, addralign, entsize;
} shdr_t;

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static int write_elf(as_t *a, uint8_t **out, uint32_t *outlen) {
    /* section numbers: 1..4 the contents, then .rel.*, .symtab, .strtab, .shstrtab */
    enum { SH_TEXT = 1, SH_DATA, SH_BSS, SH_RODATA, SH_REL0 };
    int relsec[NSEC], nsh = SH_REL0;
    for (int i = 0; i < NSEC; i++) {
        relsec[i] = 0;
        for (int r = 0; r < a->nrel; r++)
            if (a->rel[r].sec == i) {
                relsec[i] = nsh++;
                break;
            }
    }
    const int sh_symtab = nsh++, sh_strtab = nsh++, sh_shstrtab = nsh++;

    /* the symbol table: null, the section symbols, the local symbols, the global ones */
    buf_t strtab = {0}, symtab = {0};
    put(&strtab, NULL, 1);
    put(&symtab, NULL, 16);
    int nsym = 1;
    for (int i = 0; i < NSEC; i++) {
        uint8_t e[16] = {0};
        e[12] = 3;   /* STB_LOCAL, STT_SECTION */
        e[14] = (uint8_t)(SH_TEXT + i);
        put(&symtab, e, 16);
        nsym++;
    }
    int first_global = 0;
    for (int g = 0; g < 2; g++) {
        if (g == 1) first_global = nsym;
        for (int i = 0; i < a->nsyms; i++) {
            symbol_t *s = &a->syms[i];
            if (is_local_label(NAME(a, i))) continue;
            const int global = s->global || !s->defined;
            if (global != g) continue;
            if (!s->defined && !s->used && !s->global) continue;
            uint8_t e[16] = {0};
            le32(e, put_str(&strtab, NAME(a, i)));
            uint32_t value = s->value;
            uint16_t shndx = 0;
            if (s->sec == SYM_COMMON) shndx = 0xFFF2, value = s->align, le32(e + 8, s->value);
            else if (s->defined) shndx = (uint16_t)(SH_TEXT + s->sec);
            if (s->func && s->defined && s->sec == S_TEXT) value |= 1;
            le32(e + 4, value);
            const uint8_t type = s->sec == SYM_COMMON ? 1 : s->func ? 2 : (s->defined ? 1 : 0);
            e[12] = (uint8_t)((global ? 1 : 0) << 4 | type);
            e[14] = (uint8_t)shndx, e[15] = (uint8_t)(shndx >> 8);
            put(&symtab, e, 16);
            s->index = nsym++;
        }
    }

    /* local labels a relocation needs (a branch or a .word to another section's .L label) */
    for (int r = 0; r < a->nrel; r++) {
        const reloc_t *x = &a->rel[r];
        if (x->sym >= 0 && is_local_label(NAME(a, x->sym))) {
            a->line = 0;
            error(a, "relocation against the local label %s", NAME(a, x->sym));
        }
    }
    if (a->errors) {
        free(strtab.p), free(symtab.p);
        return -1;
    }

    buf_t o = {0};
    put(&o, NULL, 52);
    shdr_t sh[16];
    memset(sh, 0, sizeof sh);
    buf_t shstr = {0};
    put(&shstr, NULL, 1);
    for (int i = 0; i < NSEC; i++) {
        section_t *s = &a->sec[i];
        shdr_t *h = &sh[SH_TEXT + i];
        h->name = put_str(&shstr, sec_name[i]);
        h->type = i == S_BSS ? 8 : 1;
        h->flags = i == S_TEXT ? 6 : i == S_RODATA ? 2 : 3;
        h->addralign = s->align ? s->align : 1;
        if (i == S_TEXT && h->addralign < 2) h->addralign = 2;
        h->size = s->size;
        if (i != S_BSS) {
            while (o.n % h->addralign) put(&o, NULL, 1);
            h->offset = o.n;
            put(&o, s->data, s->size);
        } else {
            h->offset = o.n;
        }
    }
    for (int i = 0; i < NSEC; i++) {
        if (!relsec[i]) continue;
        pad4(&o);
        shdr_t *h = &sh[relsec[i]];
        char nm[24];
        snprintf(nm, sizeof nm, ".rel%s", sec_name[i]);
        h->name = put_str(&shstr, nm);
        h->type = 9, h->flags = 0x40, h->link = (uint32_t)sh_symtab, h->info = (uint32_t)(SH_TEXT + i);
        h->addralign = 4, h->entsize = 8, h->offset = o.n;
        for (int r = 0; r < a->nrel; r++) {
            const reloc_t *x = &a->rel[r];
            if (x->sec != i) continue;
            const int symi = x->sym >= 0 ? a->syms[x->sym].index : 1 + (-1 - x->sym);
            uint8_t e[8];
            le32(e, x->offset);
            le32(e + 4, (uint32_t)symi << 8 | (uint32_t)x->type);
            put(&o, e, 8);
        }
        h->size = o.n - h->offset;
    }
    pad4(&o);
    sh[sh_symtab].name = put_str(&shstr, ".symtab");
    sh[sh_symtab].type = 2, sh[sh_symtab].offset = o.n, sh[sh_symtab].size = symtab.n;
    sh[sh_symtab].link = (uint32_t)sh_strtab, sh[sh_symtab].info = (uint32_t)first_global;
    sh[sh_symtab].addralign = 4, sh[sh_symtab].entsize = 16;
    put(&o, symtab.p, symtab.n);
    sh[sh_strtab].name = put_str(&shstr, ".strtab");
    sh[sh_strtab].type = 3, sh[sh_strtab].offset = o.n, sh[sh_strtab].size = strtab.n, sh[sh_strtab].addralign = 1;
    put(&o, strtab.p, strtab.n);
    sh[sh_shstrtab].name = put_str(&shstr, ".shstrtab");
    sh[sh_shstrtab].type = 3, sh[sh_shstrtab].offset = o.n, sh[sh_shstrtab].addralign = 1;
    sh[sh_shstrtab].size = shstr.n;
    put(&o, shstr.p, shstr.n);
    pad4(&o);
    const uint32_t shoff = o.n;
    for (int i = 0; i < nsh; i++) {
        uint8_t e[40];
        const uint32_t *f = &sh[i].name;
        for (int k = 0; k < 10; k++) le32(e + 4 * k, f[k]);
        put(&o, e, 40);
    }
    /* the ELF header */
    uint8_t *h = o.p;
    memcpy(h, "\177ELF\1\1\1", 7);
    h[16] = 1, h[18] = 40;                 /* ET_REL, EM_ARM */
    h[20] = 1;                             /* EV_CURRENT */
    le32(h + 32, shoff);
    le32(h + 36, 0x05000000);              /* EABI version 5 */
    h[40] = 52;                            /* e_ehsize */
    h[46] = 40;                            /* e_shentsize */
    h[48] = (uint8_t)nsh;
    h[50] = (uint8_t)sh_shstrtab;
    free(strtab.p), free(symtab.p), free(shstr.p);
    *out = o.p, *outlen = o.n;
    return 0;
}

/* ---- the entry ---- */

int fkas_assemble(const char *src, const char *name, uint8_t **obj, uint32_t *objlen, char **errors) {
    as_t a;
    memset(&a, 0, sizeof a);
    for (int i = 0; i < HASH; i++) a.hash[i] = -1;
    a.file = name ? name : "<input>";
    a.pass = 1;
    pass(&a, src);
    for (int i = 0; i < NSEC; i++) a.sec[i].align = a.sec[i].align ? a.sec[i].align : 1;
    if (!a.errors) {
        a.pass = 2;
        pass(&a, src);
    }
    int r = -1;
    if (!a.errors) r = write_elf(&a, obj, objlen);
    free(a.syms), free(a.names), free(a.rel);
    for (int i = 0; i < NSEC; i++) free(a.sec[i].data);
    if (errors) *errors = a.err;
    else free(a.err);
    return r;
}
