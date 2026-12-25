/*
 * The C side of fast32 for programs that run with paging, or whose segments
 * have a base (DPMI hosts: CWSDPMI with the programs of DJGPP): fast32p_m33.S,
 * the same interpreter with another way to memory. An offset is not a linear
 * address there: f32p_pages leads from its page to the host's memory, for
 * CS, DS and SS, which must have one base.
 *
 * A word of that table is made when an access came to C (f32p_fill()), and
 * all go when a TLB would lose its entries: CR3 was loaded, paging went on
 * or off, or another base or privilege level is there. A page fault leaves
 * the interpreter by raise_fault(), as those of XRIP do: f32p_fault() puts
 * the state of the instruction's start in place before.
 */
uint32_t fast32p_run(uint32_t limit, CPU *cpu, uint32_t *pages, uint32_t ports);
void fast32p_sync(CPU *cpu);            /* EFLAGS, from its state */
extern uint32_t fast32p_tables[];
extern const uint32_t fast32p_x87[8];
#define F32P_LEFT (fast32p_tables[-4])
#define F32P_LIMIT (fast32p_tables[-5])
#define F32P_CODE (fast32p_tables[-21])         /* the host address of offset 0, for the code, */
#define F32P_CSIZE (fast32p_tables[-22])        /* which is in so many bytes */
#define F32P_CLO (fast32p_tables[-23])          /* from here (host address) */
#define F32P_BATCH (fast32p_tables[-24])        /* instructions left in the batch, and */
#define F32P_AT (fast32p_tables[-25])           /* where this one is, when C is called */
#define F32P_PAGES 2048u
#define F32P_TAIL 1024u         /* a batch of 64 instructions goes on for less than this */
#if defined(NO_PAGING) && defined(__ARM_ARCH_8M_MAIN__)
extern uint32_t __xlat_arena_end__[];
#define f32p_pages (__xlat_arena_end__ - F32P_PAGES)    /* (memmap.ld.in leaves the room) */
#else
static uint32_t f32p_pages[F32P_PAGES];
#endif
static uint32_t f32p_base, f32p_dirty, f32p_seen;       /* the parts of the table with words, of 64 each; paging_changes then */
static bool f32p_user, f32p_running, f32p_was_busy;

/* Its code was put in place (xlat_cache.c) */
void fast32p_start(void)
{
    f32p_dirty = UINT32_MAX;
    f32p_seen = paging_changes - 1u;
}

static inline __attribute__((always_inline)) bool f32p_here(const CPU *c)
{
    return code32 && stack32 && protected_mode &&
           !(v86 | tf | halted | pending_trap | c->i286_irq_shadow) && a20_enabled &&
           segment_base[regcs] == segment_base[regds] && segment_base[regss] == segment_base[regds];
}
static inline __attribute__((always_inline)) bool f32p_ready(const CPU *c)
{
    return f32p_here(c) && !f32p_running && extended_memory == fast_memory + 0x100000u;
}

/* The host's address of a page of linear memory, or NULL: it is no plain
 * memory, or not for this privilege level. Changes nothing. */
static uint8_t *f32p_page(uint32_t linear, bool *writable)
{
    *writable = true;
    if (!(cr0 & CR0_PG)) {
        const uint32_t page = linear & PAGE_MASK, above = page - HMA_START;
        if (page < fast_memory_size) return fast_memory + page;
        return above < extended_memory_size && extended_memory_size - above >= 0x1000u ? extended_memory + above : NULL;
    }
    const uint32_t directory = physical_read32((cr3 & PAGE_MASK) + (linear >> 22) * 4u);
    if (!(directory & 1u)) return NULL;
    const uint32_t table = physical_read32((directory & PAGE_MASK) + (linear >> 12 & 0x3FFu) * 4u);
    const bool user = USER_ACCESS;
    if (!(table & 1u) || (user && !(directory & table & 4u))) return NULL;
    *writable = !user || (directory & table & 2u);
    return direct_frame(table & PAGE_MASK);
}

