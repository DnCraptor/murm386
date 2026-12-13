#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef ELF2EZ_HOST
#include "elf2ez_host.h"
#else
#include "dos.h"
#include "dos-api.h"
#include "dos_api_version.h"
#include "fcntl.h"
#include "io.h"
#include "native_process.h"
#endif
#include "ez_reloc.h"

#ifndef ELF2EZ_HOST
/* The .com build is a legacy ET_REL application, without __ez_start.
 * Both the static EZ descriptor and the legacy ELF hook must request the
 * same stack; the latter is what the ordinary ELF loader actually reads. */
#define ELF2EZ_NATIVE_STACK_SIZE (16u * 1024u)
const native_ez_process_requirements __native_ez_process_requirements = {
    ELF2EZ_NATIVE_STACK_SIZE, 0, DOS_API_VERSION
};

static native_dos_process_requirements elf2ez_requirements = {
    .struct_size = sizeof(native_dos_process_requirements),
    .native_stack_size = ELF2EZ_NATIVE_STACK_SIZE,
};

native_dos_process_requirements *__native_dos_process_requirements(void)
{
    return &elf2ez_requirements;
}
#endif

#define ELF2EZ_OUTPUT_NAME_MAX 260u
#define ELF2EZ_READ_CHUNK 32256u
#define ELF2EZ_PROGRESS_RELOCS 32u

#define ELF32_MAGIC             0x464c457fu
#define ELFCLASS32              1u
#define ELFDATA2LSB             1u
#define EV_CURRENT              1u
#define ET_REL                  1u
#define EM_ARM                  40u
#define EF_ARM_ABI_FLOAT_HARD   0x00000400u
#define SHN_UNDEF               0u
#define SHN_ABS                 0xfff1u
#define SHT_SYMTAB              2u
#define SHT_STRTAB              3u
#define SHT_NOBITS              8u
#define SHT_REL                 9u
#define SHT_INIT_ARRAY          14u
#define SHT_FINI_ARRAY          15u
#define SHT_PREINIT_ARRAY       16u
#define SHF_WRITE               0x1u
#define SHF_ALLOC               0x2u
#define SHF_EXECINSTR           0x4u
#define STB_GLOBAL              1u
#define STB_WEAK                2u
#define STT_OBJECT              1u
#define STT_FUNC                2u
#define R_ARM_NONE              0u
#define R_ARM_ABS32             2u
#define R_ARM_REL32             3u
#define R_ARM_THM_PC22          10u
#define R_ARM_THM_JUMP24        30u
#define R_ARM_TARGET1           38u
#define R_ARM_PREL31            42u
#define R_ARM_THM_MOVW_ABS_NC   47u
#define R_ARM_THM_MOVT_ABS      48u
#define R_ARM_THM_PC11          102u

#define ELF_SEC_UNSEEN          0u
#define ELF_SEC_LOADING         1u
#define ELF_SEC_LOADED          2u
#define ELF_NO_SYMBOL           0xffffffffu

#define ELF_STARTUP_NONE        0u
#define ELF_STARTUP_PREINIT     1u
#define ELF_STARTUP_INIT        2u
#define ELF_STARTUP_FINI        3u

#pragma pack(push, 1)
typedef struct {
    uint32_t magic;
    uint8_t elf_class;
    uint8_t data;
    uint8_t ident_version;
    uint8_t abi;
    uint8_t abi_version;
    uint8_t pad[7];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint32_t entry;
    uint32_t phoff;
    uint32_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
} elf32_ehdr;

typedef struct {
    uint32_t name;
    uint32_t type;
    uint32_t flags;
    uint32_t addr;
    uint32_t offset;
    uint32_t size;
    uint32_t link;
    uint32_t info;
    uint32_t addralign;
    uint32_t entsize;
} elf32_shdr;

typedef struct {
    uint32_t name;
    uint32_t value;
    uint32_t size;
    uint8_t info;
    uint8_t other;
    uint16_t shndx;
} elf32_sym;

typedef struct {
    uint32_t offset;
    uint32_t info;
} elf32_rel;

typedef struct {
    uint32_t offset;
    uint32_t size;
    uint8_t state;
    uint8_t startup_kind;
    uint8_t startup_plain;
    uint8_t reserved;
} elf_sec_state;

typedef struct {
    elf32_ehdr eh;
    elf32_shdr symtab;
    elf32_shdr strtab;
    elf32_shdr shstrtab;
    uint32_t cursor;
    uint32_t image_store_addr;
    uint32_t preinit_array_rva;
    uint32_t preinit_array_count;
    uint32_t init_array_rva;
    uint32_t init_array_count;
    uint32_t fini_array_rva;
    uint32_t fini_array_count;
    uint32_t relocation_progress;
    uint8_t thumb2;
    uint32_t reloc_store_addr;
    uint32_t ez_reloc_count;
    uint32_t flash_size;
    uint32_t ram_alignment;
    uint16_t shnum;
    uint16_t symtab_index;
} elf_load_meta;

typedef struct {
    uint32_t value;
    uint8_t rebase;
    uint8_t ram;
} elf_symbol_ref;
#pragma pack(pop)

typedef struct {
    uint16_t segment;
    uint16_t paragraphs;
    uint8_t *ptr;
    uint32_t size;
} dos_block;

static int make_output_name(const char *input, char *output, unsigned output_size)
{
    const char *name;
    const char *dot = NULL;
    const char *p;
    unsigned prefix_len;

    if (input == NULL || input[0] == '\0' || output == NULL || output_size == 0)
        return 0;

    name = input;
    for (p = input; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            name = p + 1;
            dot = NULL;
        } else if (*p == '.') {
            dot = p;
        }
    }

    if (dot == name)
        dot = NULL;

    prefix_len = (unsigned)((dot != NULL ? dot : p) - input);
    if (prefix_len + sizeof(".exe") > output_size)
        return 0;

    memcpy(output, input, prefix_len);
    memcpy(output + prefix_len, ".exe", sizeof(".exe"));
    return 1;
}

static int is_yes_option(const char *arg)
{
    return arg != NULL && arg[0] == '/' &&
           (arg[1] == 'y' || arg[1] == 'Y') && arg[2] == '\0';
}

static int confirm_overwrite(const char *filename)
{
    int c;
    int tail;

    printf("Overwrite file: %s? (Y/N) ", filename);
    c = getchar();

    do {
        tail = getchar();
    } while (tail >= 0 && tail != '\n');

    putchar('\n');
    return c == 'y' || c == 'Y';
}

static uint32_t align_up(uint32_t v, uint32_t a)
{
    uint32_t rem;
    uint32_t add;

    if (a <= 1u)
        return v;
    rem = v % a;
    if (rem == 0u)
        return v;
    add = a - rem;
    if (v > UINT32_MAX - add)
        return UINT32_MAX;
    return v + add;
}

