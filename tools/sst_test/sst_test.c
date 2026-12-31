/*
 * The CPU against a real 386: SingleStepTests (github.com/SingleStepTests/80386,
 * and 80286). A test is one instruction with the registers and the memory
 * before it and after it, as a 386 left them. XRIP's run_instructions() runs
 * it, or with -f run_guest(): the fast interpreters with XRIP behind them, as
 * in the firmware. See run.sh.
 *
 *   sst_test [-f] [-v] [-n tests of a file] FOLDER [first letters of the files]
 *   sst_test [-f] --rom test386.bin         the ROM of test386.asm, see below
 *
 * FOLDER has the .MOO files (gzip -d first) and, for the 386, 80386.csv and
 * revocation_list.txt from the same repository. -v: the first three tests of
 * each file that fail.
 *
 * The reader of the MOO files follows tests/sst_test.c of Pico-386
 * (github.com/xrip/pico-286, MIT, (c) 2026 xrip).
 *
 * SPDX-License-Identifier: MIT
 */
#include <dirent.h>
#include <strings.h>
#include <sys/mman.h>
#include <string.h>
#include "../../src/fpu_state.h"
#include "../../src/xrip386/cpu.c"

/* ---- the machine around the CPU: 2 MB of RAM, ports that read FFh ---- */
#define RAM_SIZE 0x200000u
unsigned long phys_mem_size = RAM_SIZE;
static uint64_t pc_block[0x20000 / 8];
void *g_pc = pc_block;
static uint8_t *ram;
void panic(const char *format, ...) { fprintf(stderr, "panic: %s\n", format); exit(2); }
void *nf_memset(void *p, int v, size_t n) { return memset(p, v, n); }
uint32_t pc_guest_video_copy(uint32_t s, uint32_t d, uint32_t n) { (void)s; (void)d; (void)n; return 0; }
uint32_t pc_guest_video_write(uint32_t s, const uint8_t *p, uint32_t d, uint32_t n) { (void)s; (void)p; (void)d; (void)n; return 0; }
bool rp2350_bios_handler(CPU *c, uint8_t id) { (void)c; (void)id; return true; }
#include "vga_lend.h"
vga_direct_t vga_direct;
/* A0000-BFFFF is the display's in the firmware; here it is memory as the rest */
static uint32_t written[4096];
static unsigned n_written;      /* above 4096: all of the memory is cleared */
static void note(uint32_t a) { if (n_written < 4096) written[n_written] = a; if (n_written <= 4096) ++n_written; }
uint8_t iomem_read8(void *o, uint32_t a) { (void)o; return ram[a % RAM_SIZE]; }
void iomem_write8(void *o, uint32_t a, uint8_t v) { (void)o; ram[a % RAM_SIZE] = v; }
uint16_t iomem_read16(void *o, uint32_t a) { return iomem_read8(o, a) | iomem_read8(o, a + 1) << 8; }
uint32_t iomem_read32(void *o, uint32_t a) { return iomem_read16(o, a) | (uint32_t)iomem_read16(o, a + 2) << 16; }
void iomem_write16(void *o, uint32_t a, uint16_t v) { iomem_write8(o, a, (uint8_t)v); iomem_write8(o, a + 1, v >> 8); }
void iomem_write32(void *o, uint32_t a, uint32_t v) { iomem_write16(o, a, (uint16_t)v); iomem_write16(o, a + 2, v >> 16); }
static u8 io_r8(void *o, int p) { (void)o; (void)p; return 0xFF; }
static u16 io_r16(void *o, int p) { (void)o; (void)p; return 0xFFFF; }
static u32 io_r32(void *o, int p) { (void)o; (void)p; return 0xFFFFFFFFu; }
static void io_w8(void *o, int p, u8 v) { (void)o; (void)p; (void)v; }
static void io_w16(void *o, int p, u16 v) { (void)o; (void)p; (void)v; }
static void io_w32(void *o, int p, u32 v) { (void)o; (void)p; (void)v; }
static int read_irq(void *o) { (void)o; return 0x60; }
static CPU *cpu;
static bool fast;

