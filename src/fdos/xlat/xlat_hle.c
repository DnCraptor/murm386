#include "xlat_hle.h"

#if XLAT_HLE
/* Audited code, no assumed program addresses. Admission is decided offline:
 * only functions with enough work to amortize the bridge belong here. */
enum { HLE_SHL, HLE_SHR, HLE_SAR };
static const struct {
    uint8_t sig[XLAT_HLE_MAX_SIGNATURE_BYTES];
    uint8_t len, op, far_ret;
    uint8_t variable_lo, variable_hi; /* half-open operand range */
} catalogue[] = {
    {{0x32,0xed,0xe3,0x06,0xd1,0xe0,0xd1,0xd2,0xe2,0xfa,0xc3},11,HLE_SHL,0,0,0},
    {{0x32,0xed,0xe3,0x06,0xd1,0xe0,0xd1,0xd2,0xe2,0xfa,0xcb},11,HLE_SHL,1,0,0},
    {{0x32,0xed,0xe3,0x06,0xd1,0xea,0xd1,0xd8,0xe2,0xfa,0xcb},11,HLE_SHR,1,0,0},
    {{0x32,0xed,0xe3,0x06,0xd1,0xfa,0xd1,0xd8,0xe2,0xfa,0xcb},11,HLE_SAR,1,0,0},
    /* ID 5 retired: leave the eight-instruction stack check to ordinary JIT. */
    {{0},0,0,0,0,0},
    /* Microsoft C near strcmp and strlen; complete bodies including RET. */
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8b,0xde,0x8c,0xd8,0x8e,0xc0,0x8b,0x76,0x04,0x8b,0x7e,0x06,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x2b,0xf9,0xf3,0xa6,0x74,0x05,0x1b,0xc0,0x1d,0xff,0xff,0x8b,0xf3,0x8b,0xfa,0x5d,0xc3},43,0,0,0,0},
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8c,0xd8,0x8e,0xc0,0x8b,0x7e,0x04,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x49,0x91,0x8b,0xfa,0x5d,0xc3},27,0,0,0,0},
    /* Microsoft C signed long divide (near/far), signed long remainder (far). */
    {{
        0x55,0x8b,0xec,0x57,0x56,0x53,0x33,0xff,0x8b,0x46,0x06,0x0b,0xc0,0x7d,0x11,0x47,
        0x8b,0x56,0x04,0xf7,0xd8,0xf7,0xda,0x1d,0x00,0x00,0x89,0x46,0x06,0x89,0x56,0x04,
        0x8b,0x46,0x0a,0x0b,0xc0,0x7d,0x11,0x47,0x8b,0x56,0x08,0xf7,0xd8,0xf7,0xda,0x1d,
        0x00,0x00,0x89,0x46,0x0a,0x89,0x56,0x08,0x0b,0xc0,0x75,0x15,0x8b,0x4e,0x08,0x8b,
        0x46,0x06,0x33,0xd2,0xf7,0xf1,0x8b,0xd8,0x8b,0x46,0x04,0xf7,0xf1,0x8b,0xd3,0xeb,
        0x38,0x8b,0xd8,0x8b,0x4e,0x08,0x8b,0x56,0x06,0x8b,0x46,0x04,0xd1,0xeb,0xd1,0xd9,
        0xd1,0xea,0xd1,0xd8,0x0b,0xdb,0x75,0xf4,0xf7,0xf1,0x8b,0xf0,0xf7,0x66,0x0a,0x91,
        0x8b,0x46,0x08,0xf7,0xe6,0x03,0xd1,0x72,0x0c,0x3b,0x56,0x06,0x77,0x07,0x72,0x06,
        0x3b,0x46,0x04,0x76,0x01,0x4e,0x33,0xd2,0x96,0x4f,0x75,0x07,0xf7,0xda,0xf7,0xd8,
        0x83,0xda,0x00,0x5b,0x5e,0x5f,0x8b,0xe5,0x5d,0xc2,0x08,0x00
    },156,0,0,0,0},
    {{
        0x55,0x8b,0xec,0x57,0x56,0x53,0x33,0xff,0x8b,0x46,0x08,0x0b,0xc0,0x7d,0x11,0x47,
        0x8b,0x56,0x06,0xf7,0xd8,0xf7,0xda,0x1d,0x00,0x00,0x89,0x46,0x08,0x89,0x56,0x06,
        0x8b,0x46,0x0c,0x0b,0xc0,0x7d,0x11,0x47,0x8b,0x56,0x0a,0xf7,0xd8,0xf7,0xda,0x1d,
        0x00,0x00,0x89,0x46,0x0c,0x89,0x56,0x0a,0x0b,0xc0,0x75,0x15,0x8b,0x4e,0x0a,0x8b,
        0x46,0x08,0x33,0xd2,0xf7,0xf1,0x8b,0xd8,0x8b,0x46,0x06,0xf7,0xf1,0x8b,0xd3,0xeb,
        0x38,0x8b,0xd8,0x8b,0x4e,0x0a,0x8b,0x56,0x08,0x8b,0x46,0x06,0xd1,0xeb,0xd1,0xd9,
        0xd1,0xea,0xd1,0xd8,0x0b,0xdb,0x75,0xf4,0xf7,0xf1,0x8b,0xf0,0xf7,0x66,0x0c,0x91,
        0x8b,0x46,0x0a,0xf7,0xe6,0x03,0xd1,0x72,0x0c,0x3b,0x56,0x08,0x77,0x07,0x72,0x06,
        0x3b,0x46,0x06,0x76,0x01,0x4e,0x33,0xd2,0x96,0x4f,0x75,0x07,0xf7,0xda,0xf7,0xd8,
        0x83,0xda,0x00,0x5b,0x5e,0x5f,0x8b,0xe5,0x5d,0xca,0x08,0x00
    },156,0,0,0,0},
    {{
        0x55,0x8b,0xec,0x53,0x57,0x33,0xff,0x8b,0x46,0x08,0x0b,0xc0,0x7d,0x11,0x47,0x8b,
        0x56,0x06,0xf7,0xd8,0xf7,0xda,0x1d,0x00,0x00,0x89,0x46,0x08,0x89,0x56,0x06,0x8b,
        0x46,0x0c,0x0b,0xc0,0x7d,0x10,0x8b,0x56,0x0a,0xf7,0xd8,0xf7,0xda,0x1d,0x00,0x00,
        0x89,0x46,0x0c,0x89,0x56,0x0a,0x0b,0xc0,0x75,0x18,0x8b,0x4e,0x0a,0x8b,0x46,0x08,
        0x33,0xd2,0xf7,0xf1,0x8b,0x46,0x06,0xf7,0xf1,0x8b,0xc2,0x33,0xd2,0x4f,0x79,0x43,
        0xeb,0x48,0x8b,0xd8,0x8b,0x4e,0x0a,0x8b,0x56,0x08,0x8b,0x46,0x06,0xd1,0xeb,0xd1,
        0xd9,0xd1,0xea,0xd1,0xd8,0x0b,0xdb,0x75,0xf4,0xf7,0xf1,0x8b,0xc8,0xf7,0x66,0x0c,
        0x91,0xf7,0x66,0x0a,0x03,0xd1,0x72,0x0c,0x3b,0x56,0x08,0x77,0x07,0x72,0x0b,0x3b,
        0x46,0x06,0x76,0x06,0x2b,0x46,0x0a,0x1b,0x56,0x0c,0x2b,0x46,0x06,0x1b,0x56,0x08,
        0x4f,0x79,0x07,0xf7,0xda,0xf7,0xd8,0x83,0xda,0x00,0x5f,0x5b,0x8b,0xe5,0x5d,0xca,
        0x08,0x00
    },162,0,0,0,0},
    /* Shared Huffman decode loop: no relocation operands. */
    {{0x84, 0xcd, 0x75, 0x09, 0x36, 0x8b, 0x17, 0xd0, 0xe1, 0x72, 0x0a, 0x73, 0x0d, 0x36, 0x8b, 0x57, 0x02, 0xd0, 0xe1, 0x73, 0x05, 0x8a, 0x2c, 0x46, 0xb1, 0x01, 0x08, 0xf6, 0x74, 0x04, 0x89, 0xd3, 0xeb, 0xde, 0x26, 0x88, 0x15, 0x47, 0x8b, 0x5e, 0xf4, 0x39, 0xc7, 0x75, 0xd3},45,0,0,0,0},
    /* Microsoft C near/far strcpy, far strcmp and far strlen. */
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8b,0xde,0x8b,0x76,0x06,0x8b,0xfe,0x8c,0xd8,0x8e,0xc0,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x8b,0x7e,0x04,0x8b,0xc7,0xa8,0x01,0x74,0x02,0xa4,0x49,0xd1,0xe9,0xf3,0xa5,0x13,0xc9,0xf3,0xa4,0x8b,0xf3,0x8b,0xfa,0x5d,0xc3},50,0,0,0,0},
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8b,0xde,0x1e,0xc5,0x76,0x0a,0x8b,0xfe,0x8c,0xd8,0x8e,0xc0,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0xc4,0x7e,0x06,0x8b,0xc7,0xa8,0x01,0x74,0x02,0xa4,0x49,0xd1,0xe9,0xf3,0xa5,0x13,0xc9,0xf3,0xa4,0x8b,0xf3,0x8b,0xfa,0x1f,0x8c,0xc2,0x5d,0xcb},54,0,1,0,0},
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8b,0xde,0x1e,0xc5,0x76,0x06,0xc4,0x7e,0x0a,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x2b,0xf9,0xf3,0xa6,0x74,0x05,0x1b,0xc0,0x1d,0xff,0xff,0x1f,0x8b,0xf3,0x8b,0xfa,0x5d,0xcb},41,0,1,0,0},
    {{0x55,0x8b,0xec,0x8b,0xd7,0xc4,0x7e,0x06,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x49,0x91,0x8b,0xfa,0x5d,0xcb},23,0,1,0,0},
};
_Static_assert(sizeof(catalogue)/sizeof(catalogue[0]) == XLAT_HLE_KINDS, "HLE IDs");

