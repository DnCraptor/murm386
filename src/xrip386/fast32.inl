/*
 * fast32: the C side of fast32_m33.S, a threaded interpreter in SRAM for
 * flat 32-bit protected-mode code. What it does not take (segment loads,
 * INT, IRET, x87, far transfers, ...) run_guest() hands to
 * run_instructions(). tools/fast16_test compares the two.
 */

#if defined(NO_PAGING) && defined(__ARM_ARCH_8M_MAIN__)
#define F32_CODE(name) __attribute__((noinline, used, section(".fast32.text." #name))) name
#else
#define F32_CODE(name) __attribute__((noinline, used)) name
#endif

/* As fast16_run(); extended: the size of extended memory, ports: I/O needs
 * no look at the permission map. */
uint32_t fast32_run(uint32_t limit, CPU *cpu, uint32_t extended, uint32_t ports);

/* JITMODE 0 has the PM32 translator instead */
#if XLAT
#define F32_ON (xlat_policy != XLAT_POLICY_ALWAYS)
#else
#define F32_ON 1
#endif

/* Its code is in place: over the SRAM of the translators, from the first
 * time to the end of the program (xlat_cache.c). */
#if defined(NO_PAGING) && defined(__ARM_ARCH_8M_MAIN__)
#define f32_here() (fast32_loaded || fast32_load())
#else
#define f32_here() true
#endif

/* May it run now? 32-bit code and stack, flat, no paging, no single step, no
 * interrupt shadow, all memory direct. */
static inline __attribute__((always_inline)) bool f32_ready(const CPU *c)
{
    return code32 && stack32 && protected_mode &&
           !(v86 | tf | halted | pending_trap | c->i286_irq_shadow) && a20_enabled &&
           !(segment_base[regcs] | segment_base[regss] | segment_base[regds] | segment_base[reges]) &&
           fast_memory_size == F16_LIMIT && extended_memory_size > 0x10000u &&
           extended_memory == fast_memory + 0x100000u && !(cr0 & CR0_PG);
}

/* Memory that is not conventional or extended RAM */
uint32_t F32_CODE(f32_read8)(uint32_t address) { return mem_read8(address); }
uint32_t F32_CODE(f32_read16)(uint32_t address) { return mem_read16(address); }
uint32_t F32_CODE(f32_read32)(uint32_t address) { return mem_read32(address); }
void F32_CODE(f32_write8)(uint32_t address, uint8_t value)
{
    if (address - 0xA0000u < 0x20000u) iomem_write8(g_pc, address, value);
    else mem_write8(address, value);
}
void F32_CODE(f32_write16)(uint32_t address, uint16_t value) { mem_write16(address, value); }
void F32_CODE(f32_write32)(uint32_t address, uint32_t value) { mem_write32(address, value); }

/* Ports, as f16_in() and f16_out(). */
uint32_t F32_CODE(f32_in)(uint16_t port, uint32_t size, uint32_t ip)
{
    XRIP_IP = ip;
    set_accumulator(port_read_sized(port, (uint8_t)size), (uint8_t)size);
    return XRIP_IP != ip || !protected_mode;
}
uint32_t F32_CODE(f32_out)(uint16_t port, uint32_t size, uint32_t ip)
{
    XRIP_IP = ip;
    port_write_sized(port, accumulator((uint8_t)size), (uint8_t)size);
    return XRIP_IP != ip || !f32_ready(active_cpu);
}

/* RCL and RCR by more than one: XRIP's own, on EFLAGS. */
uint32_t F32_CODE(f32_rotate)(uint32_t field, uint32_t count, uint32_t value, uint32_t bits)
{
    reg = (uint8_t)field;
    if (bits == 32u) return shift32(value, (uint8_t)count);
    if (bits == 8u) return op_grp2_8((uint8_t)count, (uint8_t)value);
    oper1 = (uint16_t)value;
    return op_grp2_16((uint8_t)count);
}

/* EDX:EAX by a dword; false: #DE. */
uint32_t F32_CODE(f32_divide)(uint32_t by, uint32_t is_signed)
{
    const uint64_t n = (uint64_t)dwordregs[regdx] << 32 | dwordregs[regax];
    if (!by) return false;
    const bool minus = is_signed && (int64_t)n < 0, other = is_signed && (int32_t)by < 0;
    const uint64_t a = minus ? 0u - n : n;
    const uint32_t d = other ? 0u - by : by;
    uint32_t hi = (uint32_t)(a >> 32), lo = (uint32_t)a;
    if (hi >= d) return false;
    /* Knuth's D with 16-bit digits: hi < d */
    uint32_t q, r;
    if (!hi) {
        q = lo / d;
        r = lo - q * d;
    } else {
        const unsigned s = (unsigned)__builtin_clz(d);
        const uint32_t v = d << s, vh = v >> 16, vl = v & 0xFFFFu;
        const uint32_t u = s ? hi << s | lo >> (32u - s) : hi, w = lo << s;
        uint32_t q1 = u / vh, t = u - q1 * vh;
        while (q1 >> 16 || q1 * vl > (t << 16 | w >> 16)) {
            --q1;
            t += vh;
            if (t >> 16) break;
        }
        const uint32_t m = (u << 16 | w >> 16) - q1 * v;
        uint32_t q0 = m / vh;
        t = m - q0 * vh;
        while (q0 >> 16 || q0 * vl > (t << 16 | (w & 0xFFFFu))) {
            --q0;
            t += vh;
            if (t >> 16) break;
        }
        r = ((m << 16 | (w & 0xFFFFu)) - q0 * v) >> s;
        q = q1 << 16 | q0;
    }
    if (is_signed) {
        if (minus != other ? q > 0x80000000u : q > 0x7FFFFFFFu) return false;
        if (minus != other) q = 0u - q;
        if (minus) r = 0u - r;
    }
    dwordregs[regax] = q;
    dwordregs[regdx] = r;
    return true;
}

