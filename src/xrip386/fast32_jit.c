/*
 * Traces for fast32: hot paths of flat 32-bit protected-mode code as
 * Cortex-M33 code in SRAM. What a trace is, fast16_jit.c tells; the two share
 * jit_traces.inl and, one at a time, the tables in SRAM.
 *
 * All eight guest registers are in host registers throughout, so traces link
 * to each other and to themselves by one branch:
 *   r1 EAX  r2 ECX  r3 EDX  r4 EBX  r5 ESP  r7 EBP  r9 ESI  r10 EDI
 *   r6 size of extended memory less a margin, r8 instructions left,
 *   r11 guest memory; r0, r12 and lr are free.
 *
 * Memory: an address is compared with extended memory (a store: with the
 * part of it that has no translated code) unless the trace knows that it is
 * there: a constant one, or one near another through the same register. The
 * rest goes to jit32_access(). Code that patches the 32-bit constants of
 * instructions (id's drawing loops) does not kill their traces: they read
 * such a constant from where it is.
 */
#if FAST16_JIT && FAST32
#include "platform.h"
#include "cpu.h"
#include "fast16_jit.h"
#include "../fdos/xlat/xlat_internal.h"
#include "../fdos/xlat/pm32_decode.h"
#include <string.h>

#define JIT32_CODE  4096u       /* bytes of one trace, at most */
#define JIT32_SITES 56u
#define EXT         0x100000u
#define MARGIN      0x4000u     /* of r6 */
#define SOFT        16u

/* The frame of fast32_run(), and its state below fast32_tables */
#define K_NZ  0
#define K_DST 8
#define K_CPU 16

enum { AX, CX, DX, BX, SP, BP, SI, DI, ABSOLUTE, NOWHERE };
static const uint8_t host_reg[8] = { 1, 2, 3, 4, 5, 7, 9, 10 };
#define R(g) ((int)host_reg[g])

/* fast32_m33.S */
extern void f32j_refill(void), f32j_link(void), f32j_goto(void), f32j_again(void), f32j_step(void), f32j_slow(void);
extern void f32j_vga8(void), f32j_vga16(void), f32j_vga32(void);

jit16_stats_t jit32_stats;
uint32_t jit32_range[2], jit32_window = EXT, jit32_window_size, jit32_extended, jit32_killed;
bool jit32_running;
static bool stale;

enum { F_C = 1, F_Z = 2, F_S = 4, F_O = 8, F_P = 16, F_A = 32, F_ALL = 63 };
#ifdef JIT16_EXACT              /* tools/fast16_test */
#define F_END F_ALL
#define F_OPEN F_ALL
#else                           /* no program reads PF or AF far from what set it, or takes S and O from a function */
#define F_END (F_C | F_Z)
#define F_OPEN (F_C | F_Z | F_S | F_O)
#endif

static unsigned cond_flags(unsigned cc)
{
    static const uint8_t reads[8] = { F_O, F_C, F_Z, F_C | F_Z, F_S, F_P, F_S | F_O, F_S | F_O | F_Z };
    return reads[cc >> 1 & 7];
}

static void insn_flags(const pm32_insn_t *in, unsigned *def, unsigned *use)
{
    unsigned d = 0, u = 0;
    switch (in->op) {
    case PM32_ALU:
        d = F_ALL;
        if (in->sub == ALU_ADC || in->sub == ALU_SBB) u = F_C;
        break;
    case PM32_NEG: d = F_ALL; break;
    case PM32_INCDEC: d = F_ALL & ~F_C; break;
    case PM32_SHIFT:
        if (in->sub == 2 || in->sub == 3) u = F_C;
        if (in->b.kind == PM32_IMM && (in->b.imm & 31u)) d = in->sub < 4 ? F_C | F_O : F_ALL;
        break;
    case PM32_SHLD: case PM32_SHRD:
        if (in->c.kind == PM32_IMM && (in->c.imm & 31u)) d = F_ALL;
        break;
    case PM32_IMUL: d = F_C | F_O; break;
    case PM32_MULDIV:
        if (in->sub < 6) d = F_C | F_O;
#ifdef JIT16_EXACT
        else u = F_ALL;         /* #DE stores them */
#endif
        break;
    case PM32_JCC: case PM32_SETCC: u = cond_flags(in->sub); break;
    case PM32_LOOP: if (in->sub < 2) u = F_Z; break;
    case PM32_FLAGS:
        switch (in->sub) {
        case 0x9C: case 0x9F: u = F_ALL; break;
        case 0x9D: d = F_ALL; break;
        case 0x9E: d = F_ALL & ~F_O; break;
        case 0xF5: d = u = F_C; break;
        default: d = F_C; break;
        }
        break;
    case PM32_STRING:
        if (!in->rep && (in->sub & ~9u) == 0xA6) d = F_ALL;
        break;
    case PM32_MOV: case PM32_LEA: case PM32_MOVZX: case PM32_MOVSX: case PM32_XCHG: case PM32_NOT: case PM32_PUSH:
    case PM32_POP: case PM32_CALL: case PM32_JMP: case PM32_NOP: case PM32_LEAVE: case PM32_CBW: case PM32_CWD:
    case PM32_CLD: case PM32_STD: case PM32_STACK: case PM32_XLAT: case PM32_IO:
        break;
    case PM32_CALL_IND: case PM32_JMP_IND: case PM32_RET: u = F_END; break;
    default: u = F_ALL; break;
    }
    *def = d;
    *use = u;
}

static bool code_at(uint32_t ip) { return ip - EXT < jit32_extended - 16u; }

/* The flags the code at ip may read before it writes them. */
static unsigned flags_read_at(uint32_t ip, unsigned depth)
{
    unsigned open = F_ALL, live = 0;
    for (unsigned n = 0; n < 12u; ++n) {
        pm32_insn_t in;
        if (!code_at(ip) || !pm32_decode(fast_memory + ip, 15, ip, &in)) return live | open;
        unsigned d, u;
        insn_flags(&in, &d, &u);
        live |= u & open;
        open &= ~d;
        if (!open) return live;
        ip = in.ip + in.len;
        switch (in.op) {
        case PM32_JMP: case PM32_CALL: ip = in.target; break;
        case PM32_JCC: case PM32_LOOP:
            if (!depth) return live | (open & F_OPEN);
            live |= open & flags_read_at(in.target, depth - 1u);
            break;
        case PM32_CALL_IND: case PM32_JMP_IND: case PM32_RET: return live;
        default: break;
        }
    }
    return live | (open & F_OPEN);
}

/* ---- traces ---- */
/* A call out of a trace that may end it, by its return address: the next
 * instruction, and how many the trace has left */
typedef struct { uint16_t off; uint8_t rest; uint32_t ip; } site_t;
typedef struct {
    uint32_t base, ip;          /* base: 0 */
    uint16_t len;
    uint8_t live, n, n_sites, n_ranges;
    struct { uint32_t lo, hi; } range[12];
    site_t site[JIT32_SITES];
} trace_t;
#define slot_t jit16_slot_t
#define table jit16_tables
#define start jit16_start
#define number jit16_number
static unsigned n_traces;
static uint8_t *arena;
static uint32_t arena_size;

/* In PSRAM */
struct rec {
    uint32_t head_cs, head;     /* head_cs: 0 */
    unsigned n;
    uint32_t jumps;
    bool refused, on, spoiled;
    pm32_insn_t in[JIT16_MAX];
    uint32_t ea[JIT16_MAX];     /* the address it had */
    uint32_t sp[JIT16_MAX];     /* ESP before it (LEAVE: EBP) */
    uint32_t next[JIT16_MAX];
};
typedef struct { uint16_t pos; uint8_t link; uint32_t to; } call_t;
typedef struct { uint16_t pos; uint8_t cond, rest, kind; uint32_t ip; } exit_t;
enum { TO_LINK, TO_AGAIN, TO_R0 };  /* another trace; the interpreter runs this instruction; EIP is in r0 */
enum { HOST_NONE, HOST_SUB, HOST_ADD };     /* the host's flags are x86's; C inverted or not */
struct translation {
    arm_emit_t e;
    uint8_t code[JIT32_CODE];
    unsigned n, i;
    uint8_t need[JIT16_MAX], exit_need[JIT16_MAX], end_need;    /* flags read later; behind an exit; behind the end */
    uint8_t host, host_ok;      /* the flags that are right there */
    uint8_t hostin, hostin_ok;  /* before this instruction */
    unsigned quiet_to;          /* the host's flags are for this instruction */
    /* the address in register g + d is in extended memory (window: where a store may go) */
    struct { bool ok, window; int32_t d; } chk[8];
    uint32_t max[8];            /* the largest value the register can have */
    uint8_t p;                  /* r0 is the host address of register p + p_d, or p_d */
    int32_t p_d;
    unsigned n_calls, n_exits, n_sites;
    call_t call[200];
    exit_t exit[JIT16_MAX * 2u];
    site_t site[JIT16_MAX * 2u];
    bool failed, left;
    bool soft_read;             /* this instruction's constant is read where it is */
};
static struct jit32_memory {
    struct rec path;
    struct translation t;
    trace_t traces[JIT16_TRACES];
    uint8_t tries[1u << JIT16_COUNT_BITS];
    uint16_t need[1u << JIT16_COUNT_BITS];
    uint16_t to[JIT16_TRACES];
    uint32_t soft[SOFT];        /* constants that the program patches */
    unsigned n_soft;
    uint32_t code_lo, code_hi;  /* that was translated since the last reset */
} *J;
_Static_assert(sizeof(struct jit32_memory) <= JIT32_MEMORY, "");
#define rec (J->path)
#define CS_OF(i) 0u
#define T (J->t)
#define trace (J->traces)

#define HEAD 8u                 /* its number, its EIP */
#define STATS jit32_stats
#define UNLINKED(at, x) branch_bits(at, (uint32_t)(uintptr_t)f32j_link, true)
/* An exit has its EIP behind the branch, linked or not. */
static uint32_t helper(void (*f)(void)) { return (uint32_t)(uintptr_t)f & ~1u; }
#define SKIP(hw2, to) ((to) - (uint32_t)(uintptr_t)arena < arena_size || ((to) & ~1u) == helper(f32j_link) || \
                       ((to) & ~1u) == helper(f32j_again) || ((to) & ~1u) == helper(f32j_step) ? 2u : 0u)
static uint32_t tag_of(uint32_t base, uint32_t ip) { (void)base; return ip; }
static uint32_t branch_bits(uint32_t at, uint32_t to, bool link);

#include "jit_traces.inl"

/* Code marks: 64-byte blocks of 1 MB, more than once. Only stores into the
 * range that has code are looked up. */
