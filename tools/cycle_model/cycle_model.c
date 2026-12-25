/*
 * qemu-user plugin: a rough clock count of Thumb code as an RP2350 core runs
 * it out of SRAM, and out of flash and PSRAM through the XIP cache.
 *
 *   qemu-arm -plugin cycle_model.so,map=FILE[,mhz=504,...] PROGRAM
 *
 * FILE, one per line, hexadecimal (made by regions.py):
 *   s LO HI NAME   code in SRAM
 *   f LO HI NAME   code in flash (cached)
 *   h LO HI NAME   code of the harness: takes no time
 *   d LO HI        data in PSRAM (cached); code run from there as well
 *   t ADDRESS      the microsecond timer, a word this plugin moves
 *   r ADDRESS      retired instructions (the harness), for the report
 *
 * blocks=FILE: the blocks that ran: address, end, runs, clocks of one run,
 * clocks of all cache misses.
 * x86=FILE: the clocks by x86 instruction, with all it called: "i address
 * times clocks" when fast16 or fast32 fetched it (LDRB r2, [r4], #1), "t
 * address times clocks" for the blocks of traces.
 *
 * skip=1: up to the address of "r" only the clock runs, roughly, which takes a
 * quarter of the time; the cache is empty there.
 *
 * An instruction takes 1 clock and more for loads, multiple transfers, taken
 * branches and divisions. The cache: 16 KB, 2 ways, lines of 8 bytes. What a
 * miss costs is a parameter (psram=, flash= random; pseq=, fseq= when it goes
 * on where the last one ended). Not modelled: the other core, DMA, write
 * buffers, dual issue. Good for comparing variants, not for absolute numbers.
 */
#include <glib.h>
#include <qemu-plugin.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

typedef struct { uint32_t lo, hi; char kind; char name[52]; uint64_t clocks, insns, misses; } range_t;
typedef struct block { uint32_t at, end, clocks, insns; range_t *range; bool cached, reset; uint64_t runs, missed; struct block *next; } block_t;

static range_t ranges[4096], other = { .kind = 'h', .name = "(libc)" }, psram_code = { .kind = 'd', .name = "(translated, PSRAM)" },
               sram_code = { .kind = 's', .name = "(translated, SRAM)" };
static unsigned n_ranges;
static uint32_t data_lo[8], data_hi[8], timer_at, l1_lo[4], l1_hi[4], reset_at;
static unsigned n_data, n_l1;
/* 504 MHz less what the model leaves out; with these two numbers a Doom
 * timedemo takes as long as on the board (docs, 76.5). */
static double mhz = 420;
static uint32_t psram = 225, pseq = 105, flash = 255, fseq = 135, write_back = 90;
static uint64_t clocks, clocks0, next_us, us, host_insns;
static uint32_t tag[1024][2], last_miss;
static uint8_t mru[1024], dirty[1024][2];
static uint64_t hits, data_misses, code_misses, writebacks, data_clocks, code_clocks;
static block_t *previous, *translated, *current;
static const char *blocks_file;
static range_t *running = &other;
#define GUEST 0x11000000u
#define X86 0x1000000u          /* of guest memory, and of the addresses of traces */
static const char *x86_file;
static uint32_t *x86_times, x86_at;
static bool skipping;
static uint64_t *x86_clocks, x86_since;
static inline void x86_goes_on(uint32_t at)
{
    x86_clocks[x86_at] += clocks - x86_since;
    x86_since = clocks;
    x86_at = at;
    x86_times[at]++;
}
static void on_fetch(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t vaddr, void *data)
{
    (void)cpu; (void)info; (void)data;
    const uint32_t at = (uint32_t)vaddr - GUEST;
    if (at < X86) x86_goes_on(at);
}

static inline uint32_t touch(uint32_t at, bool store, bool code)
{
    const uint32_t line = at >> 3, set = line & 1023u;
    for (unsigned w = 0; w < 2; ++w)
        if (tag[set][w] == line) { mru[set] = (uint8_t)w; dirty[set][w] |= store; hits++; return 0; }
    const unsigned w = !mru[set];
    const bool in_flash = at < 0x10000000u;
    uint32_t cost = line == last_miss + 1 ? (in_flash ? fseq : pseq) : in_flash ? flash : psram;
    if (dirty[set][w]) { cost += write_back; writebacks++; }
    tag[set][w] = line; dirty[set][w] = store; mru[set] = (uint8_t)w; last_miss = line;
    if (code) { code_misses++; code_clocks += cost; } else { data_misses++; data_clocks += cost; }
    running->misses++;
    return cost;
}