static int read_exact_at(int fd, uint32_t offset, void *dst, uint32_t size)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t done = 0;

    if (offset > INT32_MAX || lseek(fd, (int32_t)offset, SEEK_SET) < 0)
        return -1;

    while (done < size) {
        unsigned chunk = (unsigned)(size - done);
        int got;

        if (chunk > ELF2EZ_READ_CHUNK)
            chunk = ELF2EZ_READ_CHUNK;
        got = read(fd, p + done, chunk);
        if (got <= 0)
            return -1;
        done += (uint32_t)got;
    }
    return 0;
}

#ifdef ELF2EZ_HOST
/*
 * Host build: the DOS "largest free block" has no meaning, so simply reserve a
 * generous heap buffer with the standard allocator. RP2040/EZ images are far
 * smaller than this, and the work-block capacity checks still guard the size.
 */
#ifndef ELF2EZ_HOST_WORK_BLOCK
#define ELF2EZ_HOST_WORK_BLOCK (64u * 1024u * 1024u)
#endif

static int alloc_largest_block(dos_block *block)
{
    uint32_t size = ELF2EZ_HOST_WORK_BLOCK;

    memset(block, 0, sizeof(*block));
    block->ptr = (uint8_t *)malloc(size);
    while (block->ptr == NULL && size >= (1u << 20)) {
        size >>= 1;
        block->ptr = (uint8_t *)malloc(size);
    }
    if (block->ptr == NULL)
        return -1;

    block->size = size;
    return 0;
}

static void free_dos_block(dos_block *block)
{
    free(block->ptr);
    memset(block, 0, sizeof(*block));
}
#else
static int alloc_largest_block(dos_block *block)
{
    const size_t size = malloc_largest_block();
    memset(block, 0, sizeof(*block));
    if (!size || !(block->ptr = malloc(size)))
        return -1;
    block->size = size;
    return 0;
}

static void free_dos_block(dos_block *block)
{
    free(block->ptr);
}
#endif

static elf_sec_state *elf_states(elf_load_meta *meta)
{
    return (elf_sec_state *)(meta + 1);
}

static uint32_t elf_section_table_offset(uint16_t shnum)
{
    return align_up(sizeof(elf_load_meta) + (uint32_t)shnum * sizeof(elf_sec_state), 4u);
}

static int read_shdr(const elf_load_meta *meta, uint16_t sec_num, elf32_shdr *sh)
{
    if (sec_num >= meta->shnum)
        return -1;

    const uint8_t *table = (const uint8_t *)meta + elf_section_table_offset(meta->shnum);
    memcpy(sh, table + (uint32_t)sec_num * sizeof(*sh), sizeof(*sh));
    return 0;
}

static int ensure_capacity(const elf_load_meta *meta, uint32_t end_off)
{
    uint32_t image_end;

    if (meta->image_store_addr > UINT32_MAX - end_off)
        return -1;
    image_end = meta->image_store_addr + end_off;
    return image_end <= meta->reloc_store_addr ? 0 : -1;
}

static int emit_ez_reloc_ex(elf_load_meta *meta, uint32_t rva, uint8_t type,
                            uint16_t extra, uint8_t flags)
{
    uint32_t image_end;
    uint32_t reloc_addr;
    struct ez_reloc *rel;

    if (meta->image_store_addr > UINT32_MAX - meta->cursor)
        return -1;
    image_end = meta->image_store_addr + meta->cursor;
    if (meta->reloc_store_addr < sizeof(struct ez_reloc))
        return -1;
    reloc_addr = meta->reloc_store_addr - sizeof(struct ez_reloc);
    if (reloc_addr < image_end)
        return -1;

    meta->reloc_store_addr = reloc_addr;
#ifdef ELF2EZ_HOST
    rel = (struct ez_reloc *)((uint8_t *)meta + reloc_addr);
#else
    rel = (struct ez_reloc *)(uintptr_t)reloc_addr;
#endif
    ++meta->ez_reloc_count;
    rel->rva = rva;
    rel->type = type;
    rel->reserved[0] = (uint8_t)extra;
    rel->reserved[1] = (uint8_t)(extra >> 8);
    rel->reserved[2] = flags;
    return 0;
}

static int emit_ez_reloc(elf_load_meta *meta, uint32_t rva, uint8_t type)
{
    return emit_ez_reloc_ex(meta, rva, type, 0, 0);
}

static int read_section(int fd, uint8_t *base, uint32_t dst_off,
                        uint32_t file_off, uint32_t size)
{
    return read_exact_at(fd, file_off, base + dst_off, size);
}

static int resolve_thm_branch(uint8_t *p, uint32_t place, uint32_t symbol, int jump)
{
    const uint16_t a = ez_read16(p), b = ez_read16(p + 2);
    const uint32_t opcode = jump ? 0x9000u : 0xd000u;
    if ((a & 0xf800u) != 0xf000u || (b & 0xd000u) != opcode)
        return -1;

    uint32_t sign = (a >> 10) & 1u;
    uint32_t value = (sign << 24) | (((~(b >> 13) ^ sign) & 1u) << 23) |
                     (((~(b >> 11) ^ sign) & 1u) << 22) |
                     ((uint32_t)(a & 1023u) << 12) | ((uint32_t)(b & 2047u) << 1);
    int32_t addend = (int32_t)(value << 7) >> 7;
    int64_t delta = (int64_t)(symbol & ~1u) + addend - place;
    if (delta < -(1L << 24) || delta >= (1L << 24))
        return -1;

    value = (uint32_t)delta;
    sign = (value >> 24) & 1u;
    ez_write16(p, (uint16_t)(0xf000u | (sign << 10) | ((value >> 12) & 1023u)));
    ez_write16(p + 2, (uint16_t)(opcode | (((~(value >> 23) ^ sign) & 1u) << 13) |
                               (((~(value >> 22) ^ sign) & 1u) << 11) | ((value >> 1) & 2047u)));
    return 0;
}

static int find_tables(elf_load_meta *meta)
{
    uint16_t i;

    if (meta->eh.shstrndx == SHN_UNDEF || meta->eh.shstrndx >= meta->eh.shnum)
        return -1;
    if (read_shdr(meta, meta->eh.shstrndx, &meta->shstrtab) != 0 ||
        meta->shstrtab.type != SHT_STRTAB)
        return -1;

    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;
        if (read_shdr(meta, i, &sh) != 0)
            return -1;
        if (sh.type != SHT_SYMTAB)
            continue;
        if (sh.link >= meta->eh.shnum)
            return -1;
        if (read_shdr(meta, (uint16_t)sh.link, &meta->strtab) != 0 ||
            meta->strtab.type != SHT_STRTAB)
            return -1;
        meta->symtab = sh;
        meta->symtab_index = i;
        return 0;
    }
    return -1;
}

static int read_symbol(int fd, const elf_load_meta *meta, uint32_t sym_index,
                       elf32_sym *sym)
{
    uint32_t entsize = meta->symtab.entsize ? meta->symtab.entsize : sizeof(*sym);

    if (entsize < sizeof(*sym) || sym_index >= meta->symtab.size / entsize)
        return -1;
    return read_exact_at(fd, meta->symtab.offset + sym_index * entsize,
                         sym, sizeof(*sym));
}