/* ---- the MOO file ---- */
enum {
    R_CR0, R_CR3, R_EAX, R_EBX, R_ECX, R_EDX, R_ESI, R_EDI, R_EBP, R_ESP,
    R_CS, R_DS, R_ES, R_FS, R_GS, R_SS, R_EIP, R_EFLAGS, R_DR6, R_DR7, REGISTER_COUNT
};
static const char *const register_names[REGISTER_COUNT] = {
    "cr0", "cr3", "eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp",
    "cs", "ds", "es", "fs", "gs", "ss", "eip", "eflags", "dr6", "dr7"
};
/* REGS, the 16-bit chunk: ax bx cx dx cs ss ds es sp bp si di ip flags */
static const uint8_t regs16_order[14] = {
    R_EAX, R_EBX, R_ECX, R_EDX, R_CS, R_SS, R_DS, R_ES, R_ESP, R_EBP, R_ESI, R_EDI, R_EIP, R_EFLAGS
};
static int general_index(int id)
{
    switch (id) {
    case R_EAX: return regax; case R_EBX: return regbx; case R_ECX: return regcx; case R_EDX: return regdx;
    case R_ESI: return regsi; case R_EDI: return regdi; case R_EBP: return regbp; case R_ESP: return regsp;
    }
    return -1;
}
static int segment_index(int id)
{
    switch (id) {
    case R_CS: return regcs; case R_DS: return regds; case R_ES: return reges;
    case R_SS: return regss; case R_FS: return regfs; case R_GS: return reggs;
    }
    return -1;
}
static bool cpu_has(int id) { return general_index(id) >= 0 || segment_index(id) >= 0 || id == R_EIP || id == R_EFLAGS; }
static void set_register(int id, uint32_t value)
{
    if (general_index(id) >= 0) dwordregs[general_index(id)] = value;
    else if (segment_index(id) >= 0) load_segment((uint8_t)segment_index(id), (uint16_t)value);
    else if (id == R_EIP) XRIP_IP = value;
    else if (id == R_EFLAGS) { x86_flags.value = value; flags_op = 0; }
}
static uint32_t get_register(int id)
{
    if (general_index(id) >= 0) return dwordregs[general_index(id)];
    if (segment_index(id) >= 0) return segregs[segment_index(id)];
    if (id == R_EIP) return XRIP_IP;
    return flags_now()->value;
}

typedef struct { const uint8_t *data; uint32_t length; } chunk_t;
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static int find_chunk(const uint8_t *data, uint32_t length, const char *type, chunk_t *chunk)
{
    for (uint32_t at = 0; at + 8 <= length; at += 8 + le32(data + at + 4))
        if (!memcmp(data + at, type, 4)) {
            chunk->data = data + at + 8;
            chunk->length = le32(data + at + 4);
            return 1;
        }
    chunk->data = (const uint8_t *)"\0\0\0\0";
    chunk->length = 0;
    return 0;
}
/* a mask of the registers that are there, then their values */
static uint32_t read_registers(chunk_t chunk, bool wide, uint32_t values[REGISTER_COUNT])
{
    uint32_t present = 0;
    if (wide) {
        const uint32_t bits = le32(chunk.data);
        const uint8_t *p = chunk.data + 4;
        for (int i = 0; i < REGISTER_COUNT; i++)
            if (bits & 1u << i) { values[i] = le32(p); p += 4; present |= 1u << i; }
    } else {
        const uint16_t bits = le16(chunk.data);
        const uint8_t *p = chunk.data + 2;
        for (int i = 0; i < 14; i++)
            if (bits & 1u << i) { values[regs16_order[i]] = le16(p); p += 2; present |= 1u << regs16_order[i]; }
    }
    return present;
}
static bool find_registers(chunk_t state, const char *wide_type, const char *narrow_type, chunk_t *chunk, bool *wide)
{
    *wide = find_chunk(state.data, state.length, wide_type, chunk);
    return *wide || find_chunk(state.data, state.length, narrow_type, chunk);
}
static int a_prefix(uint8_t b)
{
    return b == 0x26 || b == 0x2E || b == 0x36 || b == 0x3E || b == 0x64 || b == 0x65 ||
           b == 0x66 || b == 0x67 || b == 0xF0 || b == 0xF2 || b == 0xF3;
}