#define BLOCK(address) ((address) >> XLAT_CODE_BLOCK_SHIFT & 0x3FFFu)
static void mark(uint32_t lo, uint32_t hi)
{
    for (uint32_t b = lo >> XLAT_CODE_BLOCK_SHIFT; b <= (hi - 1u) >> XLAT_CODE_BLOCK_SHIFT; ++b)
        xlat_code_map[(b & 0x3FFFu) >> 3] |= (uint8_t)(1u << (b & 7u));
}
/* A bound that fits an immediate: 8 significant bits */
static uint32_t rounded(uint32_t v, bool up)
{
    const unsigned low = v < 0x100u ? 0u : 24u - (unsigned)__builtin_clz(v);
    if (up) v += (1u << low) - 1u;
    return v >> low << low;
}
/* Stores go directly into what lies above the code, or below it. All traces
 * have the bounds. */
static bool choose_window(void)
{
    const uint32_t end = EXT + jit32_extended - MARGIN;
    const uint32_t top = rounded(J->code_hi + 0x100u, true), bottom = J->code_lo;       /* (0x100: known()) */
    const uint32_t above = top < end ? end - top : 0, below = bottom > EXT + MARGIN ? bottom - EXT - MARGIN : 0;
    const uint32_t lo = above >= below ? top : EXT;
    const uint32_t size = rounded(above >= below ? above : below, false);
    const bool other = lo != jit32_window || size != jit32_window_size;
    jit32_window = lo;
    jit32_window_size = size;
    return other;
}
/* Code from lo to hi is to be translated. */
static void cover(uint32_t lo, uint32_t hi)
{
    if (lo < J->code_lo || hi > J->code_hi) {
        if (lo < J->code_lo) J->code_lo = lo;
        if (hi > J->code_hi) J->code_hi = hi;
        jit32_code = J->code_lo;
        jit32_code_size = J->code_hi - J->code_lo;
        if (choose_window()) {
            forget_all();
            for (unsigned i = 0; i < rec.n; ++i) mark(rec.in[i].ip, rec.in[i].ip + rec.in[i].len);
        }
    }
    mark(lo, hi);
}
static bool is_soft(uint32_t address)
{
    for (unsigned k = 0; k < J->n_soft; ++k)
        if (J->soft[k] == address) return true;
    return false;
}

bool jit32_written(uint32_t address, uint32_t size)
{
    if (!J || !size || address >= jit32_code + jit32_code_size || address + size <= jit32_code) return false;
    const uint32_t from = address > jit32_code ? address : jit32_code;
    const uint32_t end = address + size < jit32_code + jit32_code_size ? address + size : jit32_code + jit32_code_size;
    bool hit = false;
    for (uint32_t b = from >> XLAT_CODE_BLOCK_SHIFT; !hit && b <= (end - 1u) >> XLAT_CODE_BLOCK_SHIFT; ++b)
        hit = xlat_code_map[(b & 0x3FFFu) >> 3] >> (b & 7u) & 1u;
    if (!hit || (size == 4u && is_soft(address))) return false;
    if (!code_written(address, address + size)) return false;
    if (size == 4u && J->n_soft < SOFT) J->soft[J->n_soft++] = address;
    return true;
}

static void link_to(uint32_t at, uint32_t code)
{
    put_code(at, branch_bits(at, code, false));
    xlat_sync_code((void *)(uintptr_t)at, 4);
}
/* The exit whose BL returns to ret has a trace at code: a branch there. */
void __attribute__((used)) jit32_linked(uint32_t ret, uint32_t code)
{
    link_to((ret & ~1u) - 4u, code);
    jit32_stats.links++;
}
uint32_t __attribute__((used)) jit32_rest(uint32_t ret) { return site_at(ret)->rest; }

static void put_exit(uint32_t at, uint32_t ip)
{
    put_code(at, branch_bits(at, (uint32_t)(uintptr_t)f32j_link, true));
    put_code(at + 4u, ip);
    xlat_sync_code((void *)(uintptr_t)at, 8);
}
/* It may be running, and others branch to it: its start becomes an exit, over
 * SUBS, IT and BL (nothing returns there but after them) */
static void kill(unsigned k)
{
    trace_t *const t = &trace[number[k]];
    const uint32_t at = (uint32_t)(uintptr_t)arena + 4u * start[k] + HEAD;
    slot_t *const s = slot_of(0, t->ip);
    if (s && (s->code & ~1u) == at) s->tag = GONE;
    put_exit(at, t->ip);
    t->live = 0;
    table.heat[number[k]] = 0;
    jit32_stats.live--;
    jit32_stats.killed++;
}

/* A write of a trace, of size bytes. If the trace ends here: how many
 * instructions it has left, and one; above that the next EIP. */
uint64_t __attribute__((used)) jit32_store(uint32_t address, uint32_t value, uint32_t size, uint32_t ret)
{
    jit32_write(address, value, size);
    if (!jit32_killed) return 0;
    jit32_killed = 0;
    const site_t *const s = site_at(ret);
    return (uint64_t)s->ip << 32 | (s->rest + 1u);
}

/* An access of a trace that is not to known memory: the instruction before
 * ret, on r = r0-r5, r7, r9, r10, r12, lr. If the trace ends here: how many
 * instructions it has left, and one; r0 is the next EIP then. */
uint32_t __attribute__((used)) jit32_access(uint32_t *r, uint32_t ret)
{
    static const uint8_t at[16] = { 0, 1, 2, 3, 4, 5, 0, 6, 0, 7, 8, 0, 9, 0, 10, 0 };
    const uint16_t *code = (const uint16_t *)(uintptr_t)((ret & ~1u) - 8u);
    const bool moved_lr = code[1] == 0x46F4u;           /* MOV r12, lr */
    if (moved_lr) --code;
    const uint32_t address = r[at[code[1] & 15u]];
    uint32_t *const v = &r[moved_lr ? 9u : at[code[1] >> 12]];
    switch (code[0] & 0xFFF0u) {
    case 0xF810u: *v = jit32_read(address, 1); return 0;
    case 0xF830u: *v = jit32_read(address, 2); return 0;
    case 0xF850u: *v = jit32_read(address, 4); return 0;
    case 0xF910u: *v = (uint32_t)(int8_t)jit32_read(address, 1); return 0;
    case 0xF930u: *v = (uint32_t)(int16_t)jit32_read(address, 2); return 0;
    default: break;
    }
    const uint64_t end = jit32_store(address, *v, 1u << (code[0] >> 5 & 3u), ret);
    if (end) r[0] = (uint32_t)(end >> 32);
    return (uint32_t)end;
}

/* ---- recording ---- */
bool jit32_record_begin(uint32_t eip) { return record_begin(0, eip); }

static bool translatable(const pm32_insn_t *in)
{
    if (in->addr_width != 32 || in->segment == PM32_FS || in->segment == PM32_GS) return false;
    if (in->op == PM32_STRING && in->rep && in->segment != PM32_NO_REG) return false;  /* (it goes on behind the override) */
    const bool wide = in->width == 32;
    switch (in->op) {
    case PM32_ALU: case PM32_INCDEC: case PM32_NOT: case PM32_NEG: case PM32_MOV: case PM32_MOVZX: case PM32_MOVSX:
    case PM32_XCHG: case PM32_SHIFT: case PM32_SHLD: case PM32_SHRD: case PM32_IMUL: case PM32_MULDIV: case PM32_NOP:
    case PM32_CBW: case PM32_CWD: case PM32_CLD: case PM32_XLAT: case PM32_STRING:
        return true;
    case PM32_LEA: case PM32_PUSH: case PM32_POP: case PM32_CALL: case PM32_JMP: case PM32_CALL_IND: case PM32_JMP_IND:
    case PM32_RET: case PM32_LEAVE:
        return wide;
    case PM32_JCC: return wide && (in->sub >> 1) != 5;
    case PM32_SETCC: return (in->sub >> 1) != 5;
    case PM32_LOOP: return wide && in->sub == 2;
    case PM32_FLAGS: return in->sub >= 0x9E;
    case PM32_IO: return true;
    default: return false;
    }
}

static const pm32_operand_t *memory_operand(const pm32_insn_t *in)
{
    return in->a.kind == PM32_MEM ? &in->a : in->b.kind == PM32_MEM ? &in->b : NULL;
}

bool jit32_record_insn(uint32_t eip, const uint32_t gpr[8])
{
    pm32_insn_t *const in = &rec.in[rec.n];
    if (rec.n >= JIT16_MAX || (rec.n && slot_of(0, eip))) return false;
    rec.refused = true;
    if (!code_at(eip) || !pm32_decode(fast_memory + eip, 15, eip, in) || !translatable(in)) return false;
    rec.refused = false;
    uint32_t ea = in->ea.disp;
    if (in->ea.base != PM32_NO_REG) ea += gpr[in->ea.base];
    if (in->ea.index != PM32_NO_REG) ea += gpr[in->ea.index] << in->ea.scale;
    rec.ea[rec.n] = ea;
    rec.sp[rec.n] = gpr[in->op == PM32_LEAVE ? BP : SP];
    cover(eip, eip + in->len);
    rec.on = true;
    return true;
}

bool jit32_record_next(uint32_t next)
{
    const pm32_insn_t *const in = &rec.in[rec.n];
    if (next == in->ip && in->op == PM32_STRING) return false;
    rec.next[rec.n++] = next;
    if (rec.spoiled || next == rec.head) return false;
    switch (in->op) {
    case PM32_JCC: case PM32_JMP: case PM32_LOOP: return next > in->ip;
    case PM32_JMP_IND: return false;
    default: return true;
    }
}

/* ---- translation ---- */
#define E (&T.e)
#define FLAGS_STAY (T.i < T.quiet_to)        /* the host's flags must stay */

static void call_out(void (*to)(void), bool link)
{
    if (T.n_calls >= 200u) { T.failed = true; return; }
    T.call[T.n_calls++] = (call_t){ (uint16_t)E->pos, link, (uint32_t)(uintptr_t)to };
    arm_e32(E, 0xBF00, 0xBF00);
}
static void word(uint32_t v) { arm_e32(E, (uint16_t)v, (uint16_t)(v >> 16)); }
/* The call before may end the trace */
static void site_here(void)
{
    if (T.n_sites >= JIT32_SITES) { T.failed = true; return; }
    T.site[T.n_sites++] = (site_t){ .off = (uint16_t)E->pos, .rest = (uint8_t)(T.n - 1u - T.i), .ip = rec.next[T.i] };
}
static void leave_if(int cond, unsigned kind, uint32_t ip)
{
    if (T.n_exits >= JIT16_MAX * 2u) { T.failed = true; return; }
    T.exit[T.n_exits++] = (exit_t){ (uint16_t)arm_branch_slot(E), (uint8_t)cond, (uint8_t)(T.n - 1u - T.i), (uint8_t)kind, ip };
}
static void again_if(int cond) { leave_if(cond, TO_AGAIN, rec.in[T.i].ip); }

