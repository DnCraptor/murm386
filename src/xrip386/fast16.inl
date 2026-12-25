/*
 * fast16: the C side of fast16_m33.S, a threaded interpreter in SRAM for
 * 16-bit real-mode code. What it does not take (66h, 67h, INT, IRET, x87,
 * SS loads, POPF, ...) run_guest() hands to run_instructions(), one
 * instruction at a time. Its state between two calls is XRIP's own.
 * tools/fast16_test compares the two on random programs.
 */
#if FAST16_JIT
#include "fast16_jit.h"
#endif
_Static_assert(__builtin_offsetof(CPU, flags) == 40 && __builtin_offsetof(CPU, intr) == 48,
               "fast16_m33.S uses these offsets");

#define F16_LIMIT 0xA0000u      /* conventional memory: read and written directly */

#if defined(NO_PAGING) && defined(__ARM_ARCH_8M_MAIN__)
#define F16_CODE(name) __attribute__((noinline, used, section(".time_critical.fast16_" #name))) name
#else
#define F16_CODE(name) __attribute__((noinline, used)) name
#endif

/* Runs up to limit instructions; the count. Leaves with XRIP_IP at the next
 * one: the limit, a cut (f16.cut), an IRQ to deliver, or an instruction for
 * run_instructions(). */
uint32_t fast16_run(uint32_t limit, CPU *cpu);

/* May it run now? Real mode, 16-bit code and stack, no single step, no
 * interrupt shadow, direct conventional memory. */
static inline __attribute__((always_inline)) bool f16_ready(const CPU *c)
{
    return !(protected_mode | code32 | stack32 | c->i286_irq_shadow | halted) &&
           fast_memory_size == F16_LIMIT && !tf;
}

/* Memory outside conventional RAM, the end of it, and blocks with
 * translated code. */
uint32_t F16_CODE(f16_read8)(uint32_t address) { return mem_read8(address); }
uint32_t F16_CODE(f16_read16)(uint32_t address) { return mem_read16(address); }
#if FAST16_JIT
#define F16_WRITTEN() do { if (unlikely(xlat_write_hi) && jit16_busy && jit16_on) jit16_code_written(); } while (0)
#else
#define F16_WRITTEN() ((void)0)
#endif
void F16_CODE(f16_write8)(uint32_t address, uint8_t value) { mem_write8(address, value); F16_WRITTEN(); }
void F16_CODE(f16_write16)(uint32_t address, uint16_t value) { mem_write16(address, value); F16_WRITTEN(); }
#if FAST16_JIT
/* CS:IP on the stack, where a trace cannot do it itself (seldom: in flash). */
uint32_t __attribute__((noinline, used)) f16_popped32(void)
{
    const uint32_t sp = (uint16_t)(XRIP_SP - 4u);
    return mem_read16(SS_BASE + sp) | (uint32_t)mem_read16(SS_BASE + (uint16_t)(sp + 2u)) << 16;
}
void __attribute__((noinline, used)) f16_push32(uint32_t value)
{
    mem_write16(SS_BASE + (uint16_t)(XRIP_SP + 2u), (uint16_t)(value >> 16));
    mem_write16(SS_BASE + XRIP_SP, (uint16_t)value);
    F16_WRITTEN();
}
#endif

/* Ports, with the IP where a device may look for it. A handler may run
 * guest code of its own, or reset the CPU: then it is not at ip any more
 * and fast16_run() leaves (true). */
uint32_t F16_CODE(f16_in)(uint16_t port, uint32_t word, uint32_t ip)
{
    const __typeof__(cpu_state.f16) kept = cpu_state.f16;
    const uint32_t base = CS_BASE;
    XRIP_IP = ip;
    if (word) XRIP_AX = (uint16_t)port_read_sized(port, 2);
    else XRIP_AL = (uint8_t)port_read_sized(port, 1);
    F16_WRITTEN();
    const uint32_t killed = cpu_state.f16.killed;
    cpu_state.f16 = kept;
    cpu_state.f16.killed |= killed;
    return XRIP_IP != ip || CS_BASE != base;
}
uint32_t F16_CODE(f16_out)(uint16_t port, uint32_t word, uint32_t ip)
{
    const __typeof__(cpu_state.f16) kept = cpu_state.f16;
    const uint32_t base = CS_BASE;
    XRIP_IP = ip;
    if (word) port_write_sized(port, XRIP_AX, 2);
    else port_write_sized(port, XRIP_AL, 1);
    F16_WRITTEN();
    const uint32_t killed = cpu_state.f16.killed;
    cpu_state.f16 = kept;
    cpu_state.f16.killed |= killed;
    return XRIP_IP != ip || CS_BASE != base || protected_mode;
}