unsigned xlat_hle_length(unsigned kind)
{
    return kind && kind <= XLAT_HLE_KINDS ? catalogue[kind-1u].len : 0u;
}

static inline __attribute__((always_inline)) bool signature_matches(const uint8_t *p, unsigned available, unsigned kind)
{
    if (!kind || kind > XLAT_HLE_KINDS)
        return false;
    const unsigned i = kind - 1u;
    const unsigned len = catalogue[i].len;
    if (!len || len > available)
        return false;
    unsigned j = 0;
    /* Active signatures have no variable bytes. Compare words with
     * unaligned-safe loads; never read beyond the end of either signature. */
    if (catalogue[i].variable_lo == catalogue[i].variable_hi) {
        for (; j + 4u <= len; j += 4u) {
            uint32_t a, b;
            __builtin_memcpy(&a, p + j, 4u);
            __builtin_memcpy(&b, catalogue[i].sig + j, 4u);
            if (a != b) return false;
        }
    }
    for (; j < len; ++j) {
        if (j >= catalogue[i].variable_lo && j < catalogue[i].variable_hi)
            continue;
        if (p[j] != catalogue[i].sig[j]) return false;
    }
    return true;
}

unsigned xlat_hle_lookup(const uint8_t *p, unsigned available)
{
    for (unsigned kind = 1; kind <= XLAT_HLE_KINDS; ++kind)
        if (signature_matches(p, available, kind))
            return kind;
    return 0;
}

