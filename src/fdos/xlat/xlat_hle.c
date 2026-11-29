#include "xlat_hle.h"

#if XLAT_HLE
/* Audited code, no assumed program addresses. Only the displacement of
 * the stack-limit operand varies. The overflow path is never replaced. */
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
    /* POP CX / MOV BX,SP / SUB BX,AX / JB / CMP BX,[disp16] / JB / MOV SP,BX / JMP CX */
    {{0x59,0x8b,0xdc,0x2b,0xd8,0x72,0x0a,0x3b,0x1e,0x6e,0x72,0x72,0x04,0x8b,0xe3,0xff,0xe1},17,0,0,9,11},
    /* Microsoft C near strcmp and strlen; complete bodies including RET. */
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8b,0xde,0x8c,0xd8,0x8e,0xc0,0x8b,0x76,0x04,0x8b,0x7e,0x06,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x2b,0xf9,0xf3,0xa6,0x74,0x05,0x1b,0xc0,0x1d,0xff,0xff,0x8b,0xf3,0x8b,0xfa,0x5d,0xc3},43,0,0,0,0},
    {{0x55,0x8b,0xec,0x8b,0xd7,0x8c,0xd8,0x8e,0xc0,0x8b,0x7e,0x04,0x33,0xc0,0xb9,0xff,0xff,0xf2,0xae,0xf7,0xd1,0x49,0x91,0x8b,0xfa,0x5d,0xc3},27,0,0,0,0},
};
_Static_assert(sizeof(catalogue)/sizeof(catalogue[0]) == XLAT_HLE_KINDS, "HLE IDs");

unsigned xlat_hle_lookup(const uint8_t *p, unsigned available)
{
    for (unsigned i = 0; i < sizeof(catalogue)/sizeof(catalogue[0]); ++i) {
        if (catalogue[i].len > available)
            continue;
        unsigned j = 0;
        while (j < catalogue[i].len &&
               ((j >= catalogue[i].variable_lo && j < catalogue[i].variable_hi) ||
                p[j] == catalogue[i].sig[j]))
            ++j;
        if (j == catalogue[i].len)
            return i + 1u;
    }
    return 0;
}

static uint16_t hle_word(const uint8_t *p)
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
static bool hle_direct(const xlat_rt_t *rt, uint32_t base, unsigned off, unsigned len)
{
    const uint32_t at = base + off;
    return len && off <= 0xffffu && len <= 0x10000u - off &&
           at < rt->mem_size && len <= rt->mem_size - at &&
           at < 0xa0000u && len <= 0xa0000u - at && xlat_code_direct(at, len);
}

static bool hle_ready(const xlat_rt_t *rt, unsigned cost)
{
    return rt->budget >= (int32_t)cost && !*rt->intr && !(rt->eflags & 0x100u) &&
           (!rt->wall_deadline || (int32_t)(*rt->clock - rt->wall_deadline) < 0);
}

static void hle_put16(xlat_rt_t *rt, unsigned reg, uint16_t v)
{
    rt->gpr[reg] = (rt->gpr[reg] & 0xffff0000u) | v;
}

/* Subtract flags, same lazy representation as XRIP's sub_flags(). */
static void hle_sub_flags(xlat_rt_t *rt, unsigned bits, uint32_t a, uint32_t b)
{
    const unsigned sh = 32u - bits;
    rt->lazy_dst = a << sh;
    rt->lazy_src = (~b) << sh;
    rt->lazy_result = (a - b) << sh;
    rt->lazy_cf = a < b;
    rt->lazy_op = (uint8_t)((2u << 5) | sh);
}

static bool hle_stack(xlat_rt_t *rt)
{
    const unsigned cost = 8u;
    const unsigned sp = (uint16_t)rt->gpr[4], ax = (uint16_t)rt->gpr[0];
    const uint32_t code = rt->seg_base[1] + (uint16_t)rt->ip;
    if (!hle_ready(rt, cost) || sp > 0xfffdu ||
        !hle_direct(rt, rt->seg_base[2], sp, 2u))
        return false;
    const unsigned after_pop = sp + 2u;
    if (ax > after_pop)
        return false; /* execute the original overflow path, including POP */
    const unsigned bx = after_pop - ax;
    const unsigned disp = hle_word(rt->mem + code + 9u);
    if (!hle_direct(rt, rt->seg_base[3], disp, 2u))
        return false;
    const unsigned limit = hle_word(rt->mem + rt->seg_base[3] + disp);
    if (bx < limit)
        return false;
    const uint16_t ret = hle_word(rt->mem + rt->seg_base[2] + sp);
    if (!hle_ready(rt, cost))
        return false;
    hle_put16(rt, 1, ret);
    hle_put16(rt, 3, (uint16_t)bx);
    hle_put16(rt, 4, (uint16_t)bx);
    hle_sub_flags(rt, 16, bx, limit);
    rt->ip = ret;
    rt->budget -= cost;
    rt->exit_kind = XLAT_EXIT_BRANCH;
    return true;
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

bool xlat_hle_execute(xlat_rt_t *rt, unsigned kind)
{
    if (!kind || kind > sizeof(catalogue)/sizeof(catalogue[0]))
        return false;
    if (kind == XLAT_HLE_STACK)
        return hle_stack(rt);
    if (kind == XLAT_HLE_STRCMP || kind == XLAT_HLE_STRLEN)
        return hle_string(rt, kind == XLAT_HLE_STRCMP);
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