/* RCL and RCR by more than one: XRIP's own, on EFLAGS. */
uint32_t F16_CODE(f16_group2)(uint32_t field, uint32_t count, uint32_t value, uint32_t wide)
{
    reg = (uint8_t)field;
    if (!wide)
        return op_grp2_8((uint8_t)count, (uint8_t)value);
    oper1 = (uint16_t)value;
    return op_grp2_16((uint8_t)count);
}

/* A CALL to XRIP_IP: is there, or should there be, translated code? */
uint32_t F16_CODE(f16_call_seen)(void)
{
#if XLAT
    xlat_call_seen();
    return xlat_cut;
#else
    return 0;
#endif
}

/* MOVS, STOS, LODS, CMPS, SCAS, with or without REP: up to max elements.
 * True when the instruction is complete (the IP can move on). */
bool F16_CODE(f16_string)(uint8_t opcode, uint8_t rep, uint32_t src_base, uint32_t max)
{
    CPU *const c = active_cpu;
#define active_cpu c
    const uint32_t size = 1u + (opcode & 1u);
    const uint32_t kind = opcode & 0xFEu;
    uint32_t count = rep ? XRIP_CX : 1u;
    if (!count)
        return true;
    const uint32_t es = ES_BASE;
    const int32_t step = df ? -(int32_t)size : (int32_t)size;
    uint32_t si = XRIP_SI, di = XRIP_DI;
    uint32_t n = count < max ? count : max;
    const uint32_t bytes = n * size;

    /* A forward MOVS/STOS between conventional blocks, without code in the
     * destination: whole words. */
    if (!df && (kind == 0xA4 || kind == 0xAA) && n > 1u && di + bytes <= 0x10000u &&
        es + di + bytes <= F16_LIMIT) {
        uint8_t *d = fast_memory + es + di;
        bool direct = true;
#if XLAT
        for (uint32_t b = (es + di) >> (XLAT_CODE_BLOCK_SHIFT + 3u);
             b <= (es + di + bytes - 1u) >> (XLAT_CODE_BLOCK_SHIFT + 3u); ++b)
            if (xlat_code_map[b]) {
                direct = false;
                break;
            }
#endif
        if (direct && kind == 0xAA) {
            uint32_t v = size == 1u ? XRIP_AL * 0x01010101u : XRIP_AX * 0x00010001u;
            uint32_t k = 0;
            for (; k + 4u <= bytes; k += 4u)
                __builtin_memcpy(d + k, &v, 4);
            for (; k < bytes; ++k, v >>= 8)
                d[k] = (uint8_t)v;
        } else if (direct) {
            const uint32_t sa = src_base + si;
            const uint32_t da = es + di;
            if (si + bytes > 0x10000u || sa + bytes > F16_LIMIT ||
                (da > sa && da < sa + bytes)) {
                direct = false;
            } else {
                const uint8_t *s = fast_memory + sa;
                uint32_t k = 0;
                for (; k + 4u <= bytes; k += 4u) {
                    uint32_t v;
                    __builtin_memcpy(&v, s + k, 4);
                    __builtin_memcpy(d + k, &v, 4);
                }
                for (; k < bytes; ++k)
                    d[k] = s[k];
                XRIP_SI = (uint16_t)(si + bytes);
            }
        }
        if (direct) {
            XRIP_DI = (uint16_t)(di + bytes);
            if (rep)
                XRIP_CX = (uint16_t)(count - n);
            return count == n;
        }
    }

    /* MOVS into linear video memory: the device takes the block at once */
    if (kind == 0xA4 && !df && n > 1u && si + bytes <= 0x10000u && di + bytes <= 0x10000u &&
        es + di - 0xA0000u < 0x10000u) {
        const uint32_t moved = pc_guest_video_copy(src_base + si, es + di, bytes);
        if (moved) {
            XRIP_SI = (uint16_t)(si + moved);
            XRIP_DI = (uint16_t)(di + moved);
            if (rep)
                XRIP_CX = (uint16_t)(count - moved / size);
            return moved == count * size;
        }
    }

    bool stop = false;
    uint32_t a = 0, b = 0, done = 0;
    while (done < n && !stop) {
        ++done;
        switch (kind) {
            case 0xA4:
                if (size == 1u) mem_write8(es + di, mem_read8(src_base + si));
                else mem_write16(es + di, mem_read16(src_base + si));
                si = (uint16_t)(si + step);
                di = (uint16_t)(di + step);
                break;
            case 0xAA:
                if (size == 1u) mem_write8(es + di, XRIP_AL);
                else mem_write16(es + di, XRIP_AX);
                di = (uint16_t)(di + step);
                break;
            case 0xAC:
                if (size == 1u) XRIP_AL = mem_read8(src_base + si);
                else XRIP_AX = mem_read16(src_base + si);
                si = (uint16_t)(si + step);
                break;
            default:
                if (kind == 0xA6) {
                    a = size == 1u ? mem_read8(src_base + si) : mem_read16(src_base + si);
                    si = (uint16_t)(si + step);
                } else {
                    a = size == 1u ? XRIP_AL : XRIP_AX;
                }
                b = size == 1u ? mem_read8(es + di) : mem_read16(es + di);
                di = (uint16_t)(di + step);
                stop = rep && (rep == 1u ? a != b : a == b);
                break;
        }
    }
    if (kind == 0xA6 || kind == 0xAE)
        sub_flags((uint8_t)(size * 8u), a, b);
    XRIP_SI = (uint16_t)si;
    XRIP_DI = (uint16_t)di;
    if (rep)
        XRIP_CX = (uint16_t)(count - done);
    F16_WRITTEN();
    return stop || count == done;
#undef active_cpu
}