static void forget_registers(void)
{
    memset(T.chk, 0, sizeof(T.chk));
    memset(T.max, 0xFF, sizeof(T.max));
    T.p = NOWHERE;
}
static void wrote(unsigned g)           /* it has another value */
{
    T.chk[g].ok = false;
    T.max[g] = UINT32_MAX;
    if (T.p == g) T.p = NOWHERE;
}
static void moved(unsigned g, int32_t by)       /* the same and by */
{
    T.max[g] = UINT32_MAX;
    T.chk[g].d -= by;
    if (T.chk[g].d > 0x100000 || T.chk[g].d < -0x100000) T.chk[g].ok = false;
    if (T.p == g) {
        T.p_d -= by;
        if (T.p_d > 0x100000 || T.p_d < -0x100000) T.p = NOWHERE;
    }
}
static void wrote_part(unsigned g, uint32_t mask)       /* bits of it */
{
    const uint32_t max = T.max[g] == UINT32_MAX ? UINT32_MAX : T.max[g] | mask;
    wrote(g);
    T.max[g] = max == UINT32_MAX ? max : max <= 0xFFu ? 0xFFu : max <= 0xFFFFu ? 0xFFFFu : UINT32_MAX;
}

static void add_imm(int d, int n, int32_t k)            /* no flags */
{
    if (!k) { if (d != n) arm_mov(E, d, n); return; }
    if (!FLAGS_STAY && d == n && d < 8 && k > -256 && k < 256) { arm_dp_imm(E, k < 0 ? DP_SUB : DP_ADD, 1, d, n, (uint32_t)(k < 0 ? -k : k)); return; }
    if (k > -4096 && k < 4096) { if (k < 0) arm_subw(E, d, n, (uint32_t)-k); else arm_addw(E, d, n, (uint32_t)k); return; }
    if (arm_dp_imm(E, DP_ADD, 0, d, n, (uint32_t)k) || arm_dp_imm(E, DP_SUB, 0, d, n, (uint32_t)-k)) return;
    const int t = d == n ? A_R12 : d;
    arm_mov32(E, t, (uint32_t)k);
    arm_dp_reg(E, DP_ADD, 0, d, n, t, SH_LSL, 0);
}
static void constant(int h, uint32_t v)
{
    if (h < 8 && v <= 255u && !FLAGS_STAY) arm_e16(E, (uint16_t)(0x2000u | (unsigned)h << 8 | v));
    else arm_mov32(E, h, v);
}
static void sext(int d, int m, int size)
{
    if (d < 8 && m < 8) arm_e16(E, (uint16_t)((size == 8 ? 0xB240u : 0xB200u) | m << 3 | d));
    else arm_e32(E, size == 8 ? 0xFA4F : 0xFA0F, (uint16_t)(0xF080u | d << 8 | m));
}
static void zext(int d, int m, int size) { if (size == 8) arm_ubfx(E, d, m, 0, 8); else arm_uxth(E, d, m); }
static void mrs(int d) { arm_e32(E, 0xF3EF, (uint16_t)(0x8000u | d << 8)); }
static void msr(int n) { arm_e32(E, (uint16_t)(0xF380u | n), 0x8800); }
static void cmp_imm(int n, uint32_t k)                  /* k: a modified immediate */
{
    if (!arm_dp_imm(E, DP_SUB, 1, A_PC, n, k)) T.failed = true;
}

/* ---- memory ---- */
enum { AT_LINEAR, AT_CHECKED, AT_HOST, AT_TABLE };
/* [r11, reg] to be checked; [r11, reg]; [reg, #off]; [reg, index, LSL #shift] */
typedef struct { uint8_t how, reg, index, shift; int32_t off; } place_t;
enum { L8, L16, L32, L8S, L16S, S8, S16, S32 };

static void encode(int kind, int t, const place_t *p)
{
    static const uint16_t base[8] = { 0xF810, 0xF830, 0xF850, 0xF910, 0xF930, 0xF800, 0xF820, 0xF840 };
    static const uint8_t plain[8] = { LS_LDRB, LS_LDRH, LS_LDR, 0, 0, LS_STRB, LS_STRH, LS_STR };
    const bool sx = kind == L8S || kind == L16S;
    if (p->how == AT_HOST) {
        if (p->off < 0) arm_e32(E, (uint16_t)(base[kind] | p->reg), (uint16_t)(t << 12 | 0xC00 | -p->off));
        else if (sx) arm_e32(E, (uint16_t)(base[kind] | 0x80u | p->reg), (uint16_t)(t << 12 | p->off));
        else arm_ls_imm(E, plain[kind], t, p->reg, (uint32_t)p->off);
    } else if (p->how == AT_TABLE) {
        if (!p->shift && !sx) arm_ls_reg(E, plain[kind], t, p->reg, p->index);
        else arm_e32(E, (uint16_t)(base[kind] | p->reg), (uint16_t)(t << 12 | p->shift << 4 | p->index));
    } else {
        arm_e32(E, (uint16_t)(base[kind] | A_R11), (uint16_t)(t << 12 | p->reg));
    }
}

static bool in_extended(uint32_t a) { return a - EXT < jit32_extended - 16u; }
static bool in_window(uint32_t a) { return a - jit32_window < jit32_window_size; }

/* Flags: is register reg + d in extended memory (window: may be written)? */
static void compare_address(int reg, int32_t d, bool window)
{
    if (d) { add_imm(A_R12, reg, d); reg = A_R12; }
    if (!arm_dp_imm(E, DP_SUB, 0, A_R12, reg, window ? jit32_window : EXT)) T.failed = true;
    if (window) cmp_imm(A_R12, jit32_window_size);
    else arm_dp_reg(E, DP_SUB, 1, A_PC, A_R12, A_R6, SH_LSL, 0);
}
static bool known(unsigned g, int32_t d, bool window)
{
    return T.chk[g].ok && (!window || T.chk[g].window) && d - T.chk[g].d >= -256 && d - T.chk[g].d < 0x3000;
}
static void check(unsigned g, int32_t d, bool window)
{
    compare_address(R(g), d, window);
    again_if(C_CS);
    T.chk[g].ok = true;
    T.chk[g].window = window;
    T.chk[g].d = d;
}

/* Is register g the base of a later access, of a store? */
static bool used_again(unsigned g, bool *store)
{
    bool again = false;
    for (unsigned k = T.i + 1u; k < T.n; ++k) {
        const pm32_insn_t *const in = &rec.in[k];
        const pm32_operand_t *const m = memory_operand(in);
        if (g == SP && (in->op == PM32_PUSH || in->op == PM32_CALL || in->op == PM32_CALL_IND)) { *store = true; return true; }
        if (g == SP && (in->op == PM32_POP || in->op == PM32_RET)) { again = true; continue; }
        if (m && in->op != PM32_LEA && in->ea.base == g &&
            (in->ea.index == PM32_NO_REG || T.max[in->ea.index] <= 0xFFFFu)) {
            again = true;
            if (m == &in->a && !(in->op == PM32_ALU && in->sub >= ALU_CMP)) { *store = true; return true; }
        }
        if (in->a.kind == PM32_REG && (in->a.width == 8 ? in->a.reg & 3u : in->a.reg) == g && in->op != PM32_PUSH &&
            !(in->op == PM32_ALU && (in->sub >= ALU_CMP || (in->b.kind == PM32_IMM && (in->sub == ALU_ADD || in->sub == ALU_SUB)))) &&
            in->op != PM32_INCDEC)
            break;
        if (in->op == PM32_STRING || in->op == PM32_MULDIV) break;
    }
    return again;
}

/* r0 = a host address near register g + d (g: ABSOLUTE for a constant one);
 * where that is from it */
static int32_t point(unsigned g, int32_t d, bool exactly)
{
    if (T.p == g) {
        const int32_t off = d - T.p_d;
        if (!off || (!exactly && off >= -255 && off < 4096)) return off;
        if (off > -4096 && off < 4096) {
            add_imm(A_R0, A_R0, off);
            T.p_d = d;
            return 0;
        }
    }
    T.p = (uint8_t)g;
    if (g == ABSOLUTE) {
        arm_mov32(E, A_R0, 0x11000000u + (uint32_t)d);
        T.p_d = d;
        return 0;
    }
    if (d >= -255 && d < 4096 && !(exactly && d)) {
        arm_dp_reg(E, DP_ADD, 0, A_R0, A_R11, R(g), SH_LSL, 0);
        T.p_d = 0;
        return d;
    }
    add_imm(A_R0, R(g), d);
    arm_dp_reg(E, DP_ADD, 0, A_R0, A_R0, A_R11, SH_LSL, 0);
    T.p_d = d;
    return 0;
}

/* The last four bytes of the instruction are a constant that is patched */
static bool soft_tail(const pm32_insn_t *in, uint32_t value)
{
    if (!J->n_soft || in->len < 5u || !is_soft(in->ip + in->len - 4u)) return false;
    uint32_t v;
    memcpy(&v, fast_memory + in->ip + in->len - 4u, 4);
    return v == value;
}
static void load_soft(int h, const pm32_insn_t *in)
{
    T.soft_read = true;
    arm_mov32(E, h, 0x11000000u + in->ip + in->len - 4u);
    arm_ls_imm(E, LS_LDR, h, h, 0);
}

/* Where the operand is. Before anything of the instruction is done: it may
 * leave the trace. certain: it must be checked. */
