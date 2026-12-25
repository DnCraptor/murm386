/*
 * A real-mode DOS program on XRIP's CPU core with fast16, on the host: just
 * enough DOS, BIOS, PIT, PIC and VGA memory for Doom8088 and small
 * benchmarks. Time is guest instructions (MIPS), so a run is repeatable.
 *
 *   dos_run [-x] [-m MIPS] [-n MINSNS] [-d DIR] PROGRAM.EXE [arguments]
 *     -x        the full interpreter only (run_instructions)
 *     -m 10     guest instructions per microsecond of guest time
 *     -n N      stop after N million instructions, print the state
 *     -s FILE   the 320x200 screen before the program leaves mode 13h, as PPM
 *     -e N      with -s: also every N million instructions, FILE.NNNNN
 *     -t        trace DOS calls
 *     -G A,M,N  the guest time in which the 16-bit word at A (hexadecimal)
 *               goes from M to N, then stop
 *     -H FILE   with -x: executions of every linear address (uint32_t each),
 *               then the first megabyte of memory at the end
 *     -E -M     no EMS, no XMS (default: a 64 KB EMS frame at E000, XMS)
 *     -K N      the end of conventional memory, KB (640)
 *     -b N      instructions between device services (4096, as pc_step());
 *               0: random, 1 to 4096
 *     -a        time is the host's clock, IRQ 0 comes at any instruction
 *     -c        time is the clock model's (tools/cycle_model)
 *   With the translator (run_dos.sh --jit), always -a or -c, and
 *     -p N      xlat_policy: 0 always, 1 never, 2 where it is faster
 *     -P N      policy 0 before the program's first N million instructions
 */
#include <sys/mman.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <strings.h>
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include "../../src/xrip386/cpu.c"