#ifdef FAST16_COUNT
unsigned long fast16_retired;
#endif

#if FAST16_STATS
/* Who ran the guest since the last reset, by timer_hw (1 us: single runs
 * are shorter, the sums are right on average), and what fast16 left to
 * XRIP, by opcode. Read by INT 2Fh AX=E30Bh (tools/jitmode). */
fast16_stats_t fast16_stats;
static uint16_t f16_left[256];      /* halved together when one is full */

static __attribute__((noinline)) void f16_note_left(uint32_t linear)
{
    uint8_t opcode = mem_read8(linear);
    for (unsigned k = 0; k < 3u && (opcode & 0xE7u) == 0x26u; ++k)
        opcode = mem_read8(++linear);
    if (++f16_left[opcode] == UINT16_MAX) {
        for (unsigned k = 0; k < 256u; ++k)
            f16_left[k] >>= 1;
        fast16_stats.left_shift++;
    }
}

uint32_t fast16_stats_top(unsigned rank, unsigned *opcode)
{
    unsigned best = 0;
    uint32_t below = UINT32_MAX;        /* count << 8 | opcode, descending */
    uint32_t found = 0;
    for (unsigned r = 0; r <= rank; ++r) {
        found = 0;
        for (unsigned k = 0; k < 256u; ++k) {
            const uint32_t v = (uint32_t)f16_left[k] << 8 | k;
            if (f16_left[k] && v < below && v > found)
                found = v;
        }
        if (!found)
            return 0;
        below = found;
        best = found & 255u;
    }
    *opcode = best;
    return (found >> 8) << fast16_stats.left_shift;
}

static uint64_t f16_noted_us(void)
{
    return fast16_stats.fast_us + fast16_stats.fast32_us + fast16_stats.xrip_us + fast16_stats.jit_us + fast16_stats.record_us;
}

static uint64_t f16_noted_insns(void)
{
    return fast16_stats.fast_insns + fast16_stats.fast32_insns + fast16_stats.xrip_insns + fast16_stats.jit_insns;
}

void fast16_stats_reset(void)
{
    memset(&fast16_stats, 0, sizeof(fast16_stats));
#if FAST16_JIT
    const uint32_t live = jit16_stats.live;
    memset(&jit16_stats, 0, sizeof(jit16_stats));
    jit16_stats.live = live;
#endif
    memset(f16_left, 0, sizeof(f16_left));
    fast16_stats.start_us = timer_hw->timerawl;
    fast16_stats.compile0_us = xlat_stats.translate_us;
}
#define F16_STAT(...) __VA_ARGS__
#else
#define F16_STAT(...)
#endif
#if FAST16_JIT
#define F16_JIT(...) __VA_ARGS__
#else
#define F16_JIT(...)
#endif