static int read_name(int fd, uint32_t table_off, uint32_t table_size,
                     uint32_t name_off, char *buf, unsigned buf_size)
{
    uint32_t remain;
    unsigned read_len;
    char *nul;

    if (buf == NULL || buf_size < 2 || name_off >= table_size)
        return 0;
    remain = table_size - name_off;
    read_len = remain < (uint32_t)(buf_size - 1) ? (unsigned)remain : buf_size - 1;
    if (read_len == 0)
        return 0;
    if (read_exact_at(fd, table_off + name_off, buf, read_len) != 0)
        return 0;
    nul = (char *)memchr(buf, '\0', read_len);
    if (nul == buf)
        return 0;
    if (nul == NULL)
        buf[read_len] = '\0';
    return 1;
}

static int symbol_name(int fd, const elf_load_meta *meta,
                       const elf32_sym *sym, char *buf, unsigned buf_size)
{
    return read_name(fd, meta->strtab.offset, meta->strtab.size,
                     sym->name, buf, buf_size);
}

static int section_name(int fd, const elf_load_meta *meta,
                        const elf32_shdr *sh, char *buf, unsigned buf_size)
{
    return read_name(fd, meta->shstrtab.offset, meta->shstrtab.size,
                     sh->name, buf, buf_size);
}

static uint8_t startup_kind(const char *name, uint32_t type, uint8_t *is_plain)
{
    const char *base;
    uint8_t kind;
    size_t n;

    if (type == SHT_PREINIT_ARRAY) {
        base = ".preinit_array";
        kind = ELF_STARTUP_PREINIT;
    } else if (type == SHT_INIT_ARRAY) {
        base = ".init_array";
        kind = ELF_STARTUP_INIT;
    } else if (type == SHT_FINI_ARRAY) {
        base = ".fini_array";
        kind = ELF_STARTUP_FINI;
    } else {
        return ELF_STARTUP_NONE;
    }

    n = strlen(base);
    if (strcmp(name, base) == 0) {
        *is_plain = 1;
        return kind;
    }
    if (strncmp(name, base, n) == 0 && name[n] == '.') {
        *is_plain = 0;
        return kind;
    }
    return ELF_STARTUP_NONE;
}

static int load_section(int fd, uint8_t *base, elf_load_meta *meta,
                        uint16_t sec_num, uint32_t *sec_addr);

static int discover_startup_sections(int fd, uint8_t *base, elf_load_meta *meta)
{
    elf_sec_state *states = elf_states(meta);
    uint16_t i;

    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;
        char name[64];
        uint8_t plain = 0;
        uint8_t kind;
        uint32_t sec_addr;

        if (read_shdr(meta, i, &sh) != 0)
            return -1;
        if ((sh.flags & SHF_ALLOC) == 0)
            continue;
        if (sh.type != SHT_PREINIT_ARRAY && sh.type != SHT_INIT_ARRAY &&
            sh.type != SHT_FINI_ARRAY)
            continue;
        if (!section_name(fd, meta, &sh, name, sizeof(name)))
            return -1;
        kind = startup_kind(name, sh.type, &plain);
        if (kind == ELF_STARTUP_NONE)
            continue;
        if ((sh.size & 3u) != 0)
            return -1;

        states[i].startup_kind = kind;
        states[i].startup_plain = plain;
        states[i].size = sh.size;
        if (load_section(fd, base, meta, i, &sec_addr) != 0)
            return -1;
    }
    return 0;
}

static int startup_section_less(int fd, const elf_load_meta *meta,
                                uint16_t lhs, uint16_t rhs)
{
    elf32_shdr lsh, rsh;
    char lname[64], rname[64];
    int cmp;

    if (rhs == 0xffffu)
        return 1;
    if (read_shdr(meta, lhs, &lsh) != 0 ||
        read_shdr(meta, rhs, &rsh) != 0)
        return lhs < rhs;
    if (!section_name(fd, meta, &lsh, lname, sizeof(lname)) ||
        !section_name(fd, meta, &rsh, rname, sizeof(rname)))
        return lhs < rhs;
    cmp = strcmp(lname, rname);
    return cmp < 0 || (cmp == 0 && lhs < rhs);
}

static int startup_section_after(int fd, const elf_load_meta *meta,
                                 uint16_t candidate, uint16_t previous)
{
    if (previous == 0xffffu)
        return 1;
    return startup_section_less(fd, meta, previous, candidate);
}

static int copy_startup_kind(int fd, uint8_t *base, elf_load_meta *meta,
                             uint8_t kind, uint32_t dst_off,
                             uint32_t *entry_count)
{
    elf_sec_state *states = elf_states(meta);
    uint32_t count = 0;
    uint8_t plain_pass;

    for (plain_pass = 0; plain_pass <= 1; ++plain_pass) {
        uint16_t previous = 0xffffu;
        for (;;) {
            uint16_t best = 0xffffu;
            uint16_t i;
            for (i = 0; i < meta->eh.shnum; ++i) {
                if (states[i].startup_kind != kind ||
                    states[i].startup_plain != plain_pass ||
                    !startup_section_after(fd, meta, i, previous))
                    continue;
                if (startup_section_less(fd, meta, i, best))
                    best = i;
            }
            if (best == 0xffffu)
                break;
            if (states[best].size != 0) {
                memcpy(base + dst_off + count * sizeof(uint32_t),
                       base + states[best].offset, states[best].size);
                count += states[best].size / sizeof(uint32_t);
            }
            previous = best;
        }
    }
    *entry_count = count;
    return 0;
}

static int build_startup_arrays(int fd, uint8_t *base, elf_load_meta *meta)
{
    elf_sec_state *states = elf_states(meta);
    uint32_t pre_count = 0, init_count = 0, fini_count = 0;
    uint32_t total_entries, bytes, off;
    uint32_t i;

    if (discover_startup_sections(fd, base, meta) != 0)
        return -1;

    for (i = 0; i < meta->eh.shnum; ++i) {
        uint32_t n = states[i].size / sizeof(uint32_t);
        if (states[i].startup_kind == ELF_STARTUP_PREINIT)
            pre_count += n;
        else if (states[i].startup_kind == ELF_STARTUP_INIT)
            init_count += n;
        else if (states[i].startup_kind == ELF_STARTUP_FINI)
            fini_count += n;
    }

    total_entries = pre_count + init_count + fini_count;
    if (total_entries > UINT32_MAX / sizeof(uint32_t))
        return -1;
    bytes = total_entries * sizeof(uint32_t);
    off = align_up(meta->cursor, sizeof(uint32_t));
    if (off == UINT32_MAX || off > UINT32_MAX - bytes ||
        ensure_capacity(meta, off + bytes) != 0)
        return -1;

    meta->preinit_array_rva = EZ_IMAGE_RVA + off;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_PREINIT, off,
                          &meta->preinit_array_count) != 0)
        return -1;
    for (i = 0; i < meta->preinit_array_count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }
    off += meta->preinit_array_count * sizeof(uint32_t);

    meta->init_array_rva = EZ_IMAGE_RVA + off;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_INIT, off,
                          &meta->init_array_count) != 0)
        return -1;
    for (i = 0; i < meta->init_array_count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }
    off += meta->init_array_count * sizeof(uint32_t);

    meta->fini_array_rva = EZ_IMAGE_RVA + off;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_FINI, off,
                          &meta->fini_array_count) != 0)
        return -1;
    for (i = 0; i < meta->fini_array_count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }
    off += meta->fini_array_count * sizeof(uint32_t);
    meta->cursor = off;
    return 0;
}