static place_t locate(const pm32_insn_t *in, bool store, bool certain)
{
    unsigned base = in->ea.base, index = in->ea.index;
    unsigned scale = in->ea.scale;
    const int32_t d = (int32_t)in->ea.disp;
    const uint32_t seen = rec.ea[T.i];
    const bool fine = store ? in_window(seen) : in_extended(seen);
    bool stores = store;
    if (index == PM32_NO_REG && base != PM32_NO_REG && scale) { index = base; base = PM32_NO_REG; }     /* (as XRIP: it is scaled) */
    if (d && soft_tail(in, in->ea.disp)) {
        load_soft(A_R0, in);
        T.p = NOWHERE;
        if (base != PM32_NO_REG) arm_dp_reg(E, DP_ADD, 0, A_R0, A_R0, R(base), SH_LSL, 0);
        if (index != PM32_NO_REG) arm_dp_reg(E, DP_ADD, 0, A_R0, A_R0, R(index), SH_LSL, (int)scale);
        goto linear;
    }
    if (index != PM32_NO_REG && base != PM32_NO_REG && !scale && T.max[base] < T.max[index]) {
        const unsigned g = base; base = index; index = g;
    }
    const uint32_t bound = index == PM32_NO_REG ? 0 : T.max[index] >> (31u - scale) ? UINT32_MAX : T.max[index] << scale;
    if (base == PM32_NO_REG) {
        const uint32_t a = in->ea.disp;
        if (bound < 0x1000000u && a < 0x1000000u &&
            (store ? in_window(a) && in_window(a + bound) : in_extended(a) && in_extended(a + bound))) {
            const int32_t off = point(ABSOLUTE, d, index != PM32_NO_REG);
            if (index == PM32_NO_REG) return (place_t){ AT_HOST, A_R0, 0, 0, off };
            return (place_t){ AT_TABLE, A_R0, (uint8_t)R(index), (uint8_t)scale, 0 };
        }
        T.p = NOWHERE;
        if (index == PM32_NO_REG) arm_mov32(E, A_R0, a);
        else {
            if (d) { arm_mov32(E, A_R12, a); arm_dp_reg(E, DP_ADD, 0, A_R0, A_R12, R(index), SH_LSL, (int)scale); }
            else arm_dp_reg(E, DP_ORR, 0, A_R0, A_PC, R(index), SH_LSL, (int)scale);
        }
        goto linear;
    }
    if (bound < 0x2000u) {
        const bool both = known(base, d, store) && (!bound || known(base, d + (int32_t)bound, store));
        if (!both && fine && (certain || used_again(base, &stores))) {
            if (!store && !in_window(seen)) stores = false;
            check(base, d, stores);
        }
        if (known(base, d, store) && (!bound || known(base, d + (int32_t)bound, store))) {
            if (index == PM32_NO_REG) {
                if (!d) return (place_t){ T.p == base ? AT_HOST : AT_CHECKED, (uint8_t)(T.p == base ? A_R0 : R(base)), 0, 0,
                                          T.p == base ? point(base, 0, false) : 0 };
                const int32_t off = point(base, d, false);
                return (place_t){ AT_HOST, A_R0, 0, 0, off };
            }
            point(base, d, true);
            return (place_t){ AT_TABLE, A_R0, (uint8_t)R(index), (uint8_t)scale, 0 };
        }
    }
    if (index == PM32_NO_REG && !d) {
        if (!certain) return (place_t){ AT_LINEAR, (uint8_t)R(base), 0, 0, 0 };
        check(base, 0, store);
        return (place_t){ AT_CHECKED, (uint8_t)R(base), 0, 0, 0 };
    }
    T.p = NOWHERE;
    if (index == PM32_NO_REG) add_imm(A_R0, R(base), d);
    else {
        arm_dp_reg(E, DP_ADD, 0, A_R0, R(base), R(index), SH_LSL, (int)scale);
        if (d > -4096 && d < 4096) add_imm(A_R0, A_R0, d);
        else { arm_mov32(E, A_R12, (uint32_t)d); arm_dp_reg(E, DP_ADD, 0, A_R0, A_R0, A_R12, SH_LSL, 0); }
    }
linear:
    if (certain) {
        compare_address(A_R0, 0, store);
        again_if(C_CS);
        return (place_t){ AT_CHECKED, A_R0, 0, 0, 0 };
    }
    return (place_t){ AT_LINEAR, A_R0, 0, 0, 0 };
}

static void access(int kind, int t, const place_t *p)
{
    if (p->how != AT_LINEAR) { encode(kind, t, p); return; }
    compare_address(p->reg, 0, kind >= S8);
    const bool lost = kind >= S8 && t == A_LR;          /* by BL: r12 has it then */
    arm_e16(E, lost ? 0xBF32 : 0xBF34);         /* ITEE LO, ITE LO */
    encode(kind, t, p);
    if (lost) arm_e16(E, 0x46F4);
    call_out(f32j_slow, true);
    if (kind >= S8) site_here();
}

static void load(const pm32_insn_t *in, int kind, int t)
{
    const place_t p = locate(in, false, false);
    access(kind, t, &p);
}
static void store(const pm32_insn_t *in, int size, int t)
{
    const place_t p = locate(in, true, false);
    if (p.how == AT_LINEAR && rec.ea[T.i] - 0xA0000u < 0x10000u) {
        arm_mov(E, A_R12, t);
        if (p.reg != A_R0) arm_mov(E, A_R0, p.reg);
        T.p = NOWHERE;
        call_out(size == 8 ? f32j_vga8 : size == 16 ? f32j_vga16 : f32j_vga32, true);
        site_here();
        return;
    }
    access(size == 8 ? S8 : size == 16 ? S16 : S32, t, &p);
}

/* The interpreter does it */
static void step(void)
{
    T.soft_read = true;
    call_out(f32j_step, true);
    word(rec.in[T.i].ip);
    site_here();
    forget_registers();
    T.host = HOST_NONE;
}

/* ---- operands ---- */
/* A register whose low bits are the value: a guest register, or t. exact:
 * zero-extended */
static int value(const pm32_insn_t *in, const pm32_operand_t *o, int size, int t, bool exact)
{
    if (o->kind == PM32_MEM) { load(in, size == 8 ? L8 : size == 16 ? L16 : L32, t); return t; }
    if (o->kind == PM32_IMM) {
        if (size == 32 && soft_tail(in, o->imm)) load_soft(t, in);
        else arm_mov32(E, t, size == 32 ? o->imm : o->imm & (size == 8 ? 0xFFu : 0xFFFFu));
        return t;
    }
    if (size == 32) return R(o->reg);
    if (size == 8 && (o->reg & 4u)) { arm_ubfx(E, t, R(o->reg & 3u), 8, 8); return t; }
    if (!exact || T.max[o->reg] <= (size == 8 ? 0xFFu : 0xFFFFu)) return R(o->reg);
    zext(t, R(o->reg), size);
    return t;
}
/* The low bits of h into a register; h keeps */
static void put(const pm32_operand_t *o, int size, int h)
{
    if (size == 32) {
        if (h != R(o->reg)) arm_mov(E, R(o->reg), h);
        wrote(o->reg);
        return;
    }
    const unsigned g = size == 8 ? o->reg & 3u : o->reg;
    arm_bfi(E, R(g), h, size == 8 && (o->reg & 4u) ? 8 : 0, size);
    wrote_part(g, size == 16 || (o->reg & 4u) ? 0xFFFFu : 0xFFu);
}
/* May a value of so many bits replace the whole register? */
static bool whole(const pm32_operand_t *o, int size)
{
    return o->kind == PM32_REG && (size == 16 ? T.max[o->reg] <= 0xFFFFu : size == 8 && o->reg < 4u && T.max[o->reg] <= 0xFFu);
}

/* ---- flags ---- */
/* Between the instruction that sets the host's flags and the one that reads
 * them: no address to check, nothing that needs flags itself */
static bool leaves_flags(const pm32_insn_t *in)
{
    if (memory_operand(in) && in->op != PM32_LEA) return false;
    switch (in->op) {
    case PM32_MOV: case PM32_LEA: case PM32_MOVZX: case PM32_MOVSX: case PM32_NOP: case PM32_NOT: case PM32_CLD: return true;
    case PM32_XCHG: case PM32_CBW: case PM32_CWD: return in->width == 32 && in->a.width != 8;
    default: return false;
    }
}
/* This instruction sets flags; ok: those that are x86's in the host then,
 * sense HOST_*. Must they be in memory, too? */
static bool must_keep(unsigned ok, int sense, unsigned defines)
{
    unsigned live = T.need[T.i] & defines;
    bool clean = true;
    T.quiet_to = T.i;
    for (unsigned j = T.i + 1u; j < T.n && live; ++j) {
        const pm32_insn_t *const in = &rec.in[j];
        unsigned d, u;
        insn_flags(in, &d, &u);
        const bool cc = in->op == PM32_JCC || (in->op == PM32_SETCC && in->a.kind == PM32_REG);
        if (u & live) {
            if (!clean || (u & ~ok) || (cc && (in->sub >> 1) == 3 && sense == HOST_ADD) ||
                !(cc || (in->op == PM32_ALU && in->a.width == 32 && !memory_operand(in))))
                return true;
            T.quiet_to = j;
        } else if (u & ~ok) clean = false;      /* (it takes the others from memory) */
        if (T.exit_need[j] & live) return true;
        if (!cc && !leaves_flags(in)) clean = false;
        live &= ~d;
    }
    return live & T.end_need;
}
static void operands(int a, int b) { arm_strd(E, a, b, A_SP, K_DST); }
/* The host's flags and the result, at bit 31, for the interpreter; r12 is lost */
static void keep(int sense, int res, int size, bool with_operands, bool old_carry)
{
    mrs(A_R12);
    if (sense == HOST_SUB) arm_dp_imm(E, DP_EOR, 0, A_R12, A_R12, 0x20000000u);
    if (old_carry) {
        const int t = res == A_LR ? A_R0 : A_LR;
        if (t == A_R0) T.p = NOWHERE;
        arm_ls_imm(E, LS_LDR, t, A_SP, K_NZ);
        arm_ubfx(E, t, t, 29, 1);
        arm_bfi(E, A_R12, t, 29, 1);
    }
    arm_dp_imm(E, DP_ORR, 0, A_R12, A_R12, (size == 8 ? 1u : size == 16 ? 4u : 0u) | (with_operands ? 8u : 2u));
    arm_strd(E, A_R12, res, A_SP, K_NZ);
}
static void host_flags(int sense, unsigned ok) { T.host = (uint8_t)sense; T.host_ok = (uint8_t)ok; }

/* The host's condition for the x86 one; the flags come from memory if they must */
static int condition(unsigned cc)
{
    const unsigned kind = cc >> 1, u = cond_flags(cc);
    int cond;
    if (!T.host || (u & ~T.host_ok) || (kind == 3 && T.host == HOST_ADD)) {
        arm_ls_imm(E, LS_LDR, A_R12, A_SP, K_NZ);
        if (kind == 3) {
            arm_dp_imm(E, DP_AND, 1, A_PC, A_R12, 0x60000000u);
            T.host = HOST_NONE;
            return C_NE ^ (int)(cc & 1u);
        }
        msr(A_R12);
        host_flags(HOST_ADD, F_C | F_Z | F_S | F_O);
    }
    if (T.host == HOST_SUB) {
        static const uint8_t map[8] = { C_VS, C_CC, C_EQ, C_LS, C_MI, 0, C_LT, C_LE };
        cond = map[kind];
    } else {
        static const uint8_t map[8] = { C_VS, C_CS, C_EQ, 0, C_MI, 0, C_LT, C_LE };
        cond = map[kind];
    }
    return cond ^ (int)(cc & 1u);
}
/* x86's C into the host's, as ADC or SBC wants it; r12 is lost */
static void carry_in(bool sub)
{
    const int want = sub ? HOST_SUB : HOST_ADD;
    if (T.hostin && (T.hostin_ok & F_C)) {
        if (T.hostin == want) return;
        mrs(A_R12);
        arm_dp_imm(E, DP_EOR, 0, A_R12, A_R12, 0x20000000u);
    } else {
        arm_ls_imm(E, LS_LDR, A_R12, A_SP, K_NZ);
        if (sub) arm_dp_imm(E, DP_EOR, 0, A_R12, A_R12, 0x20000000u);
    }
    msr(A_R12);
}