#if FAST16_JIT
static bool xlat_busy;          /* murm_adapter.inl: the RM16 JIT runs (JITMODE 0) */

/* Records the path from here, running it, and translates it. */
static __attribute__((noinline)) uint32_t jit16_record(CPU *c, uint32_t count)
{
    uint32_t done = 0;
    if (xlat_stack_free() < XLAT_STACK_NEEDED + 512u || !jit16_record_begin(CS_BASE, XRIP_IP))
        return 0;
    cpu_state.f16.armed = 0;
    bool stuck = false;
    while (done < count && !(c->intr && ifl) && !c->native_done && f16_ready(c)) {
        const unsigned how = jit16_record_insn(CS_BASE, XRIP_IP);
        if (!how)
            break;
        const unsigned long before = retired;
        if (how == 1u) retired += fast16_run(1, c);
        else run_instructions(1);
        if (retired == before) {
            stuck = !(c->intr && ifl);
            break;
        }
        ++done;
        if (!jit16_record_next(CS_BASE, XRIP_IP))
            break;
    }
    jit16_record_end(stuck);
    return done;
}

#endif

#if FAST32
#include "fast32.inl"
#else
#define F32_ON 0
#endif
#if FAST32

/* Protected mode: fast32 where it can. XRIP looks for the way back to it
 * every 64 instructions. False: the burst ends here. */
static __time_critical_func() bool run_protected(CPU *c, uint32_t *left, uint32_t *dense)
{
    uint32_t count = *left, n = count < 64u ? count : 64u;
    if (f32_ready(c) && f32_here()) {
        F16_STAT(const uint32_t t0 = timer_hw->timerawl;)
        const uint32_t ran = fast32_run(count, c, extended_memory_size, cpl <= iopl);
        retired += ran;
        F16_STAT(fast16_stats.fast32_us += timer_hw->timerawl - t0;
                 fast16_stats.fast32_insns += ran;)
#ifdef FAST16_COUNT
        fast16_retired += ran;
#endif
        count = ran < count ? count - ran : 0;
        if (!count) {
            *left = 0;
            return false;
        }
        *dense = ran > 4u ? 1u : *dense < 32u ? *dense * 2u : 32u;
        n = *dense < count ? *dense : count;
        F16_STAT(if (!(c->intr && ifl) && f32_ready(c)) f16_note_left(XRIP_IP);)
    } else if (c->i286_irq_shadow) {
        n = 1;
    }
    const unsigned long before = retired;
    F16_STAT(const uint32_t t1 = timer_hw->timerawl;
             const uint64_t us0 = f16_noted_us();
             const uint64_t insns0 = f16_noted_insns();)
#ifdef F32_LEFT                 /* tools/fast16_test */
    F32_LEFT(c, &n);
#endif
    run_instructions(n);
    const uint32_t done = (uint32_t)(retired - before);
    F16_STAT(const uint32_t all_us = timer_hw->timerawl - t1;
             const uint64_t inner_us = f16_noted_us() - us0;
             fast16_stats.xrip_us += all_us > inner_us ? all_us - inner_us : 0;
             fast16_stats.xrip_insns += done - (uint32_t)(f16_noted_insns() - insns0);)
    *left = done < count ? count - done : 0;
    return !(c->native_done || halted || XLAT_CUT_PENDING() || !done);
}
#endif

/* Up to count instructions of the guest: fast16 where it can, XRIP for the
 * rest. While what fast16 cannot run comes dense, XRIP takes more at a
 * time. */