static int synthetic_symbol(const elf_load_meta *meta, const char *name,
                            elf_symbol_ref *ref)
{
    uint32_t start;
    uint32_t count;

    if (strcmp(name, "__ez_preinit_array_start") == 0) {
        ref->value = meta->preinit_array_rva;
        ref->rebase = 1;
        return 1;
    }
    if (strcmp(name, "__ez_preinit_array_end") == 0) {
        start = meta->preinit_array_rva;
        count = meta->preinit_array_count;
    } else if (strcmp(name, "__ez_init_array_start") == 0) {
        ref->value = meta->init_array_rva;
        ref->rebase = 1;
        return 1;
    } else if (strcmp(name, "__ez_init_array_end") == 0) {
        start = meta->init_array_rva;
        count = meta->init_array_count;
    } else if (strcmp(name, "__ez_fini_array_start") == 0) {
        ref->value = meta->fini_array_rva;
        ref->rebase = 1;
        return 1;
    } else if (strcmp(name, "__ez_fini_array_end") == 0) {
        start = meta->fini_array_rva;
        count = meta->fini_array_count;
    } else {
        return 0;
    }

    ref->value = start + count * sizeof(uint32_t);
    ref->rebase = 1;
    return 1;
}

static int symbol_ref(int fd, uint8_t *base, elf_load_meta *meta,
                      uint32_t sym_index, elf_symbol_ref *ref)
{
    elf32_sym sym;
    elf32_shdr sec;
    uint32_t sec_rva;
    uint8_t bind;

    if (read_symbol(fd, meta, sym_index, &sym) != 0)
        return -1;
    ref->ram = 0;
    bind = sym.info >> 4;

    if (sym.shndx == SHN_UNDEF) {
        char name[64];

        if (bind == STB_WEAK) {
            ref->value = 0;
            ref->rebase = 0;
            return 0;
        }
        if (symbol_name(fd, meta, &sym, name, sizeof(name)) &&
            synthetic_symbol(meta, name, ref))
            return 0;

        if (symbol_name(fd, meta, &sym, name, sizeof(name)))
            printf("ELF: undefined symbol: %s\n", name);
        else
            printf("ELF: undefined symbol #%lu\n", (unsigned long)sym_index);
        return -1;
    }

    if (sym.shndx == SHN_ABS) {
        ref->value = sym.value;
        ref->rebase = 0;
        return 0;
    }
    if (sym.shndx >= meta->eh.shnum)
        return -1;
    if (read_shdr(meta, sym.shndx, &sec) != 0 || sym.value > sec.size)
        return -1;
    if (load_section(fd, base, meta, sym.shndx, &sec_rva) != 0)
        return -1;

    ref->value = sec_rva + sym.value;
    ref->rebase = 1;
    ref->ram = meta->flash_size && (sec.type == SHT_NOBITS || (sec.flags & SHF_WRITE));
    return 0;
}

static void print_relocation_symbol_error(int fd, const elf_load_meta *meta,
                                          uint32_t sym_index, uint8_t type,
                                          uint16_t sec_num, uint32_t offset,
                                          const char *reason)
{
    elf32_sym sym;
    char name[64];

    if (read_symbol(fd, meta, sym_index, &sym) == 0 &&
        symbol_name(fd, meta, &sym, name, sizeof(name))) {
        printf("\nELF: %s: %s (relocation type %u, section %u, offset %lu)\n",
               reason, name, (unsigned)type, (unsigned)sec_num,
               (unsigned long)offset);
    } else {
        printf("\nELF: %s: symbol #%lu (relocation type %u, section %u, "
               "offset %lu)\n",
               reason, (unsigned long)sym_index, (unsigned)type,
               (unsigned)sec_num, (unsigned long)offset);
    }
}