static void f32p_accessed(uint32_t linear)      /* by code; the page is there */
{
    const uint32_t entry = cr3 & PAGE_MASK, directory = physical_read32(entry + (linear >> 22) * 4u);
    const uint32_t at = (directory & PAGE_MASK) + (linear >> 12 & 0x3FFu) * 4u, table = physical_read32(at);
    if (!(directory & table & 0x20u)) {
        physical_write32(entry + (linear >> 22) * 4u, directory | 0x20u);
        physical_write32(at, table | 0x20u);
    }
}

/* The word for the page of an offset, if it has none yet. The dirty bits are
 * set for good: too many of them only cost a DPMI host that swaps time. */
static __attribute__((noinline)) void f32p_fill(uint32_t offset)
{
    const uint32_t k = offset >> 12;
    if (k - 1u >= F32P_PAGES - 2u || f32p_pages[k] > 1u) return;
    static uint8_t looks;       /* what was not there (yet) may be now, and that needs no flush */
    if (f32p_pages[k] && (++looks & 31u)) return;
    const uint32_t linear = f32p_base + (offset & PAGE_MASK), first = linear & PAGE_MASK;
    const uint32_t last = (linear + 0x1FFFu) & PAGE_MASK;
    bool writable;
    uint8_t *const host = f32p_page(first, &writable);
    bool whole = host && writable && last > first;
    for (uint32_t page = first + 0x1000u; whole && page - 0x1000u != last; page += 0x1000u)
        whole = f32p_page(page, &writable) == host + (page - first) && writable;
    if (whole && (cr0 & CR0_PG))
        for (uint32_t page = first; page - 0x1000u != last; page += 0x1000u) (void)page_walk(page, true);
    f32p_dirty |= 1u << (k >> 6);
    f32p_pages[k] = whole ? (uint32_t)(uintptr_t)host + (linear - first) - (offset & PAGE_MASK) : 1u;
}

/* Pieces of memory that code was in since the table was empty: all their
 * pages follow each other in the host's memory. */
static struct f32p_piece { uint32_t offset, size, host; } f32p_pieces[4];
static uint8_t f32p_newest;

static __attribute__((noinline)) struct f32p_piece *f32p_new_piece(uint32_t offset)
{
    const uint32_t linear = f32p_base + offset, page = linear & PAGE_MASK;
    bool writable;
    uint8_t *const host = f32p_page(page, &writable);
    if (!host) return NULL;
    uint32_t lo = page, hi = page + 0x1000u;            /* linear; 2 MB both ways */
    while (lo && page - lo < 0x200000u && f32p_page(lo - 0x1000u, &writable) == host - (page - lo) - 0x1000u) lo -= 0x1000u;
    while (hi && hi - page < 0x200000u && f32p_page(hi, &writable) == host + (hi - page)) hi += 0x1000u;
    if (cr0 & CR0_PG)
        for (uint32_t at = lo; at != hi; at += 0x1000u) f32p_accessed(at);
    if (lo < f32p_base && linear >= f32p_base) lo = f32p_base;          /* offsets do not wrap */
    struct f32p_piece *const p = &f32p_pieces[f32p_newest++ & 3u];
    *p = (struct f32p_piece){ lo - f32p_base, hi - lo, (uint32_t)(uintptr_t)host - (page - lo) };
    return p;
}
/* The code goes on at an offset that is not in the piece it was in. Its
 * host address, or 0: XRIP runs what is there (or has the fault). */
uint32_t F32_CODE(f32p_code)(uint32_t offset)
{
    struct f32p_piece *p = f32p_pieces;
    while (offset - p->offset >= p->size)
        if (++p == f32p_pieces + 4) {
            p = f32p_new_piece(offset);
            break;
        }
    F32P_CSIZE = 0;
    if (!p || offset - p->offset + F32P_TAIL >= p->size) return 0;
    F32P_CODE = p->host - p->offset;
    F32P_CLO = p->host;
    F32P_CSIZE = p->size - F32P_TAIL;
    return F32P_CODE + offset;
}

static uint32_t f32p_compared[3];       /* REP CMPS or SCAS: the last operands; and their size, or 0 */