static void clock_moved(void)
{
    const uint64_t now = (uint64_t)(clocks / mhz);
    next_us = (uint64_t)((now + 1) * mhz) + 1;
    us = now;
    const uint32_t word = (uint32_t)now;
    static GByteArray *bytes;
    if (!bytes) bytes = g_byte_array_sized_new(4);
    g_byte_array_set_size(bytes, 0);
    g_byte_array_append(bytes, (const guint8 *)&word, 4);
    qemu_plugin_write_memory_vaddr(timer_at, bytes);
}

/* The counts from here on; the clock runs on. */
static void start_again(void)
{
    for (block_t *b = translated; b; b = b->next) b->runs = b->missed = 0;
    for (unsigned k = 0; k < n_ranges; ++k) ranges[k].clocks = ranges[k].insns = ranges[k].misses = 0;
    sram_code.clocks = sram_code.insns = sram_code.misses = psram_code.clocks = psram_code.insns = psram_code.misses = 0;
    hits = data_misses = code_misses = writebacks = data_clocks = code_clocks = 0;
    clocks0 = clocks;
    if (x86_file) {
        memset(x86_times, 0, 2u * X86 * sizeof(*x86_times));
        memset(x86_clocks, 0, 2u * X86 * sizeof(*x86_clocks));
        x86_since = clocks;
    }
}

static void on_block(unsigned cpu, void *data)
{
    block_t *b = data;
    (void)cpu;
    if (b->reset) start_again();
    range_t *r = running = b->range;
    b->runs++;
    if (r->kind == 'h') { host_insns += b->insns; previous = NULL; return; }
    if (x86_file && r == &sram_code) x86_goes_on(X86 + b->at % X86);
    uint32_t n = b->clocks;
    if (previous && b->at != previous->end) n += 2;     /* a taken branch refills the pipeline */
    previous = b;
    current = b;
    if (b->cached) {
        const uint32_t before = n;
        for (uint32_t at = b->at & ~7u; at < b->end; at += 8) n += touch(at, false, true);
        b->missed += n - before;
    }
    clocks += n; r->clocks += n; r->insns += b->insns;
    if (clocks >= next_us && timer_at) clock_moved();
}

static void on_memory(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t vaddr, void *data)
{
    const uint32_t at = (uint32_t)vaddr;
    (void)cpu; (void)data;
    for (unsigned k = 0; k < n_data; ++k)
        if (at - data_lo[k] < data_hi[k] - data_lo[k]) {
            const uint32_t n = touch(at, qemu_plugin_mem_is_store(info), false);
            clocks += n; running->clocks += n;
            if (current) current->missed += n;
            return;
        }
}

static void on_translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb);
static void at_exit(qemu_plugin_id_t id, void *data);
static void skipped(qemu_plugin_id_t id)
{
    skipping = false;
    start_again();
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate);
    qemu_plugin_register_atexit_cb(id, at_exit, NULL);
}
static qemu_plugin_id_t own_id;
static void on_skipped_block(unsigned cpu, void *data)
{
    (void)cpu;
    clocks += (uintptr_t)data;
    if (clocks >= next_us && timer_at) clock_moved();
}
static void on_skip_ends(unsigned cpu, void *data)
{
    (void)cpu; (void)data;
    if (skipping) qemu_plugin_reset(own_id, skipped);
}

static range_t *find(uint32_t at)
{
    for (unsigned k = 0; k < n_ranges; ++k)
        if (at - ranges[k].lo < ranges[k].hi - ranges[k].lo) return &ranges[k];
    for (unsigned k = 0; k < n_l1; ++k)
        if (at - l1_lo[k] < l1_hi[k] - l1_lo[k]) return &sram_code;
    for (unsigned k = 0; k < n_data; ++k)
        if (at - data_lo[k] < data_hi[k] - data_lo[k]) return &psram_code;
    return &other;
}

static unsigned bits(uint32_t v) { return (unsigned)__builtin_popcount(v); }