static int apply_section_relocations(int fd, uint8_t *base,
                                     elf_load_meta *meta, uint16_t sec_num,
                                     const elf32_shdr *target,
                                     uint32_t target_off)
{
    uint16_t i;

    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr relsec, symtab;
        uint32_t j, rel_entsize;

        if (read_shdr(meta, i, &relsec) != 0)
            return -1;
        if (relsec.type != SHT_REL || relsec.info != sec_num)
            continue;
        if (relsec.link >= meta->eh.shnum || relsec.link != meta->symtab_index)
            return -1;
        if (read_shdr(meta, (uint16_t)relsec.link, &symtab) != 0 ||
            symtab.type != SHT_SYMTAB)
            return -1;

        rel_entsize = relsec.entsize ? relsec.entsize : sizeof(elf32_rel);
        if (rel_entsize < sizeof(elf32_rel))
            return -1;

        for (j = 0; j < relsec.size / rel_entsize; ++j) {
            elf32_rel rel;
            elf_symbol_ref sym;
            uint32_t sym_index;
            uint8_t type;
            uint8_t *place;
            uint32_t place_rva;

            if (read_exact_at(fd, relsec.offset + j * rel_entsize,
                              &rel, sizeof(rel)) != 0)
                return -1;
            sym_index = rel.info >> 8;
            type = (uint8_t)(rel.info & 0xffu);
            if (type == R_ARM_NONE)
                continue;
            const unsigned width = type == R_ARM_THM_PC11 ? 2u : 4u;
            if (rel.offset > target->size || target->size - rel.offset < width)
                return -1;

            if (symbol_ref(fd, base, meta, sym_index, &sym) != 0)
                return -1;

            place = base + target_off + rel.offset;
            place_rva = EZ_IMAGE_RVA + target_off + rel.offset;

            if (++meta->relocation_progress >= ELF2EZ_PROGRESS_RELOCS) {
                meta->relocation_progress = 0;
                putchar('.');
            }

            switch (type) {
                case R_ARM_ABS32:
                case R_ARM_TARGET1:
                    ez_write32(place, ez_read32(place) + sym.value);
                    if (sym.rebase &&
                        emit_ez_reloc_ex(meta, place_rva, EZ_RELOC_ABS32, 0,
                            sym.ram ? EZ_XIP_RELOC_RAM : 0) != 0)
                        return -1;
                    break;

                case R_ARM_REL32:
                case R_ARM_PREL31: {
                    const uint32_t word = ez_read32(place);
                    if (!sym.rebase)
                        goto bad_relocation;
                    if (meta->flash_size &&
                        (place_rva - EZ_IMAGE_RVA >= meta->flash_size) != sym.ram) {
                        const int32_t addend = type == R_ARM_PREL31
                                             ? (int32_t)(word << 1) >> 1 : (int32_t)word;
                        uint8_t flags = sym.ram ? EZ_XIP_RELOC_RAM : 0;
                        if (type == R_ARM_PREL31 && (word >> 31))
                            flags |= EZ_XIP_RELOC_BIT31;
                        ez_write32(place, sym.value + (uint32_t)addend);
                        if (emit_ez_reloc_ex(meta, place_rva,
                                type == R_ARM_REL32 ? EZ_RELOC_REL32 : EZ_RELOC_PREL31,
                                0, flags) != 0)
                            return -1;
                        break;
                    }
                    if (type == R_ARM_REL32) {
                        ez_write32(place, word + sym.value - place_rva);
                    } else {
                        const int32_t addend = (int32_t)(word << 1) >> 1;
                        const int64_t value = (int64_t)sym.value + addend - place_rva;
                        if (value < -(1ll << 30) || value >= (1ll << 30))
                            goto bad_relocation;
                        ez_write32(place, (word & 0x80000000u) | ((uint32_t)value & 0x7fffffffu));
                    }
                    break;
                }

                case R_ARM_THM_PC22:
                case R_ARM_THM_JUMP24:
                    if (!sym.rebase || sym.ram || (place_rva & 1u) ||
                        resolve_thm_branch(place, place_rva, sym.value,
                                           type == R_ARM_THM_JUMP24) != 0)
                        goto bad_relocation;
                    if (type == R_ARM_THM_JUMP24)
                        meta->thumb2 = 1;
                    break;

                case R_ARM_THM_PC11: {
                    const uint16_t op = ez_read16(place);
                    const int32_t addend = (int32_t)((uint32_t)(op & 0x07ffu) << 21) >> 20;
                    const int64_t delta = (int64_t)(sym.value & ~1u) + addend - place_rva;
                    if (!sym.rebase || sym.ram || (place_rva & 1u) || (op & 0xf800u) != 0xe000u ||
                        delta < -2048 || delta > 2046)
                        goto bad_relocation;
                    ez_write16(place, (uint16_t)(0xe000u | (((uint32_t)delta >> 1) & 0x07ffu)));
                    break;
                }

                case R_ARM_THM_MOVW_ABS_NC:
                case R_ARM_THM_MOVT_ABS: {
                    const int high = type == R_ARM_THM_MOVT_ABS;
                    if ((place_rva & 1u) ||
                        (ez_read16(place) & 0xfbf0u) != (high ? 0xf2c0u : 0xf240u))
                        goto bad_relocation;
                    const int32_t addend = (int16_t)ez_thumb_mov_get(place);
                    const uint32_t value = sym.value + (uint32_t)addend;
                    ez_thumb_mov_set(place, (uint16_t)(high ? value >> 16 : value));
                    if (sym.rebase && emit_ez_reloc_ex(meta, place_rva,
                            high ? EZ_RELOC_THM_MOVT_ABS : EZ_RELOC_THM_MOVW_ABS_NC,
                            high ? (uint16_t)value : 0,
                            sym.ram ? EZ_XIP_RELOC_RAM : 0) != 0)
                        return -1;
                    meta->thumb2 = 1;
                    break;
                }

                default:
                bad_relocation:
                    print_relocation_symbol_error(fd, meta, sym_index, type,
                                                  sec_num, rel.offset,
                                                  "unsupported or invalid relocation");
                    return -1;
            }
        }
    }
    return 0;
}

static int load_section(int fd, uint8_t *base, elf_load_meta *meta,
                        uint16_t sec_num, uint32_t *sec_addr)
{
    elf_sec_state *states = elf_states(meta);
    elf_sec_state *state;
    elf32_shdr sh;
    uint32_t off;

    if (sec_num >= meta->shnum)
        return -1;
    state = &states[sec_num];
    if (state->state == ELF_SEC_LOADING || state->state == ELF_SEC_LOADED) {
        *sec_addr = EZ_IMAGE_RVA + state->offset;
        return 0;
    }

    if (read_shdr(meta, sec_num, &sh) != 0)
        return -1;
    off = align_up(meta->cursor, sh.addralign);
    if (off == UINT32_MAX || off > UINT32_MAX - sh.size ||
        ensure_capacity(meta, off + sh.size) != 0)
        return -1;

    state->offset = off;
    state->size = sh.size;
    state->state = ELF_SEC_LOADING;
    meta->cursor = off + sh.size;

    if (sh.size != 0) {
        if (sh.type == SHT_NOBITS)
            memset(base + off, 0, sh.size);
        else if (read_section(fd, base, off, sh.offset, sh.size) != 0)
            return -1;
    }

    *sec_addr = EZ_IMAGE_RVA + off;
    if (apply_section_relocations(fd, base, meta, sec_num, &sh, off) != 0)
        return -1;
    state->state = ELF_SEC_LOADED;
    putchar('s');
    return 0;
}


static int startup_layout_from_states(elf_load_meta *meta, uint32_t off,
                                      uint32_t *end_off)
{
    elf_sec_state *states = elf_states(meta);
    uint32_t pre_count = 0;
    uint32_t init_count = 0;
    uint32_t fini_count = 0;
    uint32_t total;
    uint32_t i;

    off = align_up(off, sizeof(uint32_t));
    if (off == UINT32_MAX)
        return -1;

    for (i = 0; i < meta->eh.shnum; ++i) {
        uint32_t n;

        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if ((states[i].size & 3u) != 0 &&
            states[i].startup_kind != ELF_STARTUP_NONE)
            return -1;

        n = states[i].size / sizeof(uint32_t);
        if (states[i].startup_kind == ELF_STARTUP_PREINIT)
            pre_count += n;
        else if (states[i].startup_kind == ELF_STARTUP_INIT)
            init_count += n;
        else if (states[i].startup_kind == ELF_STARTUP_FINI)
            fini_count += n;
    }

    total = pre_count + init_count;
    if (total < pre_count || total > UINT32_MAX - fini_count)
        return -1;
    total += fini_count;
    if (off > UINT32_MAX - EZ_IMAGE_RVA ||
        total > (UINT32_MAX - EZ_IMAGE_RVA - off) / sizeof(uint32_t))
        return -1;
    if (total > UINT32_MAX / sizeof(uint32_t))
        return -1;

    meta->preinit_array_rva = EZ_IMAGE_RVA + off;
    meta->preinit_array_count = pre_count;
    off += pre_count * sizeof(uint32_t);

    meta->init_array_rva = EZ_IMAGE_RVA + off;
    meta->init_array_count = init_count;
    off += init_count * sizeof(uint32_t);

    meta->fini_array_rva = EZ_IMAGE_RVA + off;
    meta->fini_array_count = fini_count;
    off += fini_count * sizeof(uint32_t);

    *end_off = off;
    return 0;
}