static __time_critical_func() void run_guest(uint32_t count)
{
    CPU *const c = active_cpu;
#if !XLAT
#ifdef F16_TEST_MARKS       /* tools/fast16_test: every write by a call, as in marked blocks */
    static const uint8_t no_code[F16_LIMIT >> 9] = { [0 ... (F16_LIMIT >> 9) - 1] = 0xFF };
#else
    static const uint8_t no_code[F16_LIMIT >> 9];
#endif
#endif
    uint32_t dense = 1;
#if FAST16_JIT
    const bool may = !jit16_busy && !xlat_busy;
    if (may && xlat_policy == XLAT_POLICY_FASTER && !jit16_lent && jit16_ready()) jit16_tick();
#endif
    /* Latched by a native caller that waits (request_terminate()): not one
     * instruction, as in run_instructions(). */
    if (c->native_done || XLAT_CUT_PENDING())
        return;
    while (count) {
#if FAST32
        if (protected_mode && F32_ON) {
            if (!run_protected(c, &count, &dense)) return;
            continue;
        }
#endif
        if (!f16_ready(c)) {
            if (!c->i286_irq_shadow || protected_mode || count == 1u) {
                run_instructions(count);
                return;
            }
            const unsigned long r0 = retired;   /* the one after MOV SS or STI */
            run_instructions(1);
            if (c->native_done || halted || XLAT_CUT_PENDING() || retired == r0)
                return;
            --count;
            continue;
        }
        cpu_state.f16.sreg = segregs;
#if XLAT
        cpu_state.f16.code_map = xlat_code_map;
        cpu_state.f16.entry_map = xlat_entry_map;
        cpu_state.f16.armed = xlat_armed ? 3u : 0u;     /* CALL targets are counted */
#if FAST16_JIT
        cpu_state.f16.table = NULL;
        cpu_state.f16.killed = 0;
        /* (looked at each time: XRIP can change all of it) */
        const bool traces = may && jit16_on && !jit16_lent && xlat_policy == XLAT_POLICY_FASTER;
        if (traces) {
            if (jit16_stale) jit16_reset();
            if (xlat_write_hi) jit16_code_written();
            cpu_state.f16.killed = 0;
            cpu_state.f16.armed = 1;
            cpu_state.f16.table = jit16_table();
            cpu_state.f16.code_map_host = (uint32_t)(uintptr_t)xlat_code_map - (0x11000000u >> 9);
            jit16_busy = true;
        }
#endif
#else
        cpu_state.f16.code_map = no_code;
        cpu_state.f16.armed = 0;
#endif
        F16_STAT(const uint32_t t0 = timer_hw->timerawl;)
        const uint32_t ran = fast16_run(count, c);
        F16_JIT(if (traces) jit16_busy = false;)
        retired += ran;
        F16_STAT(const uint32_t t1 = timer_hw->timerawl;
                 fast16_stats.fast_us += t1 - t0;
                 fast16_stats.fast_insns += ran;)
#ifdef FAST16_COUNT
        fast16_retired += ran;
#endif
        count = ran < count ? count - ran : 0;      /* (a trace is not cut short) */
#if FAST16_JIT
        if (traces && cpu_state.f16.cut) {
            if (count && !(c->intr && ifl)) {
                jit16_busy = true;
                count -= jit16_record(c, count);
                jit16_busy = false;
                F16_STAT(fast16_stats.record_us += timer_hw->timerawl - t1;)
            }
            if (c->native_done || halted || !count)
                return;
            continue;
        }
#endif
#if XLAT
        if (cpu_state.f16.cut) {
            xlat_cut = true;
            return;
        }
#endif
        if (!count)
            return;
        dense = ran > 4u ? 1u : dense < 32u ? dense * 2u : 32u;
        const uint32_t n = dense < count ? dense : count;
        const unsigned long before = retired;
        F16_STAT(if (c->intr && ifl) fast16_stats.irqs++;
                 else f16_note_left(CS_BASE + XRIP_IP);
                 const uint64_t us0 = f16_noted_us();
                 const uint64_t insns0 = f16_noted_insns();)
        run_instructions(n);
        const uint32_t done = (uint32_t)(retired - before);
        F16_STAT(const uint32_t all_us = timer_hw->timerawl - t1;
                 const uint64_t inner_us = f16_noted_us() - us0;    /* a guest program within a native call */
                 fast16_stats.xrip_us += all_us > inner_us ? all_us - inner_us : 0;
                 fast16_stats.xrip_insns += done - (uint32_t)(f16_noted_insns() - insns0);)
        if (c->native_done || halted || XLAT_CUT_PENDING() || !done)
            return;
        count = done < count ? count - done : 0;
    }
}