static void write_byte(uint32_t a, uint8_t v) { a %= RAM_SIZE; ram[a] = v; note(a); }
static void clear_memory(void)
{
    if (n_written > 4096) memset(ram, 0, RAM_SIZE);
    else for (unsigned i = 0; i < n_written; i++) ram[written[i]] = 0;
    n_written = 0;
}

/* Until the HLT that ends every test has run. */
static int run_to_halt(void)
{
    for (int step = 0; step < 1000; step++) {
        uint32_t at = CS_BASE + XRIP_IP;
        while (a_prefix(ram[at % RAM_SIZE])) at++;
        const int halt = ram[at % RAM_SIZE] == 0xF4;
        if (fast) run_guest(1);
        else run_instructions(1);
        if (halt || halted) return 1;
    }
    return 0;
}

static char failure[256];
/* 1: passed, 0: failed, -1: not run */
static int run_test(chunk_t test, const uint32_t file_masks[REGISTER_COUNT])
{
    const uint8_t *sub = test.data + 4;
    const uint32_t length = test.length - 4;
    chunk_t init, final, regs, mem, bytes, excp;
    bool wide;
    if (!find_chunk(sub, length, "INIT", &init) || !find_chunk(sub, length, "FINA", &final) ||
        !find_chunk(sub, length, "BYTS", &bytes)) {
        snprintf(failure, sizeof failure, "broken test chunk");
        return 0;
    }
    clear_memory();
    uint32_t values[REGISTER_COUNT] = {0};
    find_registers(init, "RG32", "REGS", &regs, &wide);
    const uint32_t initial = read_registers(regs, wide, values);
    halted = false; pending_trap = false;
    cpu->i286_irq_shadow = false; cpu->native_done = false; cpu->intr = false;
    for (int i = 0; i < REGISTER_COUNT; i++)
        if (initial & 1u << i) set_register(i, values[i]);
    find_chunk(init.data, init.length, "RAM ", &mem);
    for (uint32_t i = 0, n = le32(mem.data); i < n; i++)
        write_byte(le32(mem.data + 4 + i * 5), mem.data[4 + i * 5 + 4]);
    /* what the instruction writes is cleared before the next test, too */
    find_chunk(final.data, final.length, "RAM ", &mem);
    for (uint32_t i = 0, n = le32(mem.data); i < n; i++) note(le32(mem.data + 4 + i * 5) % RAM_SIZE);

    if (!run_to_halt()) {
        snprintf(failure, sizeof failure, "no HLT reached; before: eax %08X ebx %08X ecx %08X edx %08X, now at %04X:%08X",
                 values[R_EAX], values[R_EBX], values[R_ECX], values[R_EDX], segregs[regcs], XRIP_IP);
        return 0;
    }

    uint32_t masks[REGISTER_COUNT];
    memcpy(masks, file_masks, sizeof masks);
    chunk_t mask_chunk;
    bool mask_wide;
    if (find_registers(final, "RM32", "RMSK", &mask_chunk, &mask_wide)) read_registers(mask_chunk, mask_wide, masks);

    uint32_t expected[REGISTER_COUNT];
    find_registers(final, "RG32", "REGS", &regs, &wide);
    const uint32_t present = read_registers(regs, wide, expected);
    const uint32_t width_mask = wide ? 0xFFFFFFFFu : 0xFFFFu;
    for (int i = 0; i < REGISTER_COUNT; i++) {
        if (!(present & 1u << i) || !cpu_has(i)) continue;
        uint32_t mask = masks[i] & width_mask;
        if (i == R_EFLAGS) mask &= 0x3FFFF;     /* 18 to 31 are reserved on the 386 */
        const uint32_t actual = get_register(i);
        if ((actual & mask) != (expected[i] & mask)) {
            snprintf(failure, sizeof failure, "%s = %08X, expected %08X (mask %08X); before: eax %08X ebx %08X ecx %08X edx %08X eflags %08X",
                     register_names[i], actual, expected[i], mask, values[R_EAX], values[R_EBX], values[R_ECX],
                     values[R_EDX], values[R_EFLAGS]);
            return 0;
        }
    }
    /* the flags that an exception pushes may have undefined bits */
    uint32_t flags_at = 0xFFFFFFFFu;
    if (find_chunk(sub, length, "EXCP", &excp)) flags_at = le32(excp.data + 1) % RAM_SIZE;
    for (uint32_t i = 0, n = le32(mem.data); i < n; i++) {
        const uint32_t a = le32(mem.data + 4 + i * 5) % RAM_SIZE;
        uint8_t mask = 0xFF;
        if (a == flags_at) mask = (uint8_t)masks[R_EFLAGS];
        if (a == (flags_at + 1) % RAM_SIZE) mask = (uint8_t)(masks[R_EFLAGS] >> 8);
        const uint8_t v = mem.data[4 + i * 5 + 4];
        if ((ram[a] & mask) != (v & mask)) {
            snprintf(failure, sizeof failure, "memory[%06X] = %02X, expected %02X", a, ram[a], v);
            return 0;
        }
    }
    return 1;
}