/* n bytes at a linear address that are RAM */
static inline __attribute__((always_inline)) uint8_t *f32_direct(uint32_t address, uint32_t n)
{
    if (address - 0x100000u < extended_memory_size)
        return n <= extended_memory_size - (address - 0x100000u) ? fast_memory + address : NULL;
    return address < F16_LIMIT && n <= F16_LIMIT - address ? fast_memory + address : NULL;
}

/* MOVS, STOS, LODS, CMPS, SCAS with ESI, EDI, ECX: up to max elements. True
 * when the instruction is complete. */
bool F32_CODE(f32_string)(uint32_t opcode, uint32_t rep, uint32_t wide, uint32_t max)
{
    CPU *const c = active_cpu;
#define active_cpu c
    const uint32_t size = opcode & 1u ? wide : 1u;
    const uint32_t kind = opcode & 0xFEu;
    const uint32_t count = rep ? dwordregs[regcx] : 1u;
    if (!count)
        return true;
    const int32_t step = df ? -(int32_t)size : (int32_t)size;
    uint32_t si = dwordregs[regsi], di = dwordregs[regdi];
    const uint32_t n = count < max ? count : max;
    const uint32_t bytes = n * size;

    if (!df && (kind == 0xA4 || kind == 0xAA)) {
        uint8_t *const d = f32_direct(di, bytes);
        const uint8_t *s = NULL;
        uint32_t moved = 0;
        if (d && kind == 0xAA) {
            uint32_t v = accumulator((uint8_t)size);
            if (size == 1u) v *= 0x01010101u;
            else if (size == 2u) v *= 0x00010001u;
            uint32_t k = 0;
            for (; k + 4u <= bytes; k += 4u)
                __builtin_memcpy(d + k, &v, 4);
            for (; k < bytes; ++k, v >>= 8)
                d[k] = (uint8_t)v;
            moved = bytes;
        } else if (d && !(di > si && di < si + bytes) && (s = f32_direct(si, bytes))) {
            uint32_t k = 0;
            if (!(di < si && di + 4u > si))
                for (; k + 4u <= bytes; k += 4u) {
                    uint32_t v;
                    __builtin_memcpy(&v, s + k, 4);
                    __builtin_memcpy(d + k, &v, 4);
                }
            for (; k < bytes; ++k)
                d[k] = s[k];
            moved = bytes;
        } else if (!d && kind == 0xA4 && n > 1u && di - 0xA0000u < 0x10000u) {
            moved = pc_guest_video_copy(si, di, bytes);     /* the device takes the block at once */
        }
        if (moved) {
            if (kind == 0xA4) dwordregs[regsi] = si + moved;
            dwordregs[regdi] = di + moved;
            if (!rep) return true;
            dwordregs[regcx] = count - moved / size;
            return moved == count * size;
        }
    }

    bool stop = false;
    uint32_t a = 0, b = 0, done = 0;
    while (done < n && !stop) {
        ++done;
        switch (kind) {
            case 0xA4:
                write_sized(di, read_sized(si, (uint8_t)size), (uint8_t)size);
                si += step;
                di += step;
                break;
            case 0xAA:
                write_sized(di, accumulator((uint8_t)size), (uint8_t)size);
                di += step;
                break;
            case 0xAC:
                set_accumulator(read_sized(si, (uint8_t)size), (uint8_t)size);
                si += step;
                break;
            default:
                if (kind == 0xA6) {
                    a = read_sized(si, (uint8_t)size);
                    si += step;
                } else {
                    a = accumulator((uint8_t)size);
                }
                b = read_sized(di, (uint8_t)size);
                di += step;
                stop = rep && (rep == 1u ? a != b : a == b);
                break;
        }
    }
    if (kind == 0xA6 || kind == 0xAE)
        compare_sized(a, b, (uint8_t)size);
    dwordregs[regsi] = si;
    dwordregs[regdi] = di;
    if (rep)
        dwordregs[regcx] = count - done;
    return stop || count == done;
#undef active_cpu
}