/* Clocks beyond the first. */
static unsigned extra(const uint8_t *p, size_t size, bool *memory)
{
    const uint32_t a = p[0] | p[1] << 8;
    if (size == 2) {
        const unsigned top = a >> 12;
        *memory = true;
        if (a >> 11 == 9) return 1;                                     /* LDR literal */
        if (top == 5) return (a >> 9 & 7) >= 3;                         /* register offset */
        if (top >= 6 && top <= 9) return a >> 11 & 1;                   /* immediate */
        if (top == 0xC) return bits(a & 0xFF);                          /* LDM, STM */
        if ((a & 0xF600) == 0xB400) return bits(a & 0x1FF) + ((a & 0x900) == 0x900 ? 1 : 0);
        *memory = false;
        return 0;
    }
    const uint32_t b = p[2] | p[3] << 8;
    *memory = true;
    if ((a & 0xFE40) == 0xE800) return bits(b);                         /* LDM, STM */
    if ((a & 0xFE40) == 0xE840) return (a & 0xFFF0) == 0xE8D0 && (b & 0xF0) < 0x20 ? 2 : 1; /* LDRD, TBB */
    if ((a & 0xFE00) == 0xF800) return a >> 4 & 1;                      /* LDR, STR */
    *memory = (a & 0xEE00) == 0xEC00;
    if ((a & 0xFFD0) == 0xFB90) return 5;                               /* SDIV, UDIV */
    return 0;
}

static void on_translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    const size_t n = qemu_plugin_tb_n_insns(tb);
    if (skipping) {
        const uint32_t at = (uint32_t)qemu_plugin_tb_vaddr(tb);
        if (reset_at && at == reset_at)
            qemu_plugin_register_vcpu_tb_exec_cb(tb, on_skip_ends, QEMU_PLUGIN_CB_RW_REGS, NULL);
        else if (find(at)->kind != 'h')
            qemu_plugin_register_vcpu_tb_exec_cb(tb, on_skipped_block, QEMU_PLUGIN_CB_RW_REGS, (void *)(uintptr_t)(3u * n));
        return;
    }
    block_t *b = g_new0(block_t, 1);
    (void)id;
    b->at = b->end = (uint32_t)qemu_plugin_tb_vaddr(tb);
    b->range = find(b->at);
    b->reset = reset_at && b->at == reset_at;
    b->next = translated; translated = b;
    b->cached = b->range->kind == 'f' || b->range->kind == 'd';
    for (size_t k = 0; k < n; ++k) {
        struct qemu_plugin_insn *i = qemu_plugin_tb_get_insn(tb, k);
        uint8_t p[4] = { 0 };
        const size_t size = qemu_plugin_insn_data(i, p, 4);
        bool memory;
        if (x86_file && size == 4 && p[0] == 0x14 && p[1] == 0xF8 && p[2] == 0x01 && p[3] == 0x2B)
            qemu_plugin_register_vcpu_mem_cb(i, on_fetch, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_R, NULL);
        b->clocks += 1 + extra(p, size, &memory);
        b->insns++;
        b->end += (uint32_t)size;
        if (memory && b->range->kind != 'h')
            qemu_plugin_register_vcpu_mem_cb(i, on_memory, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
    }
    qemu_plugin_register_vcpu_tb_exec_cb(tb, on_block, QEMU_PLUGIN_CB_RW_REGS, b);
}

static int order(const void *a, const void *b)
{
    const range_t *x = *(range_t *const *)a, *y = *(range_t *const *)b;
    return x->clocks < y->clocks ? 1 : x->clocks > y->clocks ? -1 : 0;
}