/* Flags that the manual leaves undefined, by opcode: the column f_umask of
 * 80386.csv (op: the opcode, ex: the extension of a group). */
typedef struct { char op[5]; int extension; uint16_t defined; } flag_mask_t;
static flag_mask_t flag_masks[1024];
static int flag_mask_count;
static void load_flag_masks(const char *folder)
{
    char path[1024], line[1024];
    snprintf(path, sizeof path, "%s/80386.csv", folder);
    FILE *file = fopen(path, "r");
    if (!file) return;
    while (fgets(line, sizeof line, file) && flag_mask_count < 1024) {
        char *fields[48] = {0};
        int count = 0;
        for (char *p = line; count < 48; count++) {
            fields[count] = p;
            p = strchr(p, ',');
            if (!p) { count++; break; }
            *p++ = 0;
        }
        if (count < 40 || !fields[39][0] || strncmp(fields[39], "0x", 2)) continue;
        flag_mask_t *m = &flag_masks[flag_mask_count++];
        snprintf(m->op, sizeof m->op, "%s", fields[0]);
        m->extension = fields[4][0] ? atoi(fields[4]) : -1;
        m->defined = (uint16_t)strtol(fields[39], NULL, 16);
    }
    fclose(file);
}
static uint16_t defined_flags_for(const char *name)
{
    while (!strncmp(name, "66", 2) || !strncmp(name, "67", 2)) name += 2;
    char op[5] = {0};
    int n = 0;
    while (n < 4 && name[n] && name[n] != '.') n++;
    memcpy(op, name, (size_t)n);
    const int extension = name[n] == '.' && name[n + 1] != 'M' ? atoi(name + n + 1) : -1;
    for (int i = 0; i < flag_mask_count; i++)
        if (!strcmp(flag_masks[i].op, op) && flag_masks[i].extension == extension) return flag_masks[i].defined;
    return 0xFFFF;
}
static char revoked[256][41];
static int revoked_count;
static void load_revocation_list(const char *folder)
{
    char path[1024], line[128];
    snprintf(path, sizeof path, "%s/revocation_list.txt", folder);
    FILE *file = fopen(path, "r");
    if (!file) return;
    while (revoked_count < 256 && fgets(line, sizeof line, file))
        if (strlen(line) >= 40) memcpy(revoked[revoked_count++], line, 40);
    fclose(file);
}
static bool is_revoked(chunk_t test)
{
    chunk_t hash;
    if (!revoked_count || !find_chunk(test.data + 4, test.length - 4, "HASH", &hash)) return false;
    char hex[41];
    for (int i = 0; i < 20; i++) sprintf(hex + i * 2, "%02x", hash.data[i]);
    for (int i = 0; i < revoked_count; i++)
        if (!strncasecmp(revoked[i], hex, 40)) return true;
    return false;
}
static int compare_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* test386.asm (github.com/barotto/test386.asm): a ROM of 64 KB at F0000 that
 * tests the 386 in real and protected mode, with paging, and writes the number
 * of its test to port 190h; FFh: all passed. On an error it stops in HLT. */