/* page_fault(), below one of the calls that follow here */
static void f32p_fault(void)
{
    f32p_inside = false;
    f32p_running = false;
    fast32p_sync(active_cpu);
    if (f32p_compared[2]) compare_sized(f32p_compared[0], f32p_compared[1], (uint8_t)f32p_compared[2]);
    f32p_compared[2] = 0;
    XRIP_IP = firstip = F32P_AT - F32P_CODE;
    first_esp = dwordregs[regsp];
    retired += F32P_LIMIT - F32P_LEFT - F32P_BATCH;     /* with this one, as XRIP counts it */
#if FAST16_JIT
    jit16_busy = f32p_was_busy;
#endif
}

#define F32P_READ(bits, type) \
uint32_t F32_CODE(f32p_read##bits)(uint32_t offset) \
{ \
    f32p_inside = true; \
    const type value = mem_read##bits(f32p_base + offset); \
    f32p_inside = false; \
    f32p_fill(offset); \
    return value; \
} \
void F32_CODE(f32p_write##bits)(uint32_t offset, type value) \
{ \
    f32p_inside = true; \
    mem_write##bits(f32p_base + offset, value); \
    f32p_inside = false; \
    f32p_fill(offset); \
}
F32P_READ(8, uint8_t)
F32P_READ(16, uint16_t)
F32P_READ(32, uint32_t)
#undef F32P_READ

uint32_t F32_CODE(f32p_in)(uint16_t port, uint32_t size, uint32_t ip)
{
    return f32_in(port, size, ip) | (f32p_seen != paging_changes);
}
uint32_t F32_CODE(f32p_out)(uint16_t port, uint32_t size, uint32_t ip)
{
    XRIP_IP = ip;
    port_write_sized(port, accumulator((uint8_t)size), (uint8_t)size);
    return XRIP_IP != ip || f32p_seen != paging_changes || !f32p_here(active_cpu);
}

uint32_t F32_CODE(f32p_fpu)(uint32_t opcode, uint32_t modrm, uint32_t offset)
{
    f32p_inside = true;
    const uint32_t done = f32_fpu(opcode, modrm, f32p_base + offset);
    f32p_inside = false;
    return done;
}

/* The host's address of a byte, or NULL: no plain memory. Can fault. */
static uint8_t *f32p_direct(uint32_t linear, bool write)
{
    if (!(cr0 & CR0_PG)) {
        bool writable;
        uint8_t *const page = f32p_page(linear, &writable);
        return page ? page + (linear & 0xFFFu) : NULL;
    }
    const tlb_entry_t *const entry = TLB_ENTRY(linear);
    const uint32_t tag = (linear & PAGE_MASK) | USER_ACCESS;
    if ((write ? entry->write : entry->read) != tag) {
        (void)translate(linear, write);
        if ((write ? entry->write : entry->read) != tag) return NULL;
    }
    return TLB_HOST(entry, linear);
}

/* As f32_string(). The registers are those of the elements that are done,
 * whenever an access can fault. */
bool F32_CODE(f32p_string)(uint32_t opcode, uint32_t rep, uint32_t wide, uint32_t max)
{
    CPU *const c = active_cpu;
#define active_cpu c
    const uint32_t size = opcode & 1u ? wide : 1u, kind = opcode & 0xFEu;
    if (rep && !dwordregs[regcx]) return true;
    uint32_t left = rep && dwordregs[regcx] < max ? dwordregs[regcx] : rep ? max : 1u;
    const uint32_t ds = DS_BASE, es = ES_BASE;
    const int32_t step = df ? -(int32_t)size : (int32_t)size;
    const bool from = kind == 0xA4 || kind == 0xA6 || kind == 0xAC, to = kind != 0xAC;
    bool stop = false;
    f32p_inside = true;
    while (left && !stop) {
        const uint32_t si = ds + dwordregs[regsi], di = es + dwordregs[regdi];  /* linear */
        uint32_t n = 0;
        if (!df && (kind == 0xA4 || kind == 0xAA)) {    /* to the end of a page */
            n = 0x1000u - (di & 0xFFFu);
            if (from && 0x1000u - (si & 0xFFFu) < n) n = 0x1000u - (si & 0xFFFu);
            n = n / size < left ? n / size : left;
        }
        if (n) {
            const uint32_t bytes = n * size;
            uint8_t *const s = from ? f32p_direct(si, false) : NULL;
            uint8_t *const d = f32p_direct(di, true);
            if (d && !from) {
                uint32_t v = accumulator((uint8_t)size), k = 0;
                if (size == 1u) v *= 0x01010101u;
                else if (size == 2u) v *= 0x00010001u;
                for (; k + 4u <= bytes; k += 4u) __builtin_memcpy(d + k, &v, 4);
                for (; k < bytes; ++k, v >>= 8) d[k] = (uint8_t)v;
            } else if (d && s && !(d > s && d < s + bytes)) {
                uint32_t k = 0;
                if (!(d < s && d + 4 > s))
                    for (; k + 4u <= bytes; k += 4u) {
                        uint32_t v;
                        __builtin_memcpy(&v, s + k, 4);
                        __builtin_memcpy(d + k, &v, 4);
                    }
                for (; k < bytes; ++k) d[k] = s[k];
            } else {
                n = 0;
                if (!d && s && bytes >= 4u) {           /* the device takes the block, or whole elements of it */
                    const uint32_t screen = cr0 & CR0_PG ? translate(di, true) : di;
                    if (screen - 0xA0000u < 0x10000u)
                        n = pc_guest_video_copy((uint32_t)(s - fast_memory), screen, bytes & ~3u) / size;
                }
            }
            if (n) {
                if (from) dwordregs[regsi] += n * size;
                dwordregs[regdi] += n * size;
                left -= n;
                if (rep) dwordregs[regcx] -= n;
                continue;
            }
        }
        switch (kind) {
            case 0xA4: write_sized(di, read_sized(si, (uint8_t)size), (uint8_t)size); break;
            case 0xAA: write_sized(di, accumulator((uint8_t)size), (uint8_t)size); break;
            case 0xAC: set_accumulator(read_sized(si, (uint8_t)size), (uint8_t)size); break;
            default: {
                const uint32_t a = kind == 0xA6 ? read_sized(si, (uint8_t)size) : accumulator((uint8_t)size);
                const uint32_t b = read_sized(di, (uint8_t)size);
                stop = rep && (rep == 1u ? a != b : a == b);
                f32p_compared[0] = a;
                f32p_compared[1] = b;
                f32p_compared[2] = size;
                break;
            }
        }
        if (from) dwordregs[regsi] += (uint32_t)step;
        if (to) dwordregs[regdi] += (uint32_t)step;
        --left;
        if (rep) --dwordregs[regcx];
    }
    f32p_inside = false;
    if (f32p_compared[2]) compare_sized(f32p_compared[0], f32p_compared[1], (uint8_t)size);
    f32p_compared[2] = 0;
    return stop || !rep || !dwordregs[regcx];
#undef active_cpu
}

static uint32_t F32_PAGED(f32p_run)(uint32_t count, CPU *c)
{
    const uint32_t base = segment_base[regds];
    const bool user = USER_ACCESS;
    if (f32p_seen != paging_changes || f32p_base != base || f32p_user != user) {
        f32p_seen = paging_changes;
        f32p_base = base;
        f32p_user = user;
        for (uint32_t k = 0; f32p_dirty; ++k, f32p_dirty >>= 1)
            if (f32p_dirty & 1u)
                for (uint32_t *p = f32p_pages + 64u * k, *const end = p + 64; p != end; p += 4) p[0] = p[1] = p[2] = p[3] = 0;
        f32p_pages[0] = f32p_pages[F32P_PAGES - 1u] = 1u;
        F32P_CSIZE = 0;
        for (unsigned k = 0; k < 4u; ++k) f32p_pieces[k].size = 0;
    }
    f32_x87(fast32p_tables, fast32p_x87);
    fast32p_tables[0x26] = fast32p_tables[ES_BASE == base ? 0x3E : 0x06];       /* ES:, as in f32_run() */
    f32p_running = true;
    const uint32_t ran = fast32p_run(count, c, f32p_pages, cpl <= iopl);
    f32p_running = false;
    retired += ran;
    return ran;
}