static int emit_final_startup_arrays(int fd, uint8_t *base,
                                     elf_load_meta *meta)
{
    uint32_t off;
    uint32_t count;
    uint32_t i;

    off = meta->preinit_array_rva - EZ_IMAGE_RVA;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_PREINIT, off,
                          &count) != 0 ||
        count != meta->preinit_array_count)
        return -1;
    for (i = 0; i < count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }

    off = meta->init_array_rva - EZ_IMAGE_RVA;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_INIT, off,
                          &count) != 0 ||
        count != meta->init_array_count)
        return -1;
    for (i = 0; i < count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }

    off = meta->fini_array_rva - EZ_IMAGE_RVA;
    if (copy_startup_kind(fd, base, meta, ELF_STARTUP_FINI, off,
                          &count) != 0 ||
        count != meta->fini_array_count)
        return -1;
    for (i = 0; i < count; ++i) {
        uint32_t *entry = (uint32_t *)(base + off + i * sizeof(uint32_t));
        if (*entry != 0 && *entry != UINT32_MAX &&
            emit_ez_reloc(meta, EZ_IMAGE_RVA + off + i * sizeof(uint32_t),
                          EZ_RELOC_ABS32) != 0)
            return -1;
    }

    return 0;
}

/*
 * The discovery pass above lays sections out in dependency order, which can
 * interleave SHT_NOBITS with file-backed sections.  EZ v1 requires one
 * contiguous initialized prefix followed by a zero-only memory tail, so do a
 * second deterministic layout after the complete reachable graph is known:
 *
 *   file-backed ELF sections
 *   synthesized preinit/init/fini arrays
 *   SHT_NOBITS sections
 *
 * XIP places the read-only file-backed sections and synthesized arrays before
 * the writable sections. Both layouts then reapply all relocations using the
 * final RVAs and omit the zero-only tail from the file.
 */
static int layout_xip_prefix(elf_load_meta *meta, uint32_t *off)
{
    elf_sec_state *states = elf_states(meta);
    uint32_t ram_alignment = 4;
    for (uint16_t i = 0; i < meta->shnum; ++i) {
        elf32_shdr sh;
        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if (read_shdr(meta, i, &sh) != 0 || sh.addralign > EZ_XIP_MAX_ALIGNMENT ||
            (sh.addralign & (sh.addralign - 1u)) != 0)
            return -1;
        if (sh.type == SHT_NOBITS || (sh.flags & SHF_WRITE)) {
            if (sh.flags & SHF_EXECINSTR) {
                printf("\nELF: XIP cannot place a writable executable section\n");
                return -1;
            }
            if (sh.addralign > ram_alignment)
                ram_alignment = sh.addralign;
            continue;
        }
        *off = align_up(*off, sh.addralign);
        if (*off == UINT32_MAX || *off > UINT32_MAX - sh.size)
            return -1;
        states[i].offset = *off;
        *off += sh.size;
    }
    if (startup_layout_from_states(meta, *off, off) != 0)
        return -1;
    *off = align_up(*off, ram_alignment);
    if (*off == 0 || *off == UINT32_MAX)
        return -1;
    meta->flash_size = *off;
    meta->ram_alignment = ram_alignment;
    return 0;
}

static int finalize_image_layout(int fd, uint8_t *base, elf_load_meta *meta,
                                 uint32_t reloc_store_top,
                                 uint32_t *file_size, uint32_t *mem_size, int xip)
{
    elf_sec_state *states = elf_states(meta);
    uint32_t off = 0;
    uint32_t file_end;
    uint32_t memory_end;
    uint32_t i;

    if (xip && layout_xip_prefix(meta, &off) != 0)
        return -1;

    /* XIP already placed the read-only sections and startup arrays. */
    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;

        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if (read_shdr(meta, (uint16_t)i, &sh) != 0)
            return -1;
        if (sh.type == SHT_NOBITS || (xip && !(sh.flags & SHF_WRITE)))
            continue;

        off = align_up(off, sh.addralign);
        if (off == UINT32_MAX || off > UINT32_MAX - sh.size)
            return -1;
        states[i].offset = off;
        states[i].size = sh.size;
        off += sh.size;
    }

    /*
     * Reserve the synthesized startup arrays inside the initialized prefix.
     * Their concrete RVAs must be known before crt0 relocations are re-applied.
     */
    if (!xip && startup_layout_from_states(meta, off, &off) != 0)
        return -1;
    file_end = align_up(off, 4u);
    if (file_end == UINT32_MAX)
        return -1;

    /* Then place every reachable NOBITS section in the zero-only tail. */
    off = file_end;
    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;

        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if (read_shdr(meta, (uint16_t)i, &sh) != 0)
            return -1;
        if (sh.type != SHT_NOBITS)
            continue;

        off = align_up(off, sh.addralign);
        if (off == UINT32_MAX || off > UINT32_MAX - sh.size)
            return -1;
        states[i].offset = off;
        states[i].size = sh.size;
        off += sh.size;
    }

    memory_end = align_up(off, 4u);
    if (memory_end == UINT32_MAX)
        return -1;

    /*
     * Throw away relocation records from the discovery layout.  The final pass
     * emits a fresh table whose RVAs match the compacted image.
     */
    meta->cursor = memory_end;
    meta->reloc_store_addr = reloc_store_top;
    meta->ez_reloc_count = 0;
    meta->relocation_progress = 0;
    if (ensure_capacity(meta, memory_end) != 0)
        return -1;

    memset(base, 0, memory_end);

    /* Re-read file-backed data at its final offsets; NOBITS stays zero. */
    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;

        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if (read_shdr(meta, (uint16_t)i, &sh) != 0)
            return -1;
        if (sh.type != SHT_NOBITS && sh.size != 0 &&
            read_section(fd, base, states[i].offset, sh.offset, sh.size) != 0)
            return -1;
    }

    /*
     * Re-apply every relocation now that all final section RVAs are fixed.
     * symbol_ref() can only encounter already-loaded sections here because the
     * first pass recursively discovered the complete dependency graph.
     */
    for (i = 0; i < meta->eh.shnum; ++i) {
        elf32_shdr sh;

        if (states[i].state != ELF_SEC_LOADED)
            continue;
        if (read_shdr(meta, (uint16_t)i, &sh) != 0 ||
            apply_section_relocations(fd, base, meta, (uint16_t)i, &sh,
                                      states[i].offset) != 0)
            return -1;
    }

    /*
     * The source startup sections now contain their final relocated function
     * pointers.  Copy them into the contiguous synthesized arrays and emit the
     * corresponding load-base relocations.
     */
    if (emit_final_startup_arrays(fd, base, meta) != 0)
        return -1;

    *file_size = file_end;
    *mem_size = memory_end;
    return 0;
}

static int find_entry_symbol(int fd, elf_load_meta *meta, uint32_t *entry_idx)
{
    uint32_t count;
    uint32_t i;
    uint32_t entsize = meta->symtab.entsize ? meta->symtab.entsize
                                             : sizeof(elf32_sym);

    if (entsize < sizeof(elf32_sym))
        return -1;
    count = meta->symtab.size / entsize;
    *entry_idx = ELF_NO_SYMBOL;

    for (i = 0; i < count; ++i) {
        elf32_sym sym;
        char name[64];
        uint8_t bind, type;

        if (read_symbol(fd, meta, i, &sym) != 0)
            return -1;
        if ((i & 63u) == 63u)
            putchar('.');

        bind = sym.info >> 4;
        type = sym.info & 0x0fu;
        if (type != STT_FUNC || bind != STB_GLOBAL)
            continue;
        if (!symbol_name(fd, meta, &sym, name, sizeof(name)))
            continue;
        if (strcmp(name, "__ez_start") == 0) {
            *entry_idx = i;
            return 0;
        }
    }
    return 0;
}