/* ---- arithmetic ---- */
#define FLAGS (F_C | F_Z | F_S | F_O)

/* A memory operand to be read and written: r0 or a register stays its place.
 * False: it is not where stores may go. */
static bool open_memory(const pm32_insn_t *in, int kind, int t, place_t *p)
{
    if (!in_window(rec.ea[T.i])) return false;
    *p = locate(in, true, true);
    encode(kind, t, p);
    return true;
}
static void close_memory(int size, int t, const place_t *p) { encode(size == 8 ? S8 : size == 16 ? S16 : S32, t, p); }

static void operate(int op, int s, int d, int n, int m, bool is_imm, uint32_t imm)     /* r12 may be lost */
{
    if (is_imm) {
        if (arm_dp_imm(E, op, s, d, n, imm)) return;
        if (!s && d != A_PC && (op == DP_ADD || op == DP_SUB)) { add_imm(d, n, (int32_t)(op == DP_ADD ? imm : 0u - imm)); return; }
        if (!s && op == DP_AND && arm_dp_imm(E, DP_BIC, 0, d, n, ~imm)) return;
        arm_mov32(E, A_R12, imm);
        m = A_R12;
    }
    arm_dp_reg(E, op, s, d, n, m, SH_LSL, 0);
}

static void alu(const pm32_insn_t *in)
{
    static const uint8_t ops[9] = { DP_ADD, DP_ORR, DP_ADC, DP_SBC, DP_AND, DP_SUB, DP_EOR, DP_SUB, DP_AND };
    const int size = in->a.width, s = 32 - size, op = ops[in->sub];
    const unsigned need = T.need[T.i];
    const bool writes = in->sub < ALU_CMP, logic = op == DP_AND || op == DP_ORR || op == DP_EOR;
    const bool carry = in->sub == ALU_ADC || in->sub == ALU_SBB, sub = op == DP_SUB || op == DP_SBC;
    const bool memory = writes && in->a.kind == PM32_MEM;
    const bool same = in->a.kind == PM32_REG && in->b.kind == PM32_REG && in->a.reg == in->b.reg;
    const bool soft = in->b.kind == PM32_IMM && size == 32 && soft_tail(in, in->b.imm);
    const bool is_imm = in->b.kind == PM32_IMM && !soft;
    const uint32_t imm = size == 32 ? in->b.imm : in->b.imm & (size == 8 ? 0xFFu : 0xFFFFu);
    const int sense = sub || logic ? HOST_SUB : HOST_ADD;
    if (memory_operand(in)) T.hostin = HOST_NONE;       /* (it is looked up first) */
    if (carry && size != 32) { step(); return; }
    if (memory && !in_window(rec.ea[T.i])) { step(); return; }
    const bool kept = need && must_keep(FLAGS, sense, F_ALL);
    const bool aux = kept && !logic && (need & F_A);

    if (same && writes && (op == DP_EOR || op == DP_SUB)) {
        const unsigned g = size == 8 ? in->a.reg & 3u : in->a.reg;
        if (size == 32 || (size == 16 && T.max[g] <= 0xFFFFu) || (in->a.reg < 4u && T.max[g] <= 0xFFu)) {
            constant(R(g), 0);
            wrote(g);
            T.max[g] = 0;
        } else {
            arm_dp_imm(E, DP_BIC, 0, R(g), R(g), size == 16 ? 0xFFu : in->a.reg & 4u ? 0xFF00u : 0xFFu);
            if (size == 16) arm_dp_imm(E, DP_BIC, 0, R(g), R(g), 0xFF00u);
            wrote_part(g, size == 8 && in->a.reg < 4u ? 0xFFu : 0xFFFFu);
        }
        if (!need) return;
        arm_mov32(E, A_LR, 0);
        cmp_imm(A_LR, 0);
        if (kept) keep(HOST_SUB, A_LR, size, false, false);
        host_flags(HOST_SUB, FLAGS);
        return;
    }
    if (!writes && !need) {                             /* (the latches of the VGA want the read) */
        if (memory_operand(in)) load(in, size == 8 ? L8 : size == 16 ? L16 : L32, A_LR);
        return;
    }

    if (size == 32) {
        place_t p;
        int ha, hb = A_R12;
        if (memory) {
            open_memory(in, L32, A_LR, &p);
            ha = A_LR;
            if (soft) load_soft(A_R12, in);
            else if (!is_imm) hb = R(in->b.reg);
        } else if (in->a.kind == PM32_MEM) {
            load(in, L32, A_LR);
            ha = A_LR;
            if (soft) load_soft(A_R12, in);
            else if (!is_imm) hb = R(in->b.reg);
        } else {
            ha = R(in->a.reg);
            if (in->b.kind == PM32_MEM) { load(in, L32, A_LR); hb = A_LR; }
            else if (soft) load_soft(A_R12, in);
            else if (!is_imm) hb = R(in->b.reg);
        }
        const int d = !writes || memory ? A_LR : ha;
        if (aux) {
            int b = hb;
            if (is_imm) { arm_mov32(E, A_R12, imm); b = A_R12; }
            operands(ha, b);
        }
        if (carry) {
            if (hb == A_R12 && !is_imm) { arm_mov(E, A_R0, hb); hb = A_R0; T.p = NOWHERE; if (memory) { T.failed = true; return; } }
            carry_in(sub);
            operate(op, need != 0, d, ha, hb, is_imm, imm);
        } else if (logic) {
            if (same) { if (need) cmp_imm(ha, 0); }     /* AND, OR, TEST with itself */
            else if (need && !kept && !(need & ~(F_Z | F_S))) {
                operate(op, 1, writes ? d : A_PC, ha, hb, is_imm, imm);
                host_flags(HOST_SUB, F_Z | F_S);
            } else {
                operate(op, 0, d, ha, hb, is_imm, imm);
                if (need) cmp_imm(d, 0);
            }
        } else if (!writes && !kept) {
            operate(DP_SUB, 1, A_PC, ha, hb, is_imm, imm);
        } else {
            operate(op, need != 0 ? 1 : 0, d, ha, hb, is_imm, imm);
        }
        const int res = logic && same ? ha : d;
        if (memory) close_memory(32, A_LR, &p);
        if (kept) keep(sense, res, 32, aux, false);
        if (need && !(logic && !same && !kept && !(need & ~(F_Z | F_S)))) host_flags(sense, FLAGS);
        if (memory || !writes || (logic && same)) return;
        const unsigned g = in->a.reg;
        if (is_imm && !carry && !logic) { moved(g, (int32_t)(sub ? 0u - imm : imm)); return; }
        const uint32_t max = is_imm && op == DP_AND ? (imm < T.max[g] ? imm : T.max[g]) :
                             op == DP_AND && in->b.kind == PM32_REG && T.max[in->b.reg] < T.max[g] ? T.max[in->b.reg] :
                             op == DP_AND ? T.max[g] : UINT32_MAX;
        wrote(g);
        T.max[g] = max;
        return;
    }

    /* 8 and 16 bits */
    if (!need && in->a.kind == PM32_REG && is_imm && logic) {   /* in place */
        const unsigned g = size == 8 ? in->a.reg & 3u : in->a.reg, up = size == 8 && in->a.reg >= 4u ? 8 : 0;
        const uint32_t k = (op == DP_AND ? ~imm & (size == 8 ? 0xFFu : 0xFFFFu) : imm) << up;
        if (!k) return;
        if (arm_dp_imm(E, op == DP_AND ? DP_BIC : op, 0, R(g), R(g), k)) {
            const uint32_t max = T.max[g];
            wrote_part(g, size == 16 || up ? 0xFFFFu : 0xFFu);
            if (op == DP_AND) T.max[g] = !up && max <= (size == 8 ? 0xFFu : 0xFFFFu) && imm < max ? imm : max;
            return;
        }
    }
    unsigned next = T.i;
    if (need && !kept) next = T.quiet_to;
    const unsigned kind = next > T.i && next < T.n && rec.in[next].op == PM32_JCC ? rec.in[next].sub >> 1 : 8;
    if (!writes && need && !kept && !(need & ~(F_C | F_Z)) && kind >= 1 && kind <= 3 &&
        (in->sub == ALU_CMP || same || need == F_Z)) {  /* unsigned */
        if (in->sub == ALU_TEST && is_imm && in->a.kind == PM32_REG) {
            const uint32_t k = size == 8 && in->a.reg >= 4u ? imm << 8 : imm;
            operate(DP_AND, 1, A_PC, R(size == 8 ? in->a.reg & 3u : in->a.reg), 0, true, k);
        } else if (in->sub == ALU_TEST) {
            if (same) { cmp_imm(value(in, &in->a, size, A_LR, true), 0); host_flags(HOST_SUB, F_C | F_Z); return; }
            const int ha = value(in, &in->a, size, A_LR, true);
            const int hb = is_imm ? 0 : value(in, &in->b, size, A_R12, true);
            operate(DP_AND, 1, A_PC, ha, hb, is_imm, imm);
        } else {
            int ha, hb = 0;
            if (in->b.kind == PM32_MEM) { hb = value(in, &in->b, size, A_LR, true); ha = value(in, &in->a, size, A_R12, true); }
            else { ha = value(in, &in->a, size, A_LR, true); if (!is_imm) hb = value(in, &in->b, size, A_R12, true); }
            operate(DP_SUB, 1, A_PC, ha, hb, is_imm, imm);
        }
        host_flags(HOST_SUB, in->sub == ALU_TEST ? F_Z : F_C | F_Z);
        return;
    }
    {
        place_t p;
        int ha, hb = 0;
        const int kind_of_load = size == 8 ? L8 : L16;
        if (memory) {
            open_memory(in, kind_of_load, A_LR, &p);
            ha = A_LR;
            if (!is_imm) hb = value(in, &in->b, size, A_R12, false);
        } else if (in->b.kind == PM32_MEM) {
            hb = value(in, &in->b, size, A_LR, false);
            ha = value(in, &in->a, size, A_R12, false);
        } else {
            ha = value(in, &in->a, size, A_LR, false);
            if (!is_imm) hb = same ? ha : value(in, &in->b, size, A_R12, false);
        }
        if (!need) {
            operate(op, 0, A_LR, ha, hb, is_imm, imm);
            if (memory) close_memory(size, A_LR, &p); else put(&in->a, size, A_LR);
            return;
        }
        if (aux) {                                       /* both at bit 31 */
            if (ha == A_R12) { arm_mov(E, A_R0, ha); ha = A_R0; T.p = NOWHERE; }
            if (is_imm) arm_mov32(E, A_R12, imm << s); else arm_lsl(E, A_R12, hb, s);
            arm_lsl(E, A_LR, ha, s);
            operands(A_LR, A_R12);
            arm_dp_reg(E, op, 1, A_LR, A_LR, A_R12, SH_LSL, 0);
        } else {
            if (hb == A_LR) { arm_mov(E, A_R0, hb); hb = A_R0; T.p = NOWHERE; if (memory) { T.failed = true; return; } }
            arm_lsl(E, A_LR, ha, s);
            if (is_imm) operate(op, !logic, A_LR, A_LR, 0, true, imm << s);
            else arm_dp_reg(E, op, !logic, A_LR, A_LR, hb, SH_LSL, s);
            if (logic) cmp_imm(A_LR, 0);
        }
        if (memory) { arm_lsr(E, A_R12, A_LR, s); close_memory(size, A_R12, &p); }
        if (kept) keep(sense, A_LR, size, aux, false);
        host_flags(sense, FLAGS);
        if (!writes || memory) return;
        arm_lsr(E, A_LR, A_LR, s);
        put(&in->a, size, A_LR);
    }
}