#define RAM_SIZE 0x200000u
unsigned long phys_mem_size = RAM_SIZE;
static uint64_t pc_block[0x20000 / 8];
void *g_pc = pc_block;
void panic(const char *format, ...) { fprintf(stderr, "panic: %s\n", format); exit(2); }
void *nf_memset(void *p, int v, size_t n) { return memset(p, v, n); }
uint32_t pc_guest_video_copy(uint32_t s, uint32_t d, uint32_t n);
bool rp2350_bios_handler(CPU *cpu, uint8_t id) { (void)cpu; (void)id; return false; }
#if XLAT
timer_hw_t stub_timer;
int config_mips_limit_milli;
bool bios_xlat_can_dispatch(CPU *c, uint8_t id) { (void)c; (void)id; return false; }
bool pc_xlat_safe_out(void *o, uint16_t port, bool word) { (void)o; (void)port; (void)word; return false; }
void *xlat_test_calloc(size_t size)
{
    /* first the arena (PSRAM), then L1 (SRAM): known addresses for the clock model */
    static uintptr_t at = 0x12000000u;
    void *p = mmap((void *)at, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    at += 0x1000000u;
    return p == MAP_FAILED ? NULL : p;
}
void *xlat_test_near(size_t size)
{
    void *p = mmap((void *)0x00900000, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
#define HOST_WRITE(at, n) xlat_note_host_write(at, n)
#else
#define HOST_WRITE(at, n) ((void)0)
FPU *fpu_new(void) { return NULL; }
void fpu_delete(FPU *f) { (void)f; }
bool fpu_exec1(FPU *f, void *c, int o, int g, unsigned i) { (void)f; (void)c; (void)o; (void)g; (void)i; return true; }
bool fpu_exec2(FPU *f, void *c, bool z, int o, int g, int s, uint32_t a) { (void)f; (void)c; (void)z; (void)o; (void)g; (void)s; (void)a; return true; }
#endif

static uint8_t *ram, vga[0x20000], dac[768];
static unsigned dac_at;
static CPU *cpu;
static bool only_xrip, tracing, no_ems, no_xms;
static double mips = 10;

uint8_t iomem_read8(void *o, uint32_t a) { (void)o; return a - 0xA0000u < sizeof(vga) ? vga[a - 0xA0000u] : 0xFF; }
void iomem_write8(void *o, uint32_t a, uint8_t v) { (void)o; if (a - 0xA0000u < sizeof(vga)) vga[a - 0xA0000u] = v; }
uint32_t pc_guest_video_copy(uint32_t s, uint32_t d, uint32_t n)
{
    if (s + n > 0xA0000u || d < 0xA0000u || d + n > 0xB0000u) return 0;
    memcpy(vga + d - 0xA0000u, ram + s, n);
    return n;
}
uint16_t iomem_read16(void *o, uint32_t a) { return iomem_read8(o, a) | iomem_read8(o, a + 1) << 8; }
void iomem_write16(void *o, uint32_t a, uint16_t v) { iomem_write8(o, a, (uint8_t)v); iomem_write8(o, a + 1, v >> 8); }
uint32_t iomem_read32(void *o, uint32_t a) { return iomem_read16(o, a) | (uint32_t)iomem_read16(o, a + 2) << 16; }
void iomem_write32(void *o, uint32_t a, uint32_t v) { iomem_write16(o, a, (uint16_t)v); iomem_write16(o, a + 2, v >> 16); }

/* ---- PIT channel 0, PIC with IRQ 0, DAC ---- */
static bool async_clock, model_clock;
static volatile uint64_t clock_us;
static double model_skipped;
static double guest_us(void)
{
#if XLAT
    if (model_clock) return stub_timer.timerawl + model_skipped;
#endif
    return async_clock ? (double)clock_us : retired / mips;
}
static sigset_t alarm_set;
static void quiet(bool on) { if (async_clock) sigprocmask(on ? SIG_BLOCK : SIG_UNBLOCK, &alarm_set, NULL); }
static uint32_t pit_count = 65536, pit_latch;
static unsigned pit_write;
static double pit_next = 54925;
static uint8_t pic_irr, pic_isr, pic_imr, port61;
static unsigned long irq_raised, irq_lost, irq_taken;
static void pic_update(void) { cpu->intr = (pic_irr & ~pic_imr & 1) && !(pic_isr & 1); }
static int read_irq(void *o)
{
    (void)o;
    int vector = 15;
    quiet(true);
    if (pic_irr & ~pic_imr & 1) { pic_irr &= ~1; pic_isr |= 1; irq_taken++; vector = 8; }
    quiet(false);
    return vector;
}
static void tick(void)
{
    while (guest_us() >= pit_next) {
        pit_next += pit_count / 1.193182;
        irq_raised++;
        if (pic_irr & 1) irq_lost++;
        pic_irr |= 1;
        pic_update();
    }
}
static void on_alarm(int s)
{
    static uint64_t start;
    struct timespec t;
    (void)s;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const uint64_t now = t.tv_sec * 1000000ull + t.tv_nsec / 1000;
    if (!start) start = now;
    clock_us = now - start;
#if XLAT
    stub_timer.timerawl = (uint32_t)clock_us;
#endif
    tick();
}
static u8 in8(void *o, int p)
{
    (void)o;
    switch (p) {
        case 0x20: return pic_isr;
        case 0x21: return pic_imr;
        case 0x40: return (u8)((pit_count - (uint32_t)((pit_next - guest_us()) * 1.193182)) >> (pit_latch++ & 1 ? 8 : 0));
        case 0x61: return port61 ^= 0x10;
        case 0x3DA: return ((unsigned long)guest_us() % 14286) < 1200 ? 0x09 : 0x00;
        case 0x3C9: { const u8 v = dac[dac_at % 768]; dac_at++; return v; }
        default: return p >= 0x60 && p <= 0x64 ? 0 : 0xFF;
    }
}
static void out8(void *o, int p, u8 v)
{
    (void)o;
    quiet(true);
    switch (p) {
        case 0x20: if (v == 0x20 || v == 0x60) { pic_isr &= ~1; pic_update(); } break;
        case 0x21: pic_imr = v; pic_update(); break;
        case 0x43: if (!(v & 0xC0)) pit_write = 0; break;
        case 0x40:
            if (!(pit_write++ & 1)) pit_latch = v;
            else {
                pit_count = pit_latch | v << 8;
                if (!pit_count) pit_count = 65536;
                pit_latch = 0;
                pit_next = guest_us() + pit_count / 1.193182;
            }
            break;
        case 0x61: port61 = v; break;
        case 0x3C8: dac_at = v * 3u; break;
        case 0x3C9: dac[dac_at++ % 768] = v; break;
    }
    quiet(false);
}
static u16 in16(void *o, int p) { return in8(o, p) | in8(o, p + 1) << 8; }
static void out16(void *o, int p, u16 v) { out8(o, p, (u8)v); out8(o, p + 1, v >> 8); }
static u32 in32(void *o, int p) { return in16(o, p) | (u32)in16(o, p + 2) << 16; }
static void out32(void *o, int p, u32 v) { out16(o, p, (u16)v); out16(o, p + 2, v >> 16); }

/* ---- DOS ---- */
#define AX cpu->gprx[0].r16
#define CX cpu->gprx[1].r16
#define DX cpu->gprx[2].r16
#define BX cpu->gprx[3].r16
#define SI cpu->gprx[6].r16
#define DI cpu->gprx[7].r16
#define AL cpu->gprx[0].r8[0]
#define AH cpu->gprx[0].r8[1]
static bool finished;
static int exit_code;
static const char *directory = ".";
static int files[20];
#define PSP 0x1000u
static uint32_t top_paragraph = 0x9FFFu;
static struct { uint16_t at, size; } blocks[64];    /* owned, sorted */
static unsigned n_blocks;

static void carry(bool set) { flags_now()->bits.CF = set; }
static void fail(uint16_t code) { AX = code; carry(true); }
static uint16_t allocate(uint32_t size, uint16_t *largest)
{
    uint32_t from = PSP;
    *largest = 0;
    for (unsigned k = 0; k <= n_blocks; ++k) {
        const uint32_t to = k < n_blocks ? blocks[k].at - 1u : top_paragraph;
        const uint32_t room = to > from ? to - from : 0;
        if (size <= room && size) {
            memmove(&blocks[k + 1], &blocks[k], (n_blocks - k) * sizeof(blocks[0]));
            blocks[k].at = (uint16_t)from; blocks[k].size = (uint16_t)size; n_blocks++;
            return (uint16_t)from;
        }
        if (room > *largest) *largest = (uint16_t)room;
        if (k < n_blocks) from = blocks[k].at + blocks[k].size + 1u;
    }
    return 0;
}
static int host_open(const char *name, int access)
{
    char path[512];
    const char *base = name;
    for (const char *p = name; *p; ++p) if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    DIR *d = opendir(directory);
    struct dirent *e;
    int fd = -1;
    while (d && (e = readdir(d)))
        if (!strcasecmp(e->d_name, base)) {
            snprintf(path, sizeof(path), "%s/%s", directory, e->d_name);
            fd = open(path, access);
            break;
        }
    if (d) closedir(d);
    return fd;
}

static bool int21(CPU *c, void *o)
{
    (void)c; (void)o;
    const uint32_t dsdx = DS_BASE + DX;
    if (tracing && AH != 0x2C) fprintf(stderr, "[%lu] INT21 AX=%04X BX=%04X CX=%04X DX=%04X\n", retired, AX, BX, CX, DX);
    carry(false);
    switch (AH) {
        case 0x02: putchar(DX & 0xFF); break;
        case 0x09: for (uint32_t a = dsdx; ram[a] != '$'; ++a) putchar(ram[a]); break;
        case 0x0E: AL = 26; break;
        case 0x19: AL = 2; break;
        case 0x1A: break;
        case 0x25: memcpy(ram + 4u * AL, &DX, 2); memcpy(ram + 4u * AL + 2, &segregs[regds], 2); break;
        case 0x35:
            memcpy(&BX, ram + 4u * AL, 2);
            { uint16_t s; memcpy(&s, ram + 4u * AL + 2, 2); load_segment(reges, s); }
            break;
        case 0x2A: CX = 2026; DX = 12 << 8 | 24; AL = 4; break;
        case 0x2C: { const unsigned long cs = (unsigned long)(guest_us() / 10000);
            CX = (uint16_t)((cs / 360000 % 24) << 8 | cs / 6000 % 60); DX = (uint16_t)((cs / 100 % 60) << 8 | cs % 100); break; }
        case 0x30: AX = 0x0005; BX = CX = 0; break;
        case 0x33: DX = 0; break;
        case 0x3D: {
            const int fd = host_open((const char *)ram + dsdx, AL & 3 ? O_RDWR : O_RDONLY);
            int h = 5;
            while (h < 20 && files[h]) ++h;
            if (fd < 0 || h == 20) { fail(2); break; }
            files[h] = fd; AX = (uint16_t)h;
            break;
        }
        case 0x3E: if (BX >= 5 && BX < 20 && files[BX]) { close(files[BX]); files[BX] = 0; } else if (BX > 4) fail(6); break;
        case 0x3F: {
            if (BX >= 20 || !files[BX]) { if (BX < 5) AX = 0; else fail(6); break; }
            const ssize_t n = read(files[BX], ram + dsdx, CX);
            if (n > 0) HOST_WRITE(dsdx, (uint32_t)n);
            AX = (uint16_t)n;
            break;
        }
        case 0x40:
            if (BX == 1 || BX == 2) { fwrite(ram + dsdx, 1, CX, stdout); fflush(stdout); AX = CX; }
            else fail(6);
            break;
        case 0x42: {
            if (BX >= 20 || !files[BX]) { fail(6); break; }
            const off_t r = lseek(files[BX], (int32_t)((uint32_t)CX << 16 | DX), AL == 0 ? SEEK_SET : AL == 1 ? SEEK_CUR : SEEK_END);
            AX = (uint16_t)r; DX = (uint16_t)(r >> 16);
            break;
        }
        case 0x44: if (AL == 0) { if (BX < 5) DX = 0x80D3; else if (BX < 20 && files[BX]) DX = 2; else fail(6); } else fail(1); break;
        case 0x48: { uint16_t largest; const uint16_t at = allocate(BX, &largest);
            if (at) AX = at; else { fail(8); BX = largest; } break; }
        case 0x49:
            for (unsigned k = 0; k < n_blocks; ++k)
                if (blocks[k].at == segregs[reges]) {
                    memmove(&blocks[k], &blocks[k + 1], (n_blocks - k - 1) * sizeof(blocks[0]));
                    n_blocks--;
                    return true;
                }
            fail(9);
            break;
        case 0x4A:
            for (unsigned k = 0; k < n_blocks; ++k)
                if (blocks[k].at == segregs[reges]) {
                    const uint32_t end = k + 1 < n_blocks ? blocks[k + 1].at - 1u : top_paragraph;
                    if (blocks[k].at + (uint32_t)BX > end) { BX = (uint16_t)(end - blocks[k].at); fail(8); }
                    else blocks[k].size = BX;
                    return true;
                }
            fail(9);
            break;
        case 0x4C: case 0x00: exit_code = AL; finished = true; cpu->native_done = true; break;
        case 0x4E: case 0x4F: fail(18); break;
        case 0x58: AX = 0; break;
        case 0x62: BX = PSP; break;
        default: fprintf(stderr, "INT 21h AX=%04X\n", AX); fail(1); break;
    }
    return true;
}
static const char *shot;
static bool shot_taken;
static void screen(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 320 200 255\n");
    for (int k = 0; k < 64000; ++k) for (int j = 0; j < 3; ++j) fputc(dac[vga[k] * 3 + j] * 4, f);
    fclose(f);
}

static bool int10(CPU *c, void *o)
{
    (void)c; (void)o;
    if (tracing) fprintf(stderr, "[%lu] INT10 AX=%04X\n", retired, AX);
    if (AH == 0) {
        if (shot && ram[0x449] == 0x13) { screen(shot); shot_taken = true; }
        ram[0x449] = AL & 0x7F; memset(vga, 0, 65536);
    }
    else if (AH == 0x0F) { AX = 80 << 8 | ram[0x449]; BX &= 0xFF; }
    else if (AX == 0x1A00) { AL = 0x1A; BX = 8; }
    else if (AH == 0x0E) putchar(AL);
    return true;
}
/* XMS: one block, moves by the driver entry (INT F1h; RETF at F000:1100) */
static uint8_t *xms_memory;
static uint32_t xms_size;
static uint8_t *xms_place(uint16_t handle, uint32_t offset, uint32_t length)
{
    if (handle) return handle == 1 && offset + length <= xms_size ? xms_memory + offset : NULL;
    const uint32_t a = (offset >> 16) * 16u + (offset & 0xFFFFu);
    return a + length <= RAM_SIZE ? ram + a : NULL;
}
static bool int_xms(CPU *c, void *o)
{
    (void)c; (void)o;
    if (tracing) fprintf(stderr, "[%lu] XMS AX=%04X DX=%04X\n", retired, AX, DX);
    switch (AH) {
        case 0x00: AX = 0x0300; BX = 0x0300; DX = 1; break;
        case 0x08: AX = DX = xms_memory ? 0 : 4096; BX &= 0xFF00; break;
        case 0x09:
            if (xms_memory) { AX = 0; BX = 0xA0; break; }
            xms_size = DX * 1024u; xms_memory = calloc(1, xms_size + 1u); AX = 1; DX = 1;
            break;
        case 0x0A: free(xms_memory); xms_memory = NULL; AX = 1; break;
        case 0x0B: {
            struct __attribute__((packed)) { uint32_t length; uint16_t from; uint32_t from_at; uint16_t to; uint32_t to_at; } m;
            memcpy(&m, ram + DS_BASE + SI, sizeof(m));
            uint8_t *const f = xms_place(m.from, m.from_at, m.length), *const t = xms_place(m.to, m.to_at, m.length);
            if (f && t) { memmove(t, f, m.length); if (!m.to) HOST_WRITE((uint32_t)(t - ram), m.length); AX = 1; } else { AX = 0; BX = 0xA7; }
            break;
        }
        default: fprintf(stderr, "XMS AX=%04X\n", AX); AX = 0; BX = 0x80; break;
    }
    return true;
}
static bool int_ems(CPU *c, void *o)
{
    (void)c; (void)o;
    if (tracing) fprintf(stderr, "[%lu] EMS AX=%04X BX=%04X\n", retired, AX, BX);
    switch (AH) {
        case 0x41: BX = 0xE000; break;
        case 0x42: BX = 4; DX = 4; break;
        case 0x43: DX = 1; break;
        case 0x44: if ((AX & 0xFF) != BX) fprintf(stderr, "EMS: page %u at %u\n", BX, AX & 0xFF); break;
        case 0x46: AL = 0x40; break;
    }
    AH = 0;
    return true;
}
static bool int_none(CPU *c, void *o)
{
    const unsigned v = (unsigned)(uintptr_t)o;
    (void)c;
    if (tracing) fprintf(stderr, "[%lu] INT%02X AX=%04X\n", retired, v, AX);
    if (v == 0x12) AX = 640;
    else if (v == 0x11) AX = 0x0021;
    else if (v == 0x2F) {
        if (AX == 0x4300 && !no_xms) AL = 0x80;
        else if (AX == 0x4310 && !no_xms) { load_segment(reges, 0xF000); BX = 0x1100; }
        else AL = 0;
    }
    else if (v == 0x16) { if ((AH & 0x0F) == 1) flags_now()->bits.ZF = 1; else AX = 0; }
    else if (v == 0x1A) { CX = ram[0x46E] | ram[0x46F] << 8; DX = ram[0x46C] | ram[0x46D] << 8; AL = 0; }
    else if (v == 0x15) { carry(true); AH = 0x86; }
    return true;
}

static void state(void)
{
    static const char *const names[] = { "AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI" };
    for (int k = 0; k < 8; ++k) fprintf(stderr, "%s=%04X ", names[k], cpu->gprx[k].r16);
    fprintf(stderr, "\nCS:IP=%04X:%04X SS=%04X DS=%04X ES=%04X fl=%05X intr=%d irr=%02X isr=%02X imr=%02X halted=%d\n",
            segregs[regcs], XRIP_IP, segregs[regss], segregs[regds], segregs[reges], flags_now()->value,
            cpu->intr, pic_irr, pic_isr, pic_imr, halted);
    fprintf(stderr, "code:");
    for (int k = -16; k < 24; ++k) fprintf(stderr, "%s%02X", k == 0 ? " |" : " ", ram[CS_BASE + XRIP_IP + k]);
    fprintf(stderr, "\nmode %02X, BIOS ticks %u, IRQ0 raised %lu lost %lu taken %lu\n", ram[0x449],
            ram[0x46C] | ram[0x46D] << 8, irq_raised, irq_lost, irq_taken);
}

#if XLAT
static void report(void)
{
    const xlat_stats_t *x = &xlat_stats;
    fprintf(stderr, "translator: %.1f M insns, entries %.2f M + links %.2f M, cuts %.2f M (entered %.2f M), interp %.2f M (side %.2f M)\n"
                    "  %u translations, %.1f ms; %u evictions, %u cold, %u rejects\n",
            x->guest_insns / 1e6, (x->entries - x->links) / 1e6, x->links / 1e6, x->cuts / 1e6, x->cut_entries / 1e6,
            x->interp / 1e6, x->side_interp / 1e6, x->translations, x->translate_us / 1e3, x->evictions, x->cold, x->rejects);
#if FAST16_JIT
    const jit16_stats_t *j = &jit16_stats;
    fprintf(stderr, "traces: %u tried, %u translated, %u insns, %u bytes; %u live; %u too cold, %u evicted, %u flushes, %u killed, %u links\n",
            j->attempts, j->traces, j->insns, j->bytes, j->live, j->cold, j->evicted, j->flushes, j->killed, j->links);
    if (getenv("TRACES")) jit16_dump(getenv("TRACES"));
#endif
}
#endif

/* tools/cycle_model counts from here on */
#if FAST16_JIT
static jit16_stats_t jit_start;
#endif
__attribute__((noinline)) void profile_starts(void)
{
#if FAST16_JIT
    jit_start = jit16_stats;
#endif
#ifdef F16_PROFILE
    memset((void *)0x44000000, 0, 0x440000);
#endif
    __asm volatile ("");
}

int main(int argc, char **argv)
{
    unsigned long limit = ~0ul, every = 0, next_shot = 0;
    int burst = 4096;
    const char *histogram = NULL;
    unsigned counter = 0, count_from = 0, count_to = 0;
    double count_start = 0;
    static uint32_t executed[0x110000];
#if XLAT
    int policy = 0;
    unsigned long policy_at = 0;
    async_clock = true;
#endif
    uint32_t seed = 1, still = 0;
    int a = 1;
    for (; a < argc && argv[a][0] == '-'; ++a) {
        if (!strcmp(argv[a], "-x")) only_xrip = true;
        else if (!strcmp(argv[a], "-t")) tracing = true;
        else if (!strcmp(argv[a], "-a")) async_clock = true;
        else if (!strcmp(argv[a], "-c")) { model_clock = true; async_clock = false; }
#if XLAT
        else if (!strcmp(argv[a], "-p")) policy = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-P")) policy_at = strtoul(argv[++a], NULL, 0) * 1000000ul;
#endif
        else if (!strcmp(argv[a], "-K")) top_paragraph = strtoul(argv[++a], NULL, 0) * 64u - 1u;
        else if (!strcmp(argv[a], "-G")) sscanf(argv[++a], "%x,%u,%u", &counter, &count_from, &count_to);
        else if (!strcmp(argv[a], "-H")) histogram = argv[++a];
        else if (!strcmp(argv[a], "-E")) no_ems = true;
        else if (!strcmp(argv[a], "-M")) no_xms = true;
        else if (!strcmp(argv[a], "-b")) burst = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-m")) mips = atof(argv[++a]);
        else if (!strcmp(argv[a], "-n")) limit = strtoul(argv[++a], NULL, 0) * 1000000ul;
        else if (!strcmp(argv[a], "-d")) directory = argv[++a];
        else if (!strcmp(argv[a], "-s")) shot = argv[++a];
        else if (!strcmp(argv[a], "-e")) every = strtoul(argv[++a], NULL, 0) * 1000000ul;
        else break;
    }
    if (a >= argc) { fprintf(stderr, "usage: dos_run [-x] [-m MIPS] [-n MINSNS] [-d DIR] [-s PPM [-e MINSNS]] [-t] PROGRAM [arguments]\n"); return 2; }
    ram = mmap((void *)0x11000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
#ifdef F16_PROFILE
    if (mmap((void *)0x44000000, 0x800000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return 2;
#endif
    CPU_CB *cb;
    cpu = cpu_new(3, &cb);
    cpu->cb.io_read8 = in8; cpu->cb.io_read16 = in16; cpu->cb.io_read32 = in32;
    cpu->cb.io_write8 = out8; cpu->cb.io_write16 = out16; cpu->cb.io_write32 = out32;
    cpu->cb.pic_read_irq = read_irq;
    active_cpu = cpu;
    xrip_bind_memory();

    /* BIOS: every vector an IRET at F000, INT 8 counts ticks and ends the IRQ */
    static const uint8_t int8[] = { 0x50, 0x1E, 0x31, 0xC0, 0x8E, 0xD8, 0x83, 0x06, 0x6C, 0x04, 0x01, 0x83, 0x16, 0x6E, 0x04,
                                    0x00, 0xB0, 0x20, 0xE6, 0x20, 0x1F, 0x58, 0xCF };
    memset(ram + 0xF0000, 0xCF, 0x10000);
    memcpy(ram + 0xF1000, int8, sizeof(int8));
    memcpy(ram + 0xF1100, "\xCD\xF1\xCB", 3);
    if (!no_ems) memcpy(ram + 0xF000A, "EMMXXXX0", 8);
    memset(ram + 0xC0000, 0xFF, 0x20000);
    for (unsigned v = 0; v < 256; ++v) { const uint32_t e = 0xF0000000u | (v == 8 ? 0x1000 : v * 4); memcpy(ram + 4 * v, &e, 4); }
    ram[0x413] = 0x80; ram[0x414] = 2; ram[0x449] = 3; ram[0x44A] = 80; ram[0x463] = 0xD4; ram[0x464] = 3;
    static cpu_int_hook_t hooks[256];
    for (unsigned v = 0x10; v < 0x70; ++v) {
        hooks[v].handler = v == 0x21 ? int21 : v == 0x10 ? int10 : int_none;
        hooks[v].opaque = (void *)(uintptr_t)v;
        cpu->int_hooks[v] = &hooks[v];
    }
    hooks[0xF1].handler = int_xms; cpu->int_hooks[0xF1] = &hooks[0xF1];
    if (!no_ems) {
        static const uint32_t vector = 0xF0000200u;
        memcpy(ram + 4 * 0x67, &vector, 4);
        hooks[0x67].handler = int_ems;
    }

    /* PSP, environment, EXE */
    uint16_t largest;
    const uint16_t env = 0x0F00;
    memcpy(ram + env * 16, "PATH=C:\\\0\0\1\0C:\\PROGRAM.EXE", 28);
    allocate(top_paragraph - PSP, &largest);
    uint8_t *psp = ram + PSP * 16;
    psp[0] = 0xCD; psp[1] = 0x20; psp[2] = (uint8_t)top_paragraph; psp[3] = (uint8_t)(top_paragraph >> 8); memcpy(psp + 0x2C, &env, 2);
    char tail[128] = "";
    for (int k = a + 1; k < argc; ++k) { strcat(tail, " "); strcat(tail, argv[k]); }
    psp[0x80] = (uint8_t)strlen(tail); strcpy((char *)psp + 0x81, tail); psp[0x81 + strlen(tail)] = 13;
    const int fd = host_open(argv[a], O_RDONLY);
    static uint8_t image[1 << 20];
    const ssize_t size = fd < 0 ? -1 : read(fd, image, sizeof(image));
    if (size < 28) { fprintf(stderr, "cannot read %s\n", argv[a]); return 2; }
    if (image[0] == 'M' && image[1] == 'Z') {
        const uint16_t *h = (const uint16_t *)image;
        const uint32_t header = h[4] * 16u, length = h[2] * 512u - (h[1] ? 512u - h[1] : 0u) - header;
        const uint16_t base = PSP + 0x10;
        memcpy(ram + base * 16u, image + header, length);
        for (unsigned k = 0; k < h[3]; ++k) {
            uint16_t at[2]; memcpy(at, image + h[12] + 4 * k, 4);
            uint16_t w; uint8_t *p = ram + (base + at[1]) * 16u + at[0];
            memcpy(&w, p, 2); w += base; memcpy(p, &w, 2);
        }
        load_segment(regcs, base + h[11]); XRIP_IP = h[10];
        load_segment(regss, base + h[7]); cpu->gprx[4].r32 = h[8];
    } else {
        memcpy(psp + 0x100, image, (size_t)size);
        load_segment(regcs, PSP); XRIP_IP = 0x100; load_segment(regss, PSP); cpu->gprx[4].r32 = 0xFFFC;
    }
    load_segment(regds, PSP); load_segment(reges, PSP);
    x86_flags.value = 0x0202;
    retired = 0;
    if (async_clock) {
        sigemptyset(&alarm_set); sigaddset(&alarm_set, SIGALRM);
        struct sigaction act = { .sa_handler = on_alarm, .sa_flags = SA_RESTART };
        sigaction(SIGALRM, &act, NULL);
        const struct itimerval every_us = { { 0, 200 }, { 0, 200 } };
        setitimer(ITIMER_REAL, &every_us, NULL);
    }

    while (!finished && retired < limit) {
        cpu->native_done = false;
        if (halted) { if (!cpu->intr) { retired += 64; model_skipped += 10; if (!async_clock) tick(); if (!cpu->intr) continue; } halted = false; }
        const unsigned long before = retired;
#if XLAT
        if (retired >= policy_at) xlat_policy = (uint8_t)policy;
#endif
        cpu->next_ip = XRIP_IP;
        int n = burst;
        if (!n) { seed = seed * 1103515245u + 12345u; n = 1 + (seed >> 8 & (seed >> 28 & 1 ? 63u : 4095u)); }
#if FAST16
        if (!only_xrip) xrip_step_cpu(cpu, n);      /* RUN_GUEST */
        else
#endif
        if (histogram)
            for (int k = 0; k < n && !cpu->native_done && !halted; ++k) {
                executed[CS_BASE + XRIP_IP]++;
                run_instructions(1);
            }
        else run_instructions(n);
        if (counter) {
            const unsigned v = ram[counter] | ram[counter + 1] << 8;
            if (!count_start && v - count_from < 3u) { count_start = guest_us(); profile_starts(); }
            if (count_start && v - count_to < 9u) {
                fprintf(stderr, "count %u to %u: %.1f ms, %.3f a second\n", count_from, count_to, (guest_us() - count_start) / 1e3,
                        (count_to - count_from) * 1e6 / (guest_us() - count_start));
#if FAST16_JIT
                fprintf(stderr, "window: %u traces tried, %u too cold, %u translated, %u evicted\n",
                        jit16_stats.attempts - jit_start.attempts, jit16_stats.cold - jit_start.cold,
                        jit16_stats.traces - jit_start.traces, jit16_stats.evicted - jit_start.evicted);
#endif
                break;
            }
        }
        /* (a slice of the translator may be spent on compiling) */
        still = retired == before && !finished ? still + 1 : 0;
        if (still > (async_clock || model_clock ? 1000000u : 0u)) { fprintf(stderr, "no progress\n"); state(); return 3; }
        if (!async_clock) tick();
        if (shot && every && retired >= next_shot) {
            char name[512];
            snprintf(name, sizeof(name), "%s.%05lu", shot, retired / 1000000ul);
            screen(name);
            next_shot += every;
        }
    }
    fflush(stdout);
    fprintf(stderr, "\n%s: %s, exit code %d, %.1f M instructions, %.1f s of guest time at %.1f MIPS\n",
            only_xrip ? "xrip" : "fast16", finished ? "finished" : "stopped", exit_code, retired / 1e6, guest_us() / 1e6, mips);
    if (!finished) state();
#if XLAT
    if (!only_xrip) report();
#endif
    if (shot && !shot_taken) screen(shot);
    if (histogram) {
#ifdef F16_PROFILE
        memcpy(executed, (void *)0x44000000, sizeof(executed));     /* by fast16, without the traces */
#endif
        FILE *f = fopen(histogram, "wb");
        fwrite(executed, 4, 0x110000, f);
        fwrite(ram, 1, 0x100000, f);
        fclose(f);
    }
    return finished ? exit_code : 4;
}