static int read_named_data_symbol(int fd, const elf_load_meta *meta,
                                  const char *wanted, void *dst, uint32_t size)
{
    uint32_t entsize = meta->symtab.entsize ? meta->symtab.entsize
                                             : sizeof(elf32_sym);
    uint32_t count;
    uint32_t i;

    if (entsize < sizeof(elf32_sym))
        return -1;
    count = meta->symtab.size / entsize;

    for (i = 0; i < count; ++i) {
        elf32_sym sym;
        elf32_shdr sh;
        char name[64];
        uint8_t bind;
        uint8_t type;

        if (read_symbol(fd, meta, i, &sym) != 0)
            return -1;
        bind = sym.info >> 4;
        type = sym.info & 0x0fu;
        if ((bind != STB_GLOBAL && bind != STB_WEAK) || type != STT_OBJECT)
            continue;
        if (!symbol_name(fd, meta, &sym, name, sizeof(name)) ||
            strcmp(name, wanted) != 0)
            continue;
        if (sym.shndx == SHN_UNDEF)
            return 0;
        if (sym.shndx >= meta->eh.shnum ||
            read_shdr(meta, sym.shndx, &sh) != 0 ||
            sh.type == SHT_NOBITS || sym.value > sh.size ||
            size > sh.size - sym.value)
            return -1;
        return read_exact_at(fd, sh.offset + sym.value, dst, size) == 0 ? 1 : -1;
    }
    return 0;
}

static int write_exact(int fd, const void *src, uint32_t size)
{
    const uint8_t *p = (const uint8_t *)src;
    uint32_t done = 0;

    while (done < size) {
        unsigned chunk = (unsigned)(size - done);
        int written;

        if (chunk > ELF2EZ_READ_CHUNK)
            chunk = ELF2EZ_READ_CHUNK;
        written = write(fd, p + done, chunk);
        if (written <= 0)
            return -1;
        done += (uint32_t)written;
    }
    return 0;
}

/* Order by fixup site so the loader can stream one Flash sector at a time. */
static int sort_xip_relocs(struct ez_reloc *relocs, uint32_t count)
{
    for (uint32_t gap = count / 2; gap; gap /= 2) {
        for (uint32_t i = gap; i < count; ++i) {
            struct ez_reloc record = relocs[i];
            uint32_t j = i;
            for (; j >= gap && relocs[j - gap].rva > record.rva; j -= gap)
                relocs[j] = relocs[j - gap];
            relocs[j] = record;
        }
    }
    for (uint32_t i = 1; i < count; ++i)
        if (relocs[i].rva - relocs[i - 1].rva < 4)
            return -1;
    return 0;
}

#include "frank_convert.h"

static int convert_elf_to_ez(int input, int output, int thumb2, int xip)
{
    dos_block block;
    elf32_ehdr eh;
    elf_load_meta *meta;
    struct ez_file_header header;
    native_ez_process_requirements requirements;
    uint8_t *image;
    struct ez_reloc *relocs;
    uint32_t metadata_size;
    uint32_t image_store_off;
    uint32_t image_file_size;
    uint32_t image_mem_size;
    uint32_t reloc_store_top;
    uint32_t entry_idx;
    uint32_t paged_api = 0;
    elf_symbol_ref entry;
    int rc = -1;

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: reading header");
#endif
    if (read_exact_at(input, 0, &eh, sizeof(eh)) != 0) {
        printf("Bad ELF: cannot read header\n");
        return -1;
    }
    if (eh.magic != ELF32_MAGIC || eh.elf_class != ELFCLASS32 ||
        eh.data != ELFDATA2LSB || eh.ident_version != EV_CURRENT ||
        eh.version != EV_CURRENT || eh.abi != 0 || eh.type != ET_REL ||
        eh.machine != EM_ARM || (eh.flags & EF_ARM_ABI_FLOAT_HARD) != 0 ||
        eh.ehsize < sizeof(eh) || eh.shentsize != sizeof(elf32_shdr) ||
        eh.shnum == 0) {
        printf("Bad ELF: unsupported ARM ET_REL format\n");
        return -1;
    }

    const uint32_t table_off = elf_section_table_offset(eh.shnum);
    const uint32_t table_size = (uint32_t)eh.shnum * sizeof(elf32_shdr);
    if (eh.shoff > INT32_MAX || table_size > INT32_MAX - eh.shoff) {
        printf("Bad ELF: section table out of range\n");
        return -1;
    }
    metadata_size = table_off + table_size;

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: allocating work block");
#endif
    if (alloc_largest_block(&block) != 0) {
        printf("Unable to allocate ELF work block\n");
        return -1;
    }

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    printf("ELF2EZ: work block %lu bytes\n", (unsigned long)block.size);
#endif
    image_store_off = align_up(metadata_size, 4u);
    if (image_store_off == UINT32_MAX || image_store_off > block.size) {
        printf("ELF metadata does not fit work block\n");
        goto out;
    }

    meta = (elf_load_meta *)block.ptr;
    memset(meta, 0, metadata_size);
    image = block.ptr + image_store_off;

    meta->eh = eh;
    meta->shnum = eh.shnum;
    meta->cursor = 0;
    if (read_exact_at(input, eh.shoff, block.ptr + table_off, table_size) != 0) {
        printf("Bad ELF: cannot read section table\n");
        goto out;
    }
#ifdef ELF2EZ_HOST
    /*
     * On a 64-bit host a work-block pointer cannot survive truncation to the
     * uint32_t image_store_addr/reloc_store_addr fields. Store both as offsets
     * from the block base instead; the block base is meta itself, so every
     * consumer reconstructs the pointer as (uint8_t *)meta + offset. All the
     * range arithmetic on these fields is offset-vs-offset and stays correct.
     * On the 32-bit target these offsets are not used (see #else below).
     */
    meta->image_store_addr = image_store_off;
    meta->reloc_store_addr = block.size;
#else
    meta->image_store_addr = (uint32_t)(uintptr_t)image;
    meta->reloc_store_addr = (uint32_t)(uintptr_t)(block.ptr + block.size);
#endif
    reloc_store_top = meta->reloc_store_addr;

    if (find_tables(meta) != 0) {
        printf("Bad ELF: cannot find symbol/string tables\n");
        goto out;
    }

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: scanning entry symbols");
#endif

    /* A native CRT keeps the original EZ conversion path. An ELF with
     * a legacy main() and no CRT markers uses the Frank runtime adapter. */
    if (find_entry_symbol(input, meta, &entry_idx) != 0) {
        printf("Bad ELF: cannot scan entry symbols\n");
        goto out;
    }
    if (entry_idx == ELF_NO_SYMBOL) {
        if (xip) {
            printf("Frank ELF: --xip is not supported yet\n");
            goto out;
        }
#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
        puts("\nELF2EZ: Frank ELF");
#endif
        rc = convert_frank_elf(input, output, &block, meta, image);
        goto out;
    }

    if (read_named_data_symbol(input, meta, "__ez_paged_dos_api",
                               &paged_api, sizeof(paged_api)) < 0 ||
        (xip && paged_api != EZ_XIP_DOS_API_VERSION)) {
        printf("ELF: --xip requires the native DOS runtime built with NATIVE_DOS_EZ_XIP=ON\n");
        goto out;
    }

    memset(&requirements, 0, sizeof(requirements));
    {
        int req_rc = read_named_data_symbol(input, meta,
                                             "__native_ez_process_requirements",
                                             &requirements, sizeof(requirements));
        if (req_rc < 0) {
            printf("Bad ELF: invalid __native_ez_process_requirements\n");
            goto out;
        }
    }

    /*
     * Build the final contiguous startup arrays before loading crt0.  This
     * assigns concrete RVA values to the six __ez_*_array_start/end symbols
     * which crt0 deliberately leaves undefined in the ET_REL input.
     */
    if (build_startup_arrays(input, image, meta) != 0) {
        printf("\nBad ELF: cannot build startup arrays\n");
        goto out;
    }

    if (symbol_ref(input, image, meta, entry_idx, &entry) != 0 ||
        !entry.rebase) {
        printf("\nBad ELF: cannot load EZ entry dependencies\n");
        goto out;
    }

    if (finalize_image_layout(input, image, meta, reloc_store_top,
                              &image_file_size, &image_mem_size, xip) != 0) {
        printf("\nBad ELF: cannot finalize compact EZ image layout\n");
        goto out;
    }

    /*
     * __ez_start may have moved with its section during final compaction.
     * Resolve it again against the final state table before writing the header.
     */
    if (symbol_ref(input, image, meta, entry_idx, &entry) != 0 ||
        !entry.rebase || entry.ram) {
        printf("\nBad ELF: cannot resolve final EZ entry\n");
        goto out;
    }

    memset(&header, 0, sizeof(header));
    header.magic = EZ_MAGIC;
    header.version = EZ_FORMAT_VERSION;
    header.header_size = sizeof(header);
    header.flags = EZ_FLAG_THUMB | EZ_FLAG_SOFT_FLOAT |
                   (thumb2 || meta->thumb2 ? EZ_FLAG_THUMB2 : EZ_FLAG_ARMV6M);
    header.required_dos_api_version = requirements.required_dos_api_version;
    header.native_stack_size = requirements.native_stack_size;
    header.dos_stack_size = requirements.dos_stack_size;

    header.image_file_size = image_file_size;
    header.image_mem_size = image_mem_size;
    header.entry_rva = entry.value;
    header.reloc_offset = sizeof(header) + image_file_size;
    header.reloc_count = meta->ez_reloc_count;
    header.reloc_entry_size = sizeof(struct ez_reloc);
    if (paged_api > header.required_dos_api_version)
        header.required_dos_api_version = paged_api;
    if (xip) {
        header.flags |= EZ_FLAG_XIP;
        header.reserved[0] = meta->flash_size;
        header.reserved[1] = meta->ram_alignment;
    }
#ifdef ELF2EZ_HOST
    relocs = (struct ez_reloc *)((uint8_t *)meta + meta->reloc_store_addr);
#else
    relocs = (struct ez_reloc *)(uintptr_t)meta->reloc_store_addr;
#endif

    if (xip && sort_xip_relocs(relocs, meta->ez_reloc_count) != 0) {
        printf("ELF: overlapping XIP relocations\n");
        goto out;
    }

    if (write_exact(output, &header, sizeof(header)) != 0 ||
        write_exact(output, image, image_file_size) != 0 ||
        write_exact(output, relocs,
                    meta->ez_reloc_count * sizeof(struct ez_reloc)) != 0) {
        rc = 1;
        goto out;
    }

    printf("\nEZ image: %lu bytes file, %lu bytes memory, "
           "%lu relocations, entry=%08lx\n",
           (unsigned long)image_file_size,
           (unsigned long)image_mem_size,
           (unsigned long)meta->ez_reloc_count,
           (unsigned long)header.entry_rva);
    rc = 0;

out:
    free_dos_block(&block);
    return rc;
}