static uint8_t post_code;
static bool post_seen;
static void post_w8(void *o, int p, u8 v) { (void)o; if (p == 0x190) { post_code = v; post_seen = true; } }
static int rom_test(const char *path)
{
    FILE *rom = fopen(path, "rb");
    const size_t size = rom ? fread(ram + 0xE0000, 1, 0x20000, rom) : 0;
    if (rom) fclose(rom);
    if (size == 0x10000) memmove(ram + 0xF0000, ram + 0xE0000, size);
    else if (size != 0x20000) { fprintf(stderr, "%s: not a ROM of 64 or 128 KB\n", path); return 2; }
    cpu->cb.io_write8 = post_w8;
    load_segment(regcs, 0xF000);
    XRIP_IP = 0xFFF0;
    x86_flags.value = 2; flags_op = 0;
    uint32_t trail[32] = {0}, n_trail = 0, last = 0, same = 0;
    unsigned long steps;
    for (steps = 0; steps < 200000000ul; steps++) {
        void *context[5];
        fault_point = context;
        if (__builtin_setjmp(context)) deliver_fault();
        else if (fast) run_guest(1);
        else run_instructions(1);
        fault_point = NULL;
        if (post_seen) {
            post_seen = false;
            printf("POST %02X\n", post_code);
            if (post_code == 0xFF) { printf("test386: passed (%s)\n", fast ? "fast interpreters" : "XRIP"); return 0; }
        }
        if (halted) break;
        const uint32_t at = CS_BASE + XRIP_IP;
        same = at == last ? same + 1 : 0;
        if (same > 1000000) break;
        if (at != last) trail[n_trail++ % 32] = XRIP_IP;
        last = at;
    }
    printf("test386: stopped in test %02X after %lu instructions at %04X:%08X; the EIPs before:\n",
           post_code, steps, segregs[regcs], XRIP_IP);
    for (int i = 0; i < 32; i++) printf(" %X", trail[(n_trail + i) % 32]);
    printf("\nEAX %08X ECX %08X EDX %08X EBX %08X ESP %08X EFLAGS %08X\n", dwordregs[regax], dwordregs[regcx],
           dwordregs[regdx], dwordregs[regbx], dwordregs[regsp], flags_now()->value);
    return 1;
}