static void inc_dec(const pm32_insn_t *in)
{
    const int size = in->a.width, s = 32 - size, op = in->sub ? DP_SUB : DP_ADD, sense = in->sub ? HOST_SUB : HOST_ADD;
    const unsigned need = T.need[T.i] & (F_ALL & ~F_C), ok = F_Z | F_S | F_O;
    const bool memory = in->a.kind == PM32_MEM;
    if (memory && !in_window(rec.ea[T.i])) { step(); return; }
    const bool kept = must_keep(ok, HOST_SUB, F_ALL & ~F_C), aux = kept && (need & F_A);
    place_t p;
    int h = 0;
    if (memory) { open_memory(in, size == 8 ? L8 : size == 16 ? L16 : L32, A_LR, &p); h = A_LR; }
    else if (size != 32) h = value(in, &in->a, size, A_LR, false);
    else h = R(in->a.reg);
    if (!need) {
        const int d = size == 32 ? h : A_LR;
        add_imm(d, h, in->sub ? -1 : 1);
        if (memory) close_memory(size, d, &p);
        else if (size != 32) put(&in->a, size, d);
        else moved(in->a.reg, in->sub ? -1 : 1);
        return;
    }
    int d = h;
    if (size != 32) { arm_lsl(E, A_LR, h, s); d = A_LR; }
    if (aux) { arm_mov32(E, A_R12, 1u << s); operands(d, A_R12); }
    arm_dp_imm(E, op, 1, d, d, 1u << s);
    if (memory) {
        if (size != 32) arm_lsr(E, A_R12, d, s);
        close_memory(size, size != 32 ? A_R12 : d, &p);
    }
    if (kept) keep(sense, d, size, aux, (T.need[T.i] & F_C) != 0);
    host_flags(HOST_SUB, ok);
    if (memory) return;
    if (size != 32) { arm_lsr(E, A_LR, A_LR, s); put(&in->a, size, A_LR); }
    else moved(in->a.reg, in->sub ? -1 : 1);
}

static void negate(const pm32_insn_t *in)
{
    const int size = in->a.width, s = 32 - size;
    const unsigned need = T.need[T.i];
    if (in->a.kind == PM32_MEM) { step(); return; }
    const bool kept = need && must_keep(FLAGS, HOST_SUB, F_ALL), aux = kept && (need & F_A);
    int h = value(in, &in->a, size, A_LR, false);
    if (!need) {
        const int d = size == 32 ? h : A_LR;
        arm_dp_imm(E, DP_RSB, 0, d, h, 0);
        put(&in->a, size, d);
        return;
    }
    if (size != 32) { arm_lsl(E, A_LR, h, s); h = A_LR; }
    if (aux) { arm_mov32(E, A_R12, 0); operands(A_R12, h); }
    arm_dp_imm(E, DP_RSB, 1, h, h, 0);
    if (kept) keep(HOST_SUB, h, size, aux, false);
    host_flags(HOST_SUB, FLAGS);
    if (size != 32) arm_lsr(E, A_LR, A_LR, s);
    put(&in->a, size, h);
}

static void shift(const pm32_insn_t *in)
{
    const int size = in->a.width, s = 32 - size;
    const bool by_imm = in->b.kind == PM32_IMM, memory = in->a.kind == PM32_MEM, wide = size == 32;
    const unsigned n = in->b.imm & 31u;
    if (by_imm && !n) { if (memory) step(); return; }
    if (in->sub == 2 || in->sub == 3) { step(); return; }
    const unsigned need = T.need[T.i] & (in->sub < 4 ? F_C | F_O : F_ALL);
    if (need && (!by_imm || in->sub < 4)) { step(); return; }
    if (memory && !in_window(rec.ea[T.i])) { step(); return; }
    const int sh = in->sub == 4 ? SH_LSL : in->sub == 5 ? SH_LSR : SH_ASR;
    const bool tested = need && !(need & F_C) && in->sub != 4 && !(in->sub == 5 && n == 1u);        /* C is not wanted: V = 0 */
    const bool kept = need && must_keep(tested ? FLAGS & ~F_C : F_C | F_Z | F_S, tested ? HOST_SUB : HOST_ADD, F_ALL);
    if (kept && (!wide || memory)) { step(); return; }
    place_t p;
    int h;
    if (memory) { open_memory(in, size == 8 ? L8 : size == 16 ? L16 : L32, A_LR, &p); h = A_LR; }
    else h = value(in, &in->a, size, A_LR, in->sub == 5);
    int d = wide && !memory ? h : A_LR;
    if (in->sub < 4) {                                  /* rotates */
        if (!wide) {
            if (size == 8) { zext(A_LR, h, 8); arm_dp_reg(E, DP_ORR, 0, A_LR, A_LR, A_LR, SH_LSL, 8); }
            else arm_uxth(E, A_LR, h);
            arm_dp_reg(E, DP_ORR, 0, A_LR, A_LR, A_LR, SH_LSL, 16);
            h = A_LR;
        }
        if (by_imm) {
            const unsigned k = in->sub ? n : 32u - n;
            arm_shift_imm(E, SH_ROR, d, h, (int)k);
        } else {
            arm_dp_imm(E, DP_AND, 0, A_R12, R(CX), 31);
            if (!in->sub) arm_dp_imm(E, DP_RSB, 0, A_R12, A_R12, 32);
            arm_shift_reg(E, SH_ROR, d, h, A_R12);
        }
    } else if (!by_imm) {
        arm_dp_imm(E, DP_AND, 0, A_R12, R(CX), 31);
        if (in->sub == 7 && !wide) { sext(A_LR, h, size); h = A_LR; }
        arm_shift_reg(E, sh, d, h, A_R12);
    } else if (!need) {
        if (in->sub == 7 && !wide) { sext(A_LR, h, size); h = A_LR; }
        arm_shift_imm(E, sh, d, h, (int)n);
    } else {
        if (!wide && in->sub == 4) { arm_lsl(E, A_LR, h, s); h = A_LR; }
        else if (!wide && in->sub == 7) { sext(A_LR, h, size); h = A_LR; }
        if (tested) {
            arm_shift_imm(E, sh, d, h, (int)n);
            cmp_imm(d, 0);
            if (kept) keep(HOST_SUB, d, 32, false, false);
            host_flags(HOST_SUB, FLAGS & ~F_C);
        } else {
            arm_dp_reg(E, DP_ORR, 1, d, A_PC, h, sh, (int)n);
            if (kept) {
                mrs(A_R12);
                if (in->sub == 4) {                     /* V = C ^ N */
                    arm_dp_reg(E, DP_EOR, 0, A_LR, A_R12, A_R12, SH_LSL, 2);
                    arm_lsr(E, A_LR, A_LR, 31);
                    arm_bfi(E, A_R12, A_LR, 28, 1);
                } else if (in->sub == 5 && n == 1u) {   /* the sign it had */
                    arm_ubfx(E, A_LR, d, 30, 1);
                    arm_bfi(E, A_R12, A_LR, 28, 1);
                } else arm_dp_imm(E, DP_BIC, 0, A_R12, A_R12, 0x10000000u);
                arm_dp_imm(E, DP_ORR, 0, A_R12, A_R12, 2);
                arm_strd(E, A_R12, d, A_SP, K_NZ);
            }
            host_flags(HOST_ADD, F_C | F_Z | F_S);
        }
        if (!wide && in->sub == 4) arm_lsr(E, A_LR, A_LR, s);
    }
    if (memory) { close_memory(size, A_LR, &p); return; }
    if (!wide) { put(&in->a, size, A_LR); return; }
    const uint32_t max = in->sub == 5 && by_imm ? T.max[in->a.reg] >> n : UINT32_MAX;
    wrote(in->a.reg);
    T.max[in->a.reg] = max;
}

static void double_shift(const pm32_insn_t *in)
{
    if (T.need[T.i] || in->a.kind != PM32_REG || in->a.width != 32 || in->c.kind != PM32_IMM) { step(); return; }
    const int n = (int)(in->c.imm & 31u), a = R(in->a.reg), b = R(in->b.reg);
    if (!n) return;
    const bool left = in->op == PM32_SHLD;
    arm_shift_imm(E, left ? SH_LSL : SH_LSR, A_R12, a, n);
    arm_dp_reg(E, DP_ORR, 0, a, A_R12, b, left ? SH_LSR : SH_LSL, 32 - n);
    wrote(in->a.reg);
}

static void multiply(const pm32_insn_t *in)
{
    if (T.need[T.i] & (F_C | F_O)) { step(); return; }
    if (in->op == PM32_IMUL) {
        const int size = in->a.width;
        const int hb = value(in, &in->b, size, A_LR, false);
        int hc = R(in->a.reg);
        if (in->c.kind == PM32_IMM) hc = value(in, &in->c, size, A_R12, false);
        const int d = size == 32 ? R(in->a.reg) : A_LR;
        arm_mul(E, d, hb, hc);
        put(&in->a, size, d);
        return;
    }
    if (in->sub > 5 || in->a.width != 32) { step(); return; }
    const int h = value(in, &in->a, 32, A_LR, false);
    arm_e32(E, (uint16_t)((in->sub == 4 ? 0xFBA0u : 0xFB80u) | (unsigned)R(AX)), (uint16_t)(R(AX) << 12 | R(DX) << 8 | h));
    wrote(AX);
    wrote(DX);
}