static void at_exit(qemu_plugin_id_t id, void *data)
{
    static range_t *sorted[4100];
    unsigned n = 0;
    (void)id; (void)data;
    for (unsigned k = 0; k < n_ranges; ++k) if (ranges[k].clocks) sorted[n++] = &ranges[k];
    if (sram_code.clocks) sorted[n++] = &sram_code;
    if (psram_code.clocks) sorted[n++] = &psram_code;
    qsort(sorted, n, sizeof(sorted[0]), order);
    if (blocks_file) {          /* of translated code: address, end, runs, clocks */
        FILE *f = fopen(blocks_file, "w");
        for (const block_t *b = translated; f && b; b = b->next)
            if (b->runs) fprintf(f, "%x %x %llu %u %llu\n", b->at, b->end, (unsigned long long)b->runs, b->clocks, (unsigned long long)b->missed);
        if (f) fclose(f);
    }
    if (x86_file) {
        FILE *f = fopen(x86_file, "w");
        x86_clocks[x86_at] += clocks - x86_since;
        for (uint32_t k = 0; f && k < 2u * X86; ++k)
            if (x86_clocks[k]) fprintf(f, "%c %06X %u %llu\n", k < X86 ? 'i' : 't', k % X86, x86_times[k], (unsigned long long)x86_clocks[k]);
        if (f) fclose(f);
    }
    char line[400];
    clocks -= clocks0;
    snprintf(line, sizeof(line), "model: %.3f s at %.0f MHz, %.1f M clocks; misses: code %.2f M (%.1f %% of the clocks), data %.2f M (%.1f %%); write-backs %.2f M\n",
             clocks / mhz / 1e6, mhz, clocks / 1e6, code_misses / 1e6, 100.0 * code_clocks / (clocks + 1), data_misses / 1e6,
             100.0 * data_clocks / (clocks + 1), writebacks / 1e6);
    qemu_plugin_outs(line);
    for (unsigned k = 0; k < n && k < 60; ++k) {
        snprintf(line, sizeof(line), "  %5.1f %% %9.1f M clocks %9.1f M insns %8.2f M misses  %c %s\n", 100.0 * sorted[k]->clocks / clocks,
                 sorted[k]->clocks / 1e6, sorted[k]->insns / 1e6, sorted[k]->misses / 1e6, sorted[k]->kind, sorted[k]->name);
        qemu_plugin_outs(line);
    }
}

static void read_map(const char *name)
{
    FILE *f = fopen(name, "r");
    char line[256], kind, text[128];
    if (!f) { fprintf(stderr, "cycle_model: no %s\n", name); exit(2); }
    while (fgets(line, sizeof(line), f)) {
        unsigned lo, hi;
        text[0] = 0;
        const int n = sscanf(line, "%c %x %x %127s", &kind, &lo, &hi, text);
        if (n < 2) continue;
        if (kind == 't') timer_at = lo;
        else if (kind == 'r') reset_at = lo;
        else if (kind == 'l') { if (n_l1 < 4) { l1_lo[n_l1] = lo; l1_hi[n_l1++] = hi; } }
        else if (kind == 'd') { data_lo[n_data] = lo; data_hi[n_data++] = hi; }
        else if (n >= 3 && n_ranges < 4096) {
            range_t *r = &ranges[n_ranges++];
            r->lo = lo; r->hi = hi; r->kind = kind; snprintf(r->name, sizeof(r->name), "%s", text);
        }
    }
    fclose(f);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
    (void)info;
    for (int k = 0; k < argc; ++k) {
        char *v = strchr(argv[k], '=');
        if (!v) return -1;
        *v++ = 0;
        if (!strcmp(argv[k], "map")) read_map(v);
        else if (!strcmp(argv[k], "blocks")) blocks_file = g_strdup(v);
        else if (!strcmp(argv[k], "x86")) {
            x86_file = g_strdup(v);
            x86_times = calloc(2u * X86, sizeof(*x86_times));
            x86_clocks = calloc(2u * X86, sizeof(*x86_clocks));
        }
        else if (!strcmp(argv[k], "skip")) skipping = atoi(v) != 0;
        else if (!strcmp(argv[k], "mhz")) mhz = atof(v);
        else if (!strcmp(argv[k], "psram")) psram = (uint32_t)atoi(v);
        else if (!strcmp(argv[k], "pseq")) pseq = (uint32_t)atoi(v);
        else if (!strcmp(argv[k], "flash")) flash = (uint32_t)atoi(v);
        else if (!strcmp(argv[k], "fseq")) fseq = (uint32_t)atoi(v);
        else if (!strcmp(argv[k], "wb")) write_back = (uint32_t)atoi(v);
        else return -1;
    }
    memset(tag, 0xFF, sizeof(tag));
    own_id = id;
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate);
    qemu_plugin_register_atexit_cb(id, at_exit, NULL);
    return 0;
}