/* Every cold HLE call of a known binding (xlat_run). */
bool XLAT_SRAM9_FN(xlat_hle_matches)(const uint8_t *mem, uint32_t size, uint32_t key, unsigned kind)
{
    const uint32_t ip = (uint16_t)key;
    const uint32_t at = ((key >> 16) << 4) + ip;
    if (!mem || at >= size)
        return false;
    uint32_t available = size - at;
    if (available > 0x10000u - ip)
        available = 0x10000u - ip;
    return signature_matches(mem + at, available, kind);
}

static inline __attribute__((always_inline)) uint16_t hle_word(const uint8_t *p)
{
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t shift_before_last(uint32_t v, unsigned n, unsigned op)
{
    if (!n)
        return v;
    const bool sign = op == HLE_SAR && (v & 0x80000000u);
    if (n >= 32u)
        return sign ? UINT32_MAX : 0u;
    if (op == HLE_SHL)
        return v << n;
    return (v >> n) | (sign ? UINT32_MAX << (32u - n) : 0u);
}

/* Direct conventional RAM only. Do not bypass VGA/EMS/UMB mappings or
 * segment wrapping. The caller has already synchronized guest registers. */
static inline __attribute__((always_inline)) bool hle_direct(const xlat_rt_t *rt, uint32_t base, unsigned off, unsigned len)
{
    const uint32_t at = base + off;
    return len && off <= 0xffffu && len <= 0x10000u - off &&
           at < rt->mem_size && len <= rt->mem_size - at &&
           at < 0xa0000u && len <= 0xa0000u - at && xlat_code_direct(at, len);
}

static inline __attribute__((always_inline)) bool hle_ready(const xlat_rt_t *rt, unsigned cost)
{
    return rt->budget >= (int32_t)cost && !*rt->intr && !(rt->eflags & 0x100u) &&
           (!rt->wall_deadline || (int32_t)(*rt->clock - rt->wall_deadline) < 0);
}

static inline __attribute__((always_inline)) void hle_put16(xlat_rt_t *rt, unsigned reg, uint16_t v)
{
    rt->gpr[reg] = (rt->gpr[reg] & 0xffff0000u) | v;
}

/* Subtract flags, same lazy representation as XRIP's sub_flags(). */
static inline __attribute__((always_inline)) void hle_sub_flags(xlat_rt_t *rt, unsigned bits, uint32_t a, uint32_t b)
{
    const unsigned sh = 32u - bits;
    rt->lazy_dst = a << sh;
    rt->lazy_src = (~b) << sh;
    rt->lazy_result = (a - b) << sh;
    rt->lazy_cf = a < b;
    rt->lazy_op = (uint8_t)((2u << 5) | sh);
}

#define HLE_STRING_MAX 256u
/* A bounded preflight scan. Reject aliases with the PUSH BP slot instead
 * of speculating about the modified input. No guest writes until commit. */
static unsigned hle_string_room(const xlat_rt_t *rt, unsigned off, uint32_t push)
{
    const uint32_t ds = rt->seg_base[3], at = ds + off;
    if (at >= rt->mem_size || at >= 0xa0000u || (at >= push && at < push + 2u))
        return 0;
    uint32_t n = 0x10000u - off;
    if (n > HLE_STRING_MAX) n = HLE_STRING_MAX;
    if (n > rt->mem_size - at) n = rt->mem_size - at;
    if (n > 0xa0000u - at) n = 0xa0000u - at;
    if (at < push && n > push - at) n = push - at;
    return n && xlat_code_direct(at, n) ? n : 0;
}

static bool hle_string(xlat_rt_t *rt, bool compare)
{
    const unsigned sp = (uint16_t)rt->gpr[4];
    const uint32_t ss = rt->seg_base[2], ds = rt->seg_base[3];
    const unsigned frame = compare ? 6u : 4u;
    const unsigned base_cost = compare ? 19u : 15u;
    if ((rt->eflags & 0x400u) || !hle_ready(rt, base_cost) || sp < 2u ||
        !hle_direct(rt, ss, sp-2u, frame+2u))
        return false;
    const uint32_t push = ss + sp - 2u;
    const uint32_t code = rt->seg_base[1] + (uint16_t)rt->ip;
    const unsigned code_len = compare ? 43u : 27u;
    if (push < code + code_len && push + 2u > code)
        return false; /* PUSH must not modify the recognized instructions */
    const uint16_t ret = hle_word(rt->mem + ss + sp);
    const unsigned first = hle_word(rt->mem + ss + sp + 2u);
    const unsigned second = compare ? hle_word(rt->mem + ss + sp + 4u) : first;
    const unsigned room = hle_string_room(rt, second, push);
    if (!room)
        return false;
    const uint8_t *s = rt->mem + ds + second;
    unsigned scan = 0;
    while (scan < room && s[scan]) {
        ++scan;
        if ((scan & 31u) == 0 && !hle_ready(rt, base_cost + scan))
            return false;
    }
    if (scan == room)
        return false;
    ++scan; /* include terminating NUL */
    unsigned compared = 0, a = 0, b = 0;
    if (compare) {
        const unsigned left_room = hle_string_room(rt, first, push);
        if (!left_room)
            return false;
        const uint8_t *left = rt->mem + ds + first;
        do {
            if (compared == left_room)
                return false;
            a = left[compared]; b = s[compared];
            ++compared;
            if ((compared & 31u) == 0 && !hle_ready(rt, base_cost + scan + compared))
                return false;
        } while (a == b && compared < scan);
    }
    /* Count REP elements as work, as the scalar string helper does. */
    const unsigned cost = base_cost + scan + compared + (compare && a != b ? 2u : 0u);
    if (!hle_ready(rt, cost))
        return false;

    /* Commit the stack write made by PUSH BP, even though POP BP restores
     * the register. The ordinary write notification invalidates other code. */
    const uint16_t bp = (uint16_t)rt->gpr[5];
    rt->mem[push] = (uint8_t)bp;
    rt->mem[push+1u] = (uint8_t)(bp >> 8);
    xlat_note_host_write(push, 2u);
    hle_put16(rt, 2, (uint16_t)rt->gpr[7]); /* saved DI in DX */
    if (compare) {
        hle_put16(rt, 3, (uint16_t)rt->gpr[6]); /* saved SI in BX */
        hle_put16(rt, 1, (uint16_t)(scan - compared));
        hle_put16(rt, 0, a == b ? 0u : a < b ? 0xffffu : 1u);
        if (a == b) {
            hle_sub_flags(rt, 8, a, b);
        } else {
            /* Last SBB AX,-1: CF=AF=1, OF=ZF=0; PF/SF from result. */
            rt->lazy_op = 0;
            rt->lazy_cf = 1;
            rt->eflags = (rt->eflags & ~0x8d5u) | 0x11u | (a < b ? 0x84u : 0u);
        }
    } else {
        hle_put16(rt, 0, (uint16_t)(scan - 1u));
        hle_put16(rt, 1, 0u);
        /* DEC CX after NOT CX; CF is zero from the successful SCAS. */
        hle_sub_flags(rt, 16, scan, 1u);
    }
    rt->seg_base[0] = ds;
    hle_put16(rt, 4, (uint16_t)(sp + 2u));
    rt->ip = ret;
    rt->budget -= (int32_t)cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
}

/* Microsoft C signed long division and remainder. The original normalizes
 * both operands one bit at a time before a 16-bit DIV. Compute the exact
 * same normalized quotient estimate with CLZ and a 32-bit divide, then
 * reproduce its correction and all externally visible state. */
static inline __attribute__((always_inline)) void hle_write16(xlat_rt_t *rt, uint32_t at, uint16_t v)
{
    rt->mem[at] = (uint8_t)v;
    rt->mem[at+1u] = (uint8_t)(v >> 8);
}

static unsigned hle_szp16(uint16_t v)
{
    unsigned p = v & 255u;
    p ^= p >> 4;
    return (v & 0x8000u ? 0x80u : 0u) | (!v ? 0x40u : 0u) |
           ((0x9669u >> (p & 15u)) & 1u ? 4u : 0u);
}

/* Flags of the last DEC DI (preserving CF), or of the final SBB DX,0
 * after the two NEG instructions. No dependence on undefined DIV flags:
 * both short paths clear DX with XOR, and DIV leaves FLAGS in XRIP. */
static unsigned hle_dec_flags(unsigned di, bool carry)
{
    const uint16_t v = (uint16_t)(di - 1u);
    return hle_szp16(v) | (carry ? 1u : 0u) | (!(di & 15u) ? 16u : 0u);
}

static unsigned hle_neg32_flags(uint32_t before)
{
    const uint16_t hi = (uint16_t)(0u - (before >> 16));
    const unsigned borrow = (uint16_t)before != 0;
    const uint16_t v = (uint16_t)(hi - borrow);
    return hle_szp16(v) | (hi < borrow ? 1u : 0u) |
           ((hi ^ v ^ borrow) & 16u) |
           ((hi ^ v) & hi & 0x8000u ? 0x800u : 0u);
}

static bool hle_long_div(xlat_rt_t *rt, unsigned kind)
{
    const bool rem = kind == XLAT_HLE_LREM_FAR;
    const unsigned retbytes = kind == XLAT_HLE_LDIV_NEAR ? 2u : 4u;
    const unsigned saved = rem ? 6u : 8u;
    const unsigned sp = (uint16_t)rt->gpr[4];
    const uint32_t ss = rt->seg_base[2];
    if (sp < saved || !hle_ready(rt, 1u) ||
        !hle_direct(rt, ss, sp-saved, saved+retbytes+8u))
        return false;
    const uint32_t frame = ss + sp - saved;
    const uint32_t arg = ss + sp + retbytes;
    const uint32_t code = rt->seg_base[1] + (uint16_t)rt->ip;
    /* Reject aliases with the recognized body before any write. */
    if (frame < code + xlat_hle_length(kind) && arg + 8u > code)
        return false;
    const uint32_t x = hle_word(rt->mem+arg) | (uint32_t)hle_word(rt->mem+arg+2u)<<16;
    const uint32_t y = hle_word(rt->mem+arg+4u) | (uint32_t)hle_word(rt->mem+arg+6u)<<16;
    const bool nx = (x >> 31) != 0, ny = (y >> 31) != 0;
    const uint32_t a = nx ? 0u-x : x, b = ny ? 0u-y : y;
    if (!b)
        return false; /* let the actual DIV raise #DE */
    const unsigned di = (unsigned)nx + (rem ? 0u : (unsigned)ny);
    unsigned cost, flags;
    uint32_t result, cx;
    if (b <= 0xffffu) {
        const uint32_t q = a / b;
        const uint32_t r = a - q*b;
        cx = b;
        result = rem ? r : q;
        cost = (rem ? 28u : 31u) + 7u*nx + (rem ? 6u : 7u)*ny;
        flags = hle_dec_flags(di, false);
        if (rem ? nx : nx != ny) {
            flags = hle_neg32_flags(result);
            result = 0u-result;
            cost += 3u;
        } else if (rem) {
            ++cost; /* positive remainder path jumps over NEG */
        }
    } else {
        const unsigned shift = 16u - (unsigned)__builtin_clz(b);
        const uint32_t estimate = (a >> shift) / (b >> shift);
        const uint64_t product = (uint64_t)estimate*b;
        const uint32_t hi = (uint32_t)(product >> 16), ah = a >> 16;
        const bool correction = product > a;
        /* CX is the low word of the first (estimate * high divisor) MUL,
         * even when the estimate is subsequently decremented. */
        cx = (uint16_t)(estimate * (b >> 16));
        const uint32_t q = estimate - correction;
        const uint32_t r = a - q*b;
        const unsigned cmp_cost = hi > 0xffffu ? 0u : hi > ah ? 2u : hi < ah ? 3u : 5u;
        cost = (rem ? 33u : 36u) + 7u*nx + (rem ? 6u : 7u)*ny +
               6u*shift + cmp_cost + (rem ? 2u : 1u)*correction;
        if (rem) {
            /* The original subtracts dividend from corrected product;
             * DEC DI preserves that borrow, then positive dividends negate. */
            result = 0u-r;
            flags = hle_dec_flags(di, r != 0u);
            if (!nx) {
                flags = hle_neg32_flags(result);
                result = 0u-result;
                cost += 3u;
            }
        } else {
            result = q;
            flags = hle_dec_flags(di, false);
            if (nx != ny) {
                flags = hle_neg32_flags(result);
                result = 0u-result;
                cost += 3u;
            }
        }
    }
    if (!hle_ready(rt, cost))
        return false;
    const uint16_t ip = hle_word(rt->mem+ss+sp);
    const uint16_t cs = retbytes == 4u ? hle_word(rt->mem+ss+sp+2u) : rt->cs;
    /* Reproduce all PUSH writes and the in-place normalization of negative
     * arguments, although RET discards the frame and both arguments. */
    hle_write16(rt, ss+sp-2u, (uint16_t)rt->gpr[5]);
    hle_write16(rt, ss+sp-4u, (uint16_t)rt->gpr[rem ? 3 : 7]);
    hle_write16(rt, ss+sp-6u, (uint16_t)rt->gpr[rem ? 7 : 6]);
    if (!rem)
        hle_write16(rt, ss+sp-8u, (uint16_t)rt->gpr[3]);
    if (nx) {
        hle_write16(rt, arg, (uint16_t)a);
        hle_write16(rt, arg+2u, (uint16_t)(a >> 16));
    }
    if (ny) {
        hle_write16(rt, arg+4u, (uint16_t)b);
        hle_write16(rt, arg+6u, (uint16_t)(b >> 16));
    }
    xlat_note_host_write(frame, saved);
    if (nx) xlat_note_host_write(arg, 4u);
    if (ny) xlat_note_host_write(arg+4u, 4u);
    hle_put16(rt, 0, (uint16_t)result);
    hle_put16(rt, 2, (uint16_t)(result >> 16));
    hle_put16(rt, 1, (uint16_t)cx);
    hle_put16(rt, 4, (uint16_t)(sp+retbytes+8u));
    rt->lazy_op = 0;
    rt->lazy_cf = flags & 1u;
    rt->eflags = (rt->eflags & ~0x8d5u) | flags;
    rt->ip = ip;
    rt->cs = cs;
    rt->seg_base[1] = (uint32_t)cs << 4;
    rt->budget -= (int32_t)cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
}

/* Identical bounded Huffman loop in independently compiled 8086/186
 * resource decoders. Entry/exit are loop boundaries, not CALL/RET.
 * Table words are live SS offsets (not original on-disk node indices). */
#define HLE_HUFF_BYTES 64u
#define HLE_HUFF_INPUT 128u
#define HLE_HUFF_TREE 1020u

typedef struct {
    uint16_t next;
    uint8_t bits, cost;
} hle_huff_prefix_t;

static inline __attribute__((always_inline)) bool hle_overlap(uint32_t a, unsigned n, uint32_t b, unsigned m)
{
    return a < b + m && b < a + n;
}

/* Bound reads before inspecting any string. Saved BP/DS must not alias
 * input: the original PUSH instructions precede the scan. */
static inline __attribute__((always_inline)) unsigned hle_string_window(const xlat_rt_t *rt, uint32_t base,
                                  unsigned off, uint32_t saved_at, unsigned saved)
{
    const uint32_t at = base + off;
    if (at >= rt->mem_size || at >= 0xa0000u ||
        (at >= saved_at && at < saved_at + saved))
        return 0;
    unsigned n = 0x10000u - off;
    if (n > HLE_STRING_MAX) n = HLE_STRING_MAX;
    if (n > rt->mem_size - at) n = rt->mem_size - at;
    if (n > 0xa0000u - at) n = 0xa0000u - at;
    if (at < saved_at && n > saved_at - at) n = saved_at - at;
    return hle_direct(rt, base, off, n) ? n : 0;
}

/* Complete identified CRT bodies. The near and far ABIs share the scan,
 * copy/compare and commit paths, not the caller's address or application.
 * Reject overlap rather than changing the semantics of forward MOVS. */
/* Guest-to-guest copy without the flash-resident libc memcpy. The loop is
 * kept as written (no-tree-loop-distribute-patterns). */
static inline __attribute__((always_inline)) void hle_copy(uint8_t *d, const uint8_t *s, unsigned n)
{
    for (; n >= 4u; n -= 4u, d += 4u, s += 4u) {
        uint32_t w;
        __builtin_memcpy(&w, s, 4u);
        __builtin_memcpy(d, &w, 4u);
    }
    for (; n; --n)
        *d++ = *s++;
}

static bool __attribute__((optimize("no-tree-loop-distribute-patterns")))
XLAT_SRAM9_FN(hle_string_extended)(xlat_rt_t *rt, unsigned kind)
{
    const bool far = kind != XLAT_HLE_STRCPY_NEAR;
    const bool copy = kind == XLAT_HLE_STRCPY_NEAR || kind == XLAT_HLE_STRCPY_FAR;
    const bool compare = kind == XLAT_HLE_STRCMP_FAR;
    const bool save_ds = far && (copy || compare);
    const unsigned saved = save_ds ? 4u : 2u, retbytes = far ? 4u : 2u;
    const unsigned args = far ? (copy || compare ? 8u : 4u) : 4u;
    const unsigned sp = (uint16_t)rt->gpr[4];
    const uint32_t ss = rt->seg_base[2], ds = rt->seg_base[3];
    const unsigned frame = saved + retbytes + args;
    const unsigned base_cost = copy ? (far ? 27u : 24u) : compare ? 19u : 13u;
    if ((rt->eflags & 0x400u) || !hle_ready(rt, base_cost) || sp < saved ||
        !hle_direct(rt, ss, sp - saved, frame))
        return false;
    const uint32_t saved_at = ss + sp - saved, arg = ss + sp + retbytes;
    const uint32_t code = rt->seg_base[1] + (uint16_t)rt->ip;
    const unsigned code_len = catalogue[kind-1u].len;
    if (hle_overlap(saved_at, saved, code, code_len))
        return false;
    const unsigned first = hle_word(rt->mem + arg);
    const uint32_t first_base = far ? (uint32_t)hle_word(rt->mem + arg + 2u) << 4 : ds;
    const unsigned second = copy || compare ? hle_word(rt->mem + arg + (far ? 4u : 2u)) : first;
    const uint32_t second_base = far && (copy || compare) ?
        (uint32_t)hle_word(rt->mem + arg + 6u) << 4 : first_base;
    const uint32_t first_at = first_base + first, second_at = second_base + second;
    const unsigned room = hle_string_window(rt, second_base, second, saved_at, saved);
    unsigned scan = 0;
    if (!room)
        return false;
    const uint8_t *s = rt->mem + second_at;
    while (scan < room && s[scan]) {
        ++scan;
        if ((scan & 31u) == 0 && !hle_ready(rt, base_cost + scan))
            return false;
    }
    if (scan == room)
        return false;
    ++scan;
    unsigned compared = 0, a = 0, b = 0, tail = 0;
    unsigned cost = base_cost + scan;
    if (copy) {
        if (!hle_direct(rt, first_base, first, scan) ||
            hle_overlap(first_at, scan, saved_at, frame) ||
            hle_overlap(first_at, scan, second_at, scan) ||
            hle_overlap(first_at, scan, code, code_len))
            return false;
        const unsigned odd = first & 1u, remain = scan - odd;
        tail = remain & 1u;
        cost += 2u * odd + remain / 2u + tail;
    } else if (compare) {
        const unsigned left_room = hle_string_window(rt, first_base, first, saved_at, saved);
        if (!left_room)
            return false;
        const uint8_t *left = rt->mem + first_at;
        do {
            if (compared == left_room)
                return false;
            a = left[compared]; b = s[compared];
            ++compared;
            if ((compared & 31u) == 0 && !hle_ready(rt, base_cost + scan + compared))
                return false;
        } while (a == b && compared < scan);
        cost += compared + (a != b ? 2u : 0u);
    }
    if (!hle_ready(rt, cost))
        return false;

    /* No refusal after this point. Retain the memory effects of PUSH BP
     * and (for the far two-pointer routines) PUSH DS. */
    const uint16_t ret = hle_word(rt->mem + ss + sp);
    const uint16_t retcs = far ? hle_word(rt->mem + ss + sp + 2u) : rt->cs;
    hle_write16(rt, ss + sp - 2u, (uint16_t)rt->gpr[5]);
    if (save_ds)
        hle_write16(rt, saved_at, (uint16_t)(ds >> 4));
    xlat_note_host_write(saved_at, saved);
    hle_put16(rt, 2, (uint16_t)rt->gpr[7]);
    if (copy || compare)
        hle_put16(rt, 3, (uint16_t)rt->gpr[6]);
    if (copy) {
        hle_copy(rt->mem + first_at, s, scan);
        xlat_note_host_write(first_at, scan);
        hle_put16(rt, 0, (uint16_t)first);
        hle_put16(rt, 1, 0u);
        if (far)
            hle_put16(rt, 2, (uint16_t)(first_base >> 4));
        /* SHR CX,1; REP MOVSW leaves CX=0 and CF=tail; ADC CX,CX
         * produces 0 or 1, REP MOVSB then leaves those flags intact. */
        rt->lazy_op = 0;
        rt->lazy_cf = 0;
        rt->eflags = (rt->eflags & ~0x8d5u) | (tail ? 0u : 0x44u);
        rt->seg_base[0] = first_base;
    } else if (compare) {
        hle_put16(rt, 1, (uint16_t)(scan - compared));
        hle_put16(rt, 0, a == b ? 0u : a < b ? 0xffffu : 1u);
        if (a == b)
            hle_sub_flags(rt, 8, a, b);
        else {
            rt->lazy_op = 0;
            rt->lazy_cf = 1;
            rt->eflags = (rt->eflags & ~0x8d5u) | 0x11u | (a < b ? 0x84u : 0u);
        }
        rt->seg_base[0] = second_base;
    } else {
        hle_put16(rt, 0, (uint16_t)(scan - 1u));
        hle_put16(rt, 1, 0u);
        hle_sub_flags(rt, 16, scan, 1u);
        rt->seg_base[0] = first_base;
    }
    hle_put16(rt, 4, (uint16_t)(sp + retbytes));
    rt->ip = ret;
    rt->cs = retcs;
    rt->seg_base[1] = (uint32_t)retcs << 4;
    rt->budget -= (int32_t)cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
}

static bool hle_huff_node(const uint8_t *tree, unsigned low, unsigned root,
                          unsigned node, unsigned bit, unsigned *next)
{
    if (node < low || node > root || ((node-low) & 3u))
        return false;
    *next = hle_word(tree + node-low + 2u*bit);
    return true;
}

static bool hle_huffman(xlat_rt_t *rt)
{
    const unsigned ax = (uint16_t)rt->gpr[0], cx = (uint16_t)rt->gpr[1];
    const unsigned bp = (uint16_t)rt->gpr[5], si0 = (uint16_t)rt->gpr[6];
    const unsigned di = (uint16_t)rt->gpr[7], mask = cx & 255u;
    const uint32_t ss = rt->seg_base[2], ds = rt->seg_base[3], es = rt->seg_base[0];
    if (!mask || (mask & (mask-1u)) || ax <= di || bp < 12u ||
        !hle_ready(rt, 12u) || !hle_direct(rt, ss, bp-12u, 2u))
        return false;
    const uint32_t root_at = ss + bp-12u;
    const unsigned root = hle_word(rt->mem + root_at);
    if (root < HLE_HUFF_TREE-4u || root > 0xfffcu)
        return false;
    const unsigned low = root-(HLE_HUFF_TREE-4u);
    if (!hle_direct(rt, ss, low, HLE_HUFF_TREE))
        return false;
    unsigned room = ax-di;
    if (room > HLE_HUFF_BYTES) room = HLE_HUFF_BYTES;
    unsigned input = 0xffffu-si0; /* never wrap SI, even on the eager reload */
    if (input > HLE_HUFF_INPUT) input = HLE_HUFF_INPUT;
    const uint32_t dst = es+di, src = ds+si0, code = rt->seg_base[1]+(uint16_t)rt->ip;
    if (!hle_direct(rt, es, di, room) ||
        (input && !hle_direct(rt, ds, si0, input)) ||
        hle_overlap(dst, room, ss+low, HLE_HUFF_TREE) ||
        hle_overlap(dst, room, root_at, 2u) ||
        (input && hle_overlap(dst, room, src, input)) ||
        hle_overlap(dst, room, code, xlat_hle_length(XLAT_HLE_HUFF)))
        return false;

    const uint8_t *tree = rt->mem+ss+low;
    hle_huff_prefix_t prefix[16] = {{0}};
    uint8_t out[HLE_HUFF_BYTES];
    unsigned node = (uint16_t)rt->gpr[3], pos = __builtin_ctz(mask);
    unsigned byte = cx >> 8, used = 0, cost = 0, count = 0;
    unsigned saved_cx = cx, saved_used = 0, saved_cost = 0;
    /* A prefix is built once on demand, from the current live tree, and
     * never survives this invocation. It consumes at most four bits and
     * stops at the first leaf. No persistent cache or tree hash. */
    while (count < room && cost < (unsigned)rt->budget) {
        unsigned bits = 1, charge, next;
        const unsigned value = byte >> pos;
        if (node == root && pos <= 4u) {
            hle_huff_prefix_t *p = &prefix[value & 15u];
            if (!p->bits) {
                unsigned n = root, k = 0, c = 0;
                do {
                    const unsigned bit = (value >> k) & 1u;
                    if (!hle_huff_node(tree, low, root, n, bit, &n))
                        goto done;
                    c += 10u-bit + (n < 256u ? 3u : 0u);
                    ++k;
                } while (k < 4u && n >= 256u);
                p->next = (uint16_t)n;
                p->cost = (uint8_t)c;
                p->bits = (uint8_t)k;
            }
            bits = p->bits; charge = p->cost; next = p->next;
        } else {
            const unsigned bit = value & 1u;
            if (!hle_huff_node(tree, low, root, node, bit, &next))
                break;
            charge = 10u-bit + (next < 256u ? 3u : 0u);
        }
        if (pos+bits == 8u) {
            /* The original fetches the next byte before testing DH, even
             * after the final output byte. Zero/one paths have different cost. */
            charge += 2u + ((value >> (bits-1u)) & 1u);
            if (used == input) break;
            byte = rt->mem[src+used++];
            pos = 0;
        } else {
            pos += bits;
        }
        if (charge > (unsigned)rt->budget-cost)
            break;
        cost += charge;
        node = next;
        if (next < 256u) {
            out[count++] = (uint8_t)next;
            node = root;
            saved_cx = (byte << 8) | (1u << pos);
            saved_used = used;
            saved_cost = cost;
        }
    }
done:
    /* Commit only complete output iterations. Incomplete symbol lookahead
     * has no architectural effect, and does not charge the guest budget. */
    if (!count || !hle_ready(rt, saved_cost))
        return false;
    __builtin_memcpy(rt->mem+dst, out, count);
    xlat_note_host_write(dst, count);
    hle_put16(rt, 1, (uint16_t)saved_cx);
    hle_put16(rt, 2, out[count-1u]);
    hle_put16(rt, 3, (uint16_t)root);
    hle_put16(rt, 6, (uint16_t)(si0+saved_used));
    hle_put16(rt, 7, (uint16_t)(di+count));
    hle_sub_flags(rt, 16, di+count, ax); /* final CMP DI,AX */
    if (di+count == ax)
        rt->ip = (uint16_t)(rt->ip+xlat_hle_length(XLAT_HLE_HUFF));
    rt->budget -= (int32_t)saved_cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
}

static bool __attribute__((noinline)) hle_execute_other(xlat_rt_t *rt, unsigned kind);

/* The frequent Microsoft C string calls go straight to their SRAM body;
 * the rest keep the full dispatcher in flash. */
bool XLAT_SRAM9_FN(xlat_hle_execute)(xlat_rt_t *rt, unsigned kind)
{
    if (kind >= XLAT_HLE_STRCPY_NEAR && kind <= XLAT_HLE_KINDS && catalogue[kind-1u].len)
        return hle_string_extended(rt, kind);
    return hle_execute_other(rt, kind);
}

static bool __attribute__((noinline)) hle_execute_other(xlat_rt_t *rt, unsigned kind)
{
    if (!kind || kind > XLAT_HLE_KINDS || !catalogue[kind-1u].len)
        return false;
    if (kind == XLAT_HLE_STRCMP || kind == XLAT_HLE_STRLEN)
        return hle_string(rt, kind == XLAT_HLE_STRCMP);
    if (kind == XLAT_HLE_HUFF)
        return hle_huffman(rt);
    if (kind >= XLAT_HLE_STRCPY_NEAR)
        return hle_string_extended(rt, kind);
    if (kind >= XLAT_HLE_LDIV_NEAR)
        return hle_long_div(rt, kind);
    const unsigned op = catalogue[kind-1u].op;
    const unsigned pop = catalogue[kind-1u].far_ret ? 4u : 2u;
    const unsigned n = rt->gpr[1] & 255u;
    const int32_t cost = (int32_t)(3u + 3u*n); /* XOR, JCXZ, n*(shift, rotate, LOOP), RET */
    const uint32_t sp = (uint16_t)rt->gpr[4], at = rt->seg_base[2] + sp;
    /* Real-mode direct stack only, no segment wrapping, MMIO or partial
     * execution. A short budget or IRQ leaves the guest to XRIP. */
    if (rt->budget < cost || !hle_direct(rt, rt->seg_base[2], sp, pop) || *rt->intr || (rt->eflags & 0x100u) ||
        (rt->wall_deadline && (int32_t)(*rt->clock - rt->wall_deadline) >= 0))
        return false;
    const uint16_t ip = hle_word(rt->mem + at);
    const uint16_t cs = pop == 4u ? hle_word(rt->mem + at + 2u) : rt->cs;
    if (*rt->intr)
        return false;

    /* XOR CH,CH resets arithmetic flags; the following single-bit shifts
     * preserve AF in XRIP, and the rotate leaves SZP from the first shift.
     * Collapse the first n-1 iterations mathematically; run the last pair
     * through the existing tested XRIP-compatible flag helpers. This also
     * handles CL=0 and counts >=32, unlike a single masked x86 shift. */
    rt->lazy_op = rt->lazy_cf = 0;
    rt->eflags = (rt->eflags & ~0x8d5u) | 0x44u;
    if (n) {
        const uint32_t v = (rt->gpr[2] << 16) | (uint16_t)rt->gpr[0];
        const uint32_t p = shift_before_last(v, n-1u, op);
        uint32_t ax = (uint16_t)p, dx = p >> 16;
        if (op == HLE_SHL) {
            ax = xlat_rt_shift(rt, ax, 0x100u | 8u | 4u);
            dx = xlat_rt_shift(rt, dx, 0x100u | 8u | 2u);
        } else {
            dx = xlat_rt_shift(rt, dx, 0x100u | 8u | (op == HLE_SAR ? 7u : 5u));
            ax = xlat_rt_shift(rt, ax, 0x100u | 8u | 3u);
        }
        rt->gpr[0] = (rt->gpr[0] & 0xffff0000u) | ax;
        rt->gpr[2] = (rt->gpr[2] & 0xffff0000u) | dx;
    }
    rt->gpr[1] &= 0xffff0000u;
    rt->gpr[4] = (rt->gpr[4] & 0xffff0000u) | (uint16_t)(sp + pop);
    rt->ip = ip;
    rt->cs = cs;
    rt->seg_base[1] = (uint32_t)cs << 4;
    rt->budget -= cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
}
#endif