/* ---- moves ---- */
static void lea(const pm32_insn_t *in)
{
    const unsigned g = in->a.reg;
    unsigned base = in->ea.base, index = in->ea.index, scale = in->ea.scale;
    const int32_t d = (int32_t)in->ea.disp;
    const int h = R(g);
    if (index == PM32_NO_REG && base != PM32_NO_REG && scale) { index = base; base = PM32_NO_REG; }
    if (d && soft_tail(in, in->ea.disp)) {
        load_soft(A_R12, in);
        if (base != PM32_NO_REG) arm_dp_reg(E, DP_ADD, 0, A_R12, A_R12, R(base), SH_LSL, 0);
        if (index != PM32_NO_REG) arm_dp_reg(E, DP_ADD, 0, A_R12, A_R12, R(index), SH_LSL, (int)scale);
        arm_mov(E, h, A_R12);
        wrote(g);
        return;
    }
    if (index == PM32_NO_REG) {
        if (base == PM32_NO_REG) { constant(h, (uint32_t)d); wrote(g); T.max[g] = (uint32_t)d; return; }
        add_imm(h, R(base), d);
        if (base == g) moved(g, d);
        else {
            wrote(g);
            if (T.chk[base].ok) {
                T.chk[g] = T.chk[base];
                moved(g, d);
            }
        }
        return;
    }
    if (base != PM32_NO_REG) arm_dp_reg(E, DP_ADD, 0, h, R(base), R(index), SH_LSL, (int)scale);
    else if (scale) arm_shift_imm(E, SH_LSL, h, R(index), (int)scale);
    else if (h != R(index)) arm_mov(E, h, R(index));
    add_imm(h, h, d);
    wrote(g);
}

static void move(const pm32_insn_t *in)
{
    const int size = in->a.width;
    if (in->a.kind == PM32_MEM) {
        if (in->b.kind == PM32_IMM) {
            const place_t p = locate(in, true, false);
            const bool soft = size == 32 && soft_tail(in, in->b.imm);
            if (soft) load_soft(A_LR, in); else arm_mov32(E, A_LR, size == 32 ? in->b.imm : in->b.imm & 0xFFFFu);
            access(size == 8 ? S8 : size == 16 ? S16 : S32, A_LR, &p);
            return;
        }
        const int h = value(in, &in->b, size, A_LR, false);
        store(in, size, h);
        return;
    }
    const unsigned g = size == 8 ? in->a.reg & 3u : in->a.reg;
    if (size == 32) {
        if (in->b.kind == PM32_IMM) {
            const bool soft = soft_tail(in, in->b.imm);
            if (soft) load_soft(R(g), in); else constant(R(g), in->b.imm);
            wrote(g);
            if (!soft) T.max[g] = in->b.imm;
        } else if (in->b.kind == PM32_MEM) {
            load(in, L32, R(g));
            wrote(g);
        } else if (in->b.reg != g) {
            arm_mov(E, R(g), R(in->b.reg));
            wrote(g);
            T.max[g] = T.max[in->b.reg];
            T.chk[g] = T.chk[in->b.reg];
        }
        return;
    }
    if (whole(&in->a, size)) {                          /* the upper bits are 0 */
        if (in->b.kind == PM32_MEM) load(in, size == 8 ? L8 : L16, R(g));
        else if (in->b.kind == PM32_IMM) constant(R(g), in->b.imm & (size == 8 ? 0xFFu : 0xFFFFu));
        else if (size == 8 && in->b.reg >= 4u) arm_ubfx(E, R(g), R(in->b.reg & 3u), 8, 8);
        else zext(R(g), R(in->b.reg), size);
        wrote(g);
        T.max[g] = size == 8 ? 0xFFu : 0xFFFFu;
        return;
    }
    if (in->b.kind == PM32_IMM && size == 8) {
        const unsigned up = in->a.reg & 4u ? 8 : 0;
        if ((in->b.imm & 0xFFu) == 0xFFu) arm_dp_imm(E, DP_ORR, 0, R(g), R(g), 0xFFu << up);
        else {
            arm_dp_imm(E, DP_BIC, 0, R(g), R(g), 0xFFu << up);
            if (in->b.imm & 0xFFu) arm_dp_imm(E, DP_ORR, 0, R(g), R(g), (in->b.imm & 0xFFu) << up);
        }
        wrote_part(g, up ? 0xFFFFu : 0xFFu);
        return;
    }
    put(&in->a, size, value(in, &in->b, size, A_LR, false));
}

static void extend(const pm32_insn_t *in)
{
    const int from = in->b.width, to = in->a.width;
    const bool sx = in->op == PM32_MOVSX;
    const unsigned g = in->a.reg;
    const int d = to == 32 ? R(g) : A_LR;
    if (in->b.kind == PM32_MEM) load(in, sx ? from == 8 ? L8S : L16S : from == 8 ? L8 : L16, d);
    else if (from == 8 && in->b.reg >= 4u) {
        if (sx) arm_sbfx(E, d, R(in->b.reg & 3u), 8, 8); else arm_ubfx(E, d, R(in->b.reg & 3u), 8, 8);
    } else if (sx) sext(d, R(in->b.reg), from);
    else zext(d, R(in->b.reg), from);
    if (to != 32) { put(&in->a, 16, d); return; }
    wrote(g);
    if (!sx) T.max[g] = from == 8 ? 0xFFu : 0xFFFFu;
}

/* ---- the stack ---- */
/* Is ESP + d known to be in memory, from now on at least? */
static bool stack_known(int32_t d, bool window)
{
    if (known(SP, d, window)) return true;
    const uint32_t at = rec.sp[T.i] + (uint32_t)d;
    if (window ? !in_window(at) : !in_extended(at)) return false;
    bool stores = window;
    used_again(SP, &stores);
    check(SP, d, stores && in_window(at));
    return true;
}
static void push(int h)
{
    const bool ok = stack_known(-4, true);
    add_imm(R(SP), R(SP), -4);
    moved(SP, -4);
    const place_t p = { ok ? AT_CHECKED : AT_LINEAR, (uint8_t)R(SP), 0, 0, 0 };
    access(S32, h, &p);
}
static void pop(int h, uint32_t more)
{
    const bool ok = stack_known(0, false);
    const place_t p = { ok ? AT_CHECKED : AT_LINEAR, (uint8_t)R(SP), 0, 0, 0 };
    access(L32, h, &p);
    add_imm(R(SP), R(SP), (int32_t)(4u + more));
    moved(SP, (int32_t)(4u + more));
}

/* The EIP in r0 must be the recorded one */
static void expect(uint32_t ip, unsigned kind)
{
    arm_mov32(E, A_R12, ip);
    arm_dp_reg(E, DP_SUB, 1, A_PC, A_R0, A_R12, SH_LSL, 0);
    leave_if(C_NE, kind, rec.in[T.i].ip);
}

static void translate_insn(const pm32_insn_t *in)
{
    T.hostin = T.host;
    T.hostin_ok = T.host_ok;
    if (T.i > T.quiet_to) T.quiet_to = T.i;
    if (in->op != PM32_JCC && in->op != PM32_SETCC && !FLAGS_STAY) T.host = HOST_NONE;
    const uint32_t fall = in->ip + in->len;
    const bool last = T.i + 1u == T.n;
    switch (in->op) {
    case PM32_NOP: break;
    case PM32_ALU: alu(in); break;
    case PM32_INCDEC: inc_dec(in); break;
    case PM32_NEG: negate(in); break;
    case PM32_SHIFT: shift(in); break;
    case PM32_SHLD: case PM32_SHRD: double_shift(in); break;
    case PM32_IMUL: case PM32_MULDIV: multiply(in); break;
    case PM32_MOV: move(in); break;
    case PM32_MOVZX: case PM32_MOVSX: extend(in); break;
    case PM32_LEA: lea(in); break;
    case PM32_NOT: {
        const int size = in->a.width;
        if (in->a.kind == PM32_MEM) { step(); break; }
        const int h = value(in, &in->a, size, A_LR, false), d = size == 32 ? h : A_LR;
        arm_dp_reg(E, DP_ORN, 0, d, A_PC, h, SH_LSL, 0);
        put(&in->a, size, d);
        break;
    }
    case PM32_XCHG: {
        if (in->a.kind == PM32_MEM || in->b.kind == PM32_MEM || in->a.width != 32) { step(); break; }
        const unsigned a = in->a.reg, b = in->b.reg;
        if (a == b) break;
        arm_mov(E, A_R12, R(a));
        arm_mov(E, R(a), R(b));
        arm_mov(E, R(b), A_R12);
        const uint32_t max = T.max[a];
        const __typeof__(T.chk[0]) c = T.chk[a];
        T.max[a] = T.max[b]; T.chk[a] = T.chk[b];
        T.max[b] = max; T.chk[b] = c;
        if (T.p == a || T.p == b) T.p = NOWHERE;
        break;
    }
    case PM32_CBW:
        if (in->width != 32) { step(); break; }
        sext(R(AX), R(AX), 16);
        wrote(AX);
        break;
    case PM32_CWD:
        if (in->width != 32) { step(); break; }
        arm_shift_imm(E, SH_ASR, R(DX), R(AX), 31);
        wrote(DX);
        break;
    case PM32_SETCC: {
        const int cond = condition(in->sub);
        arm_e16(E, (uint16_t)(0xBF00u | (unsigned)cond << 4 | (cond & 1 ? 4u : 0xCu)));     /* ITE */
        arm_dp_imm(E, DP_ORR, 0, A_LR, A_PC, 1);
        arm_dp_imm(E, DP_ORR, 0, A_LR, A_PC, 0);
        if (in->a.kind == PM32_MEM) { store(in, 8, A_LR); T.host = HOST_NONE; }
        else if (whole(&in->a, 8)) { arm_mov(E, R(in->a.reg), A_LR); wrote(in->a.reg); T.max[in->a.reg] = 1; }
        else put(&in->a, 8, A_LR);
        break;
    }
    case PM32_PUSH: {
        int h;
        if (in->a.kind == PM32_REG && in->a.reg == SP) { arm_mov(E, A_LR, R(SP)); h = A_LR; }
        else h = value(in, &in->a, 32, A_LR, false);
        push(h);
        break;
    }
    case PM32_POP:
        if (in->a.kind != PM32_REG || in->a.reg == SP) { step(); break; }
        pop(R(in->a.reg), 0);
        wrote(in->a.reg);
        break;
    case PM32_LEAVE: {
        bool ok = known(BP, 0, false);
        if (!ok && in_extended(rec.sp[T.i])) { check(BP, 0, false); ok = true; }
        const place_t p = { ok ? AT_CHECKED : AT_LINEAR, (uint8_t)R(BP), 0, 0, 0 };
        access(L32, A_LR, &p);
        add_imm(R(SP), R(BP), 4);
        wrote(SP);
        if (T.chk[BP].ok) { T.chk[SP] = T.chk[BP]; moved(SP, 4); }
        arm_mov(E, R(BP), A_LR);
        wrote(BP);
        break;
    }
    case PM32_CALL:
        arm_mov32(E, A_LR, fall);
        push(A_LR);
        break;
    case PM32_CALL_IND: {
        const int h = value(in, &in->a, 32, A_LR, false);
        arm_mov(E, A_R0, h);
        T.p = NOWHERE;
        expect(rec.next[T.i], TO_AGAIN);
        arm_mov32(E, A_LR, fall);
        push(A_LR);
        break;
    }
    case PM32_JMP: break;
    case PM32_JMP_IND: {
        const int h = value(in, &in->a, 32, A_LR, false);
        arm_mov(E, A_R0, h);
        call_out(f32j_goto, false);
        T.left = true;
        break;
    }
    case PM32_RET:
        T.p = NOWHERE;
        pop(A_R0, in->a.imm);
        if (last && rec.next[T.i] != rec.head) {
            call_out(f32j_goto, false);
            T.left = true;
        } else expect(rec.next[T.i], TO_R0);
        break;
    case PM32_JCC: {
        if (in->target == fall) break;
        const bool taken = rec.next[T.i] == in->target;
        const int cond = condition(in->sub);
        leave_if(taken ? cond ^ 1 : cond, TO_LINK, taken ? fall : in->target);
        break;
    }
    case PM32_LOOP: {
        arm_dp_imm(E, DP_SUB, 1, R(CX), R(CX), 1);
        moved(CX, -1);
        if (in->target == fall) break;
        const bool taken = rec.next[T.i] == in->target;
        leave_if(taken ? C_EQ : C_NE, TO_LINK, taken ? fall : in->target);
        break;
    }
    case PM32_CLD:                                      /* (leaves_flags(): not by the interpreter) */
        arm_ls_imm(E, LS_LDR, A_R12, A_SP, K_CPU);
        arm_ls_imm(E, LS_LDR, A_LR, A_R12, (uint32_t)offsetof(CPU, flags));
        arm_dp_imm(E, DP_BIC, 0, A_LR, A_LR, 0x400u);
        arm_ls_imm(E, LS_STR, A_LR, A_R12, (uint32_t)offsetof(CPU, flags));
        break;
    default: step(); break;
    }
}