int main(int argc, char **argv)
{
    int verbose = 0;
    const char *rom = NULL;
    long limit = -1;
    const char *folder = NULL, *only = "";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-f")) fast = true;
        else if (!strcmp(argv[i], "-v")) verbose = 3;
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) limit = atol(argv[++i]);
        else if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom = argv[++i];
        else if (!folder) folder = argv[i];
        else only = argv[i];
    }
    ram = mmap((void *)0x11000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (ram != (uint8_t *)0x11000000) { perror("mmap"); return 2; }
    CPU_CB *cb;
    cpu = cpu_new(3, &cb);
    cpu->cb.io_read8 = io_r8; cpu->cb.io_read16 = io_r16; cpu->cb.io_read32 = io_r32;
    cpu->cb.io_write8 = io_w8; cpu->cb.io_write16 = io_w16; cpu->cb.io_write32 = io_w32;
    cpu->cb.pic_read_irq = read_irq;
    active_cpu = cpu;
    xrip_bind_memory();
    n_written = 4097;
    if (rom) return rom_test(rom);
    DIR *dir = folder ? opendir(folder) : NULL;
    if (!dir) {
        fprintf(stderr, "usage: %s [-f] [-v] [-n tests of a file] FOLDER [first letters of the files]\n       %s [-f] --rom test386.bin\n", argv[0], argv[0]);
        return 2;
    }

    load_revocation_list(folder);
    load_flag_masks(folder);
    static char *names[2048];
    int name_count = 0;
    for (struct dirent *e; (e = readdir(dir)) && name_count < 2048;) {
        const size_t n = strlen(e->d_name);
        if (n > 4 && !strcmp(e->d_name + n - 4, ".MOO") && !strncmp(e->d_name, only, strlen(only)))
            names[name_count++] = strdup(e->d_name);
    }
    closedir(dir);
    qsort(names, (size_t)name_count, sizeof *names, compare_names);

    long total_passed = 0, total_failed = 0, total_skipped = 0, total_faults = 0;
    int clean = 0;
    for (int f = 0; f < name_count; f++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", folder, names[f]);
        FILE *file = fopen(path, "rb");
        if (!file) continue;
        fseek(file, 0, SEEK_END);
        const long size = ftell(file);
        rewind(file);
        uint8_t *data = malloc((size_t)size);
        if (!data || fread(data, 1, (size_t)size, file) != (size_t)size) { fclose(file); free(data); continue; }
        fclose(file);

        uint32_t file_masks[REGISTER_COUNT];
        for (int i = 0; i < REGISTER_COUNT; i++) file_masks[i] = 0xFFFFFFFFu;
        file_masks[R_EFLAGS] = 0xFFFF0000u | defined_flags_for(names[f]);
        long passed = 0, failed = 0, skipped = 0, faults = 0;
        int shown = 0;
        for (uint32_t at = 0; at + 8 <= (uint32_t)size; at += 8 + le32(data + at + 4)) {
            const chunk_t chunk = { data + at + 8, le32(data + at + 4) };
            if (!memcmp(data + at, "RMSK", 4) || !memcmp(data + at, "RM32", 4)) {
                const uint32_t undefined = file_masks[R_EFLAGS];
                read_registers(chunk, !memcmp(data + at, "RM32", 4), file_masks);
                file_masks[R_EFLAGS] &= undefined;
            }
            if (memcmp(data + at, "TEST", 4)) continue;
            if (limit >= 0 && passed + failed >= limit) break;
            const int result = is_revoked(chunk) ? -1 : run_test(chunk, file_masks);
            if (result > 0) passed++;
            else if (result < 0) skipped++;
            else {
                chunk_t excp;
                failed++;
                faults += find_chunk(chunk.data + 4, chunk.length - 4, "EXCP", &excp);
                if (shown++ < verbose || getenv("SST_ALL")) {
                    chunk_t name;
                    find_chunk(chunk.data + 4, chunk.length - 4, "NAME", &name);
                    printf("  %s #%u \"%.*s\": %s\n", names[f], le32(chunk.data), (int)le32(name.data),
                           (const char *)name.data + 4, failure);
                }
            }
        }
        free(data);
        if (failed || verbose)
            printf("%-14s %6ld passed %6ld failed, %ld of them where the 386 has an exception; %ld skipped\n",
                   names[f], passed, failed, faults, skipped);
        total_passed += passed; total_failed += failed; total_skipped += skipped; total_faults += faults;
        clean += failed == 0;
    }
#ifdef FAST16_COUNT
    if (fast) printf("%lu instructions were run by the fast interpreters themselves\n", fast16_retired);
#endif
    printf("TOTAL (%s): %ld passed, %ld failed, %ld of them where the 386 has an exception; %ld skipped; %d of %d files without a failure\n",
           fast ? "fast interpreters" : "XRIP", total_passed, total_failed, total_faults, total_skipped, clean, name_count);
    return total_failed != 0;
}