static int path_compare(const char *a, const char *b)
{
    for (;;) {
        unsigned x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'a' && x <= 'z') x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z') y -= 'a' - 'A';
        if (x == '/') x = '\\';
        if (y == '/') y = '\\';
        if (x != y || x == 0) return (int)x - (int)y;
    }
}

int main(int argc, char **argv)
{
    char output_name[ELF2EZ_OUTPUT_NAME_MAX];
    const char *input_name = NULL;
    int overwrite = 0;
    int thumb2 = 0;
    int xip = 0;
    const char *explicit_output = NULL;
    int input;
    int output;
    int i;

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: started");
#ifndef ELF2EZ_HOST
    printf("ELF2EZ: ARM stack %lu bytes\n",
           (unsigned long)elf2ez_requirements.assigned_native_stack_size);
#endif
#endif

    for (i = 1; i < argc; ++i) {
        if (is_yes_option(argv[i])) {
            overwrite = 1;
        } else if (strcmp(argv[i], "--thumb2") == 0) {
            thumb2 = 1;
        } else if (strcmp(argv[i], "--xip") == 0) {
            xip = 1;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc && !explicit_output) {
            explicit_output = argv[++i];
        } else if (input_name == NULL && argv[i][0] != '-') {
            input_name = argv[i];
        } else {
            input_name = NULL;
            break;
        }
    }

    if (input_name == NULL) {
        printf("Usage: elf2ez [/y] [--thumb2] [--xip] [-o output] <input-file>\n");
        return 1;
    }

    if (explicit_output && strlen(explicit_output) < sizeof(output_name)) {
        strcpy(output_name, explicit_output);
    } else if (explicit_output || !make_output_name(input_name, output_name, sizeof(output_name))) {
        printf("Bad filename: %s\n", input_name);
        return 1;
    }

    if (path_compare(input_name, output_name) == 0) {
        puts("Input and output must be different files");
        return 1;
    }

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: opening input");
#endif
    input = open(input_name, O_RDONLY | O_BINARY);
    if (input < 0) {
        printf("Bad filename: %s\n", input_name);
        return 1;
    }

    if (!overwrite && access(output_name, 0) == 0 &&
        !confirm_overwrite(output_name)) {
        close(input);
        return 0;
    }

#if defined(ELF2EZ_DIAG) && ELF2EZ_DIAG
    puts("ELF2EZ: opening output");
#endif
    output = open(output_name, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
    if (output < 0) {
        close(input);
        printf("Unable to write file: %s\n", output_name);
        return 1;
    }

    {
        int convert_result = convert_elf_to_ez(input, output, thumb2, xip);
        if (convert_result != 0) {
            close(input);
            close(output);
            remove(output_name);
            if (convert_result > 0)
                printf("Unable to write file: %s\n", output_name);
            return 1;
        }
    }

    close(input);
    if (close(output) < 0) {
        remove(output_name);
        printf("Unable to write file: %s\n", output_name);
        return 1;
    }

    return 0;
}