/* flags read after each instruction, backwards along the path */
static void live_flags(void)
{
    const uint32_t end = rec.next[T.n - 1u];
    const bool loop = end == rec.head;
    unsigned live = loop ? 0 : flags_read_at(end, 2);
    T.end_need = (uint8_t)live;
    for (unsigned pass = 0; pass < 2u; ++pass) {
        const unsigned first = live;
        for (unsigned i = T.n; i--;) {
            const pm32_insn_t *const in = &rec.in[i];
            const uint32_t fall = in->ip + in->len;
            unsigned d, u;
            insn_flags(in, &d, &u);
            if (!pass) {
                T.exit_need[i] = 0;
                if (in->op == PM32_JCC || in->op == PM32_LOOP)
                    T.exit_need[i] = (uint8_t)flags_read_at(rec.next[i] == in->target ? fall : in->target, 2);
                else if (in->op == PM32_RET || in->op == PM32_CALL_IND || in->op == PM32_JMP_IND)
                    T.exit_need[i] = F_END;
            }
            live |= T.exit_need[i];
            T.need[i] = (uint8_t)live;
            live = (live & ~d) | u;
        }
        if (loop) T.end_need = (uint8_t)live;
        if (!loop || first == live) break;
    }
}

bool jit32_record_end(bool stuck)
{
    rec.on = false;
    rec.refused |= stuck;
    if (!rec.n || rec.spoiled || stale) return false;
    jit32_stats.attempts++;
    if (!wins_room(5u + rec.n * 5u / 2u)) return false;
    memset(&T, 0, __builtin_offsetof(__typeof__(T), call));
    T.failed = T.left = false;
    T.e.buf = T.code;
    T.e.cap = sizeof(T.code);
    T.n = rec.n;
    for (unsigned i = 0; i < rec.n; ++i)                /* constants that were patched since */
        if (is_soft(rec.in[i].ip + rec.in[i].len - 4u)) {
            const uint32_t ip = rec.in[i].ip;
            if (!pm32_decode(fast_memory + ip, 15, ip, &rec.in[i])) return false;
        }
    live_flags();
    forget_registers();
    /* SUBS.W r8, #n; IT MI; BLMI f32j_refill */
    arm_e32(E, 0xF1B8, (uint16_t)(0x0800u | T.n));
    arm_e16(E, 0xBF48);
    call_out(f32j_refill, true);
    for (T.i = 0; T.i < T.n; ++T.i) {
        const pm32_insn_t *const in = &rec.in[T.i];
        T.soft_read = false;
        translate_insn(in);
        /* A patch that this trace would not see must kill it. */
        for (unsigned k = 0; k < J->n_soft; ++k)
            if (J->soft[k] + 4u > in->ip && J->soft[k] < in->ip + in->len &&
                !(T.soft_read && J->soft[k] == in->ip + in->len - 4u))
                J->soft[k--] = J->soft[--J->n_soft];
    }
    const uint32_t end = rec.next[T.n - 1u];
    uint32_t loop_at = UINT32_MAX;
    if (!T.left) {
        if (end == rec.head) loop_at = E->pos;
        call_out(rec.refused ? f32j_again : f32j_link, true);
        word(end);
    }
    for (unsigned k = 0; k < T.n_exits; ++k) {
        const exit_t *const x = &T.exit[k];
        const unsigned rest = x->rest + (x->kind == TO_AGAIN);
        if (!arm_patch_branch(E, x->pos, E->pos, x->cond)) T.failed = true;
        if (rest) arm_dp_imm(E, DP_ADD, 0, A_R8, A_R8, rest);
        call_out(x->kind == TO_R0 ? f32j_goto : x->kind == TO_AGAIN ? f32j_again : f32j_link, x->kind != TO_R0);
        if (x->kind != TO_R0) word(x->ip);
    }
    if (E->pos & 2u) arm_e16(E, 0xBF00);
    const uint32_t len = E->pos, words = (len + HEAD) / 4u;
    if (T.failed || E->full || !wins_room(words)) return false;
    unsigned id = 0;
    while (table.heat[id] != FREE) ++id;
    trace_t *const t = &trace[id];
    t->n_ranges = 0;
    for (unsigned i = 0; i < T.n; ++i) {
        const uint32_t lo = rec.in[i].ip, hi = lo + rec.in[i].len;
        if (t->n_ranges && t->range[t->n_ranges - 1u].hi == lo) t->range[t->n_ranges - 1u].hi = hi;
        else if (t->n_ranges < 12u) { t->range[t->n_ranges].lo = lo; t->range[t->n_ranges++].hi = hi; }
        else return false;
        mark(lo, hi);
    }
    t->base = 0;
    t->ip = rec.head;
    t->len = (uint16_t)len;
    t->n = (uint8_t)T.n;
    t->live = 1;
    t->n_sites = (uint8_t)T.n_sites;
    memcpy(t->site, T.site, T.n_sites * sizeof(site_t));
    const uint32_t at = (uint32_t)(uintptr_t)arena + 4u * start[n_traces] + HEAD;
    put_code(at - 8u, id);
    put_code(at - 4u, rec.head);
    memcpy((void *)(uintptr_t)at, T.code, len);
    for (unsigned k = 0; k < T.n_calls; ++k)
        put_code(at + T.call[k].pos, branch_bits(at + T.call[k].pos, T.call[k].to, T.call[k].link));
    if (loop_at != UINT32_MAX) put_code(at + loop_at, branch_bits(at + loop_at, at, false));
    xlat_sync_code((void *)(uintptr_t)(at - 8u), len + 8u);
    number[n_traces] = (uint16_t)id;
    start[n_traces + 1u] = (uint16_t)(start[n_traces] + words);
    n_traces++;
    const uint32_t heat = rec.jumps * T.n * JIT16_WORTH / 128u;
    table.heat[id] = (uint16_t)(heat < 0x9000u ? heat : 0x9000u);
    enter(0, rec.head, at | 1u);
    jit32_stats.traces++;
    jit32_stats.insns += T.n;
    jit32_stats.bytes += len;
    jit32_stats.live++;
    return true;
}

/* ---- from outside ---- */
static void reset(void)
{
    stale = false;
    forget_all();
    J->code_lo = UINT32_MAX;
    J->code_hi = 0;
    jit32_code_size = 0;
    jit32_window = EXT;
    jit32_window_size = jit32_extended > MARGIN ? jit32_extended - MARGIN : 0;
}
void jit32_start(uint8_t *where, uint32_t size)
{
    J = size >= 2048u ? jit16_memory(JIT32_MEMORY) : NULL;
    if (!J) return;
    memset(J, 0, sizeof(*J));
    arena = where;
    arena_size = size & ~3u;
    n_traces = 0;
    reset();
}
void jit32_flush(void)
{
    if (!J) return;
    if (!jit32_running) { reset(); return; }
    /* No trace is entered from here on, and one that waits ends after it. */
    memset(table.slot, 0xFF, sizeof(table.slot));
    jit32_killed = 1;
    rec.spoiled = stale = true;
}
void jit32_stop(void)
{
    jit32_flush();
    J = NULL;
    jit32_code_size = 0;
}
bool jit32_ready(uint32_t extended)
{
    if (extended != jit32_extended) {
        jit32_extended = extended;
        stale = true;
    }
    if (!J) {
        jit32_window = EXT;
        jit32_window_size = extended - MARGIN;
        return false;
    }
    if (stale) reset();
    return true;
}
void jit32_tick(void) { if (J) tick(); }
void *jit32_slots(void) { return table.slot; }

#if defined(XLAT_HOST_TEST)
#include <stdio.h>
void jit32_dump(const char *name)
{
    FILE *f = fopen(name, "w");
    for (unsigned k = 0; k < n_traces; ++k) {
        const trace_t *const t = &trace[number[k]];
        fprintf(f, "%x %x %08X %u insns heat %u%s\n", (unsigned)(uintptr_t)arena + 4u * start[k] + HEAD, t->len, t->ip, t->n,
                table.heat[number[k]], t->live ? "" : " dead");
    }
    fclose(f);
    char code[256];
    snprintf(code, sizeof(code), "%s.bin", name);
    if (!(f = fopen(code, "wb"))) return;
    fwrite(arena, 1, arena_size, f);
    fclose(f);
}
#endif
#endif
