#ifndef ELF2EZ_FRANK_CONVERT_H
#define ELF2EZ_FRANK_CONVERT_H

/* Included by elf2ez.c after its shared ELF/layout/I/O helpers. */
#include "ez_import.h"
#include "ez_frank_runtime.h"

typedef struct {
    uint32_t symbol, name_off, veneer;
    char name[EZ_IMPORT_NAME_MAX];
} frank_import;

typedef struct {
    frank_import *items;
    uint32_t count, capacity, names_size, veneer_off, veneer_count;
} frank_imports;

/* The original ELF loader selects the legacy Frank ABI when native CRT
 * markers are absent. Do not reinterpret an incomplete DOS CRT as Frank. */
static int frank_roots(int fd, elf_load_meta *meta, uint32_t roots[3],
                       uint32_t *capacity)
{
    const uint32_t entsize = meta->symtab.entsize ? meta->symtab.entsize : sizeof(elf32_sym);
    if (entsize < sizeof(elf32_sym)) return -1;
    roots[0] = roots[1] = roots[2] = ELF_NO_SYMBOL;
    *capacity = 1; /* runtime adapter */
    for (uint32_t i = 1; i < meta->symtab.size / entsize; ++i) {
        elf32_sym sym;
        char name[65];
        if (read_symbol(fd, meta, i, &sym) != 0) return -1;
        if (sym.shndx == SHN_UNDEF) {
            ++*capacity;
            continue;
        }
        unsigned bind = sym.info >> 4;
        if (bind != STB_GLOBAL && bind != STB_WEAK) continue;
        if (!symbol_name(fd, meta, &sym, name, sizeof(name))) continue;
        if (!strcmp(name, "__ez_start") ||
            !strcmp(name, "__required_dos_api_verion") ||
            !strcmp(name, "__native_dos_process_requirements") ||
            !strcmp(name, "__native_ez_process_requirements")) {
            printf("\nELF: incomplete DOS CRT: %s\n", name);
            return -1;
        }
        if ((sym.info & 15u) != STT_FUNC) continue;
        unsigned r;
        if (!strcmp(name, "main") && bind == STB_GLOBAL) r = 0;
        else if (!strcmp(name, "_init")) r = 1;
        else if (!strcmp(name, "_fini")) r = 2;
        else continue;
        if (roots[r] == ELF_NO_SYMBOL || bind == STB_GLOBAL) roots[r] = i;
    }
    if (roots[0] == ELF_NO_SYMBOL) {
        printf("\nBad ELF: neither __ez_start() nor global main() found\n");
        return -1;
    }
    return 0;
}

static frank_import *frank_add_import(frank_imports *imports, uint32_t symbol,
                                      const char *name)
{
    for (uint32_t i = 0; i < imports->count; ++i)
        if (!strcmp(imports->items[i].name, name)) return &imports->items[i];
    size_t len = strlen(name) + 1u;
    if (len < 2 || len > EZ_IMPORT_NAME_MAX || imports->count == imports->capacity ||
        len > EZ_IMPORT_TABLE_MAX - imports->names_size) return NULL;
    frank_import *item = &imports->items[imports->count++];
    item->symbol = symbol;
    item->name_off = imports->names_size;
    item->veneer = 0;
    memcpy(item->name, name, len);
    imports->names_size += (uint32_t)len;
    return item;
}

static frank_import *frank_get_import(int fd, elf_load_meta *meta,
                                      frank_imports *imports, uint32_t symbol,
                                      const elf32_sym *sym)
{
    for (uint32_t i = 0; i < imports->count; ++i)
        if (imports->items[i].symbol == symbol) return &imports->items[i];
    char name[EZ_IMPORT_NAME_MAX + 1u];
    if (!symbol_name(fd, meta, sym, name, sizeof(name)) ||
        strlen(name) >= EZ_IMPORT_NAME_MAX) return NULL;
    /* read_name() permits truncation; require an actual NUL in .strtab. */
    uint32_t len = (uint32_t)strlen(name);
    char end;
    if (sym->name >= meta->strtab.size || len >= meta->strtab.size - sym->name ||
        read_exact_at(fd, meta->strtab.offset + sym->name + len, &end, 1) != 0 || end)
        return NULL;
    return frank_add_import(imports, symbol, name);
}

static int frank_emit_import_kind(elf_load_meta *meta, uint32_t rva,
                                  const frank_import *item, uint8_t type)
{
    return emit_ez_reloc_ex(meta, rva, type,
                            (uint16_t)item->name_off, (uint8_t)(item->name_off >> 16));
}

static int frank_emit_import(elf_load_meta *meta, uint32_t rva,
                             const frank_import *item)
{
    return frank_emit_import_kind(meta, rva, item, EZ_RELOC_NAMED_ABS32);
}

/* All Frank sections retain their original intra-section layout, including
 * branches without ELF relocations. Allocate each section exactly once. */
static int frank_layout(int fd, elf_load_meta *meta, uint32_t *off, int bss, int writable)
{
    elf_sec_state *states = elf_states(meta);
    for (uint16_t i = 1; i < meta->shnum; ++i) {
        elf32_shdr sh;
        if (read_shdr(meta, i, &sh) != 0) return -1;
        if (!(sh.flags & SHF_ALLOC) || (sh.type == SHT_NOBITS) != bss) continue;
        if (writable >= 0 && !!(sh.flags & SHF_WRITE) != writable) continue;
        /* Flat loader and the chosen XIP RAM layout guarantee 16-byte alignment. */
        if (sh.addralign > 16 || (sh.addralign && (sh.addralign & (sh.addralign - 1u))))
            return -1;
        *off = align_up(*off, sh.addralign);
        if (*off > UINT32_MAX - EZ_IMAGE_RVA || sh.size > UINT32_MAX - EZ_IMAGE_RVA - *off)
            return -1;
        states[i].offset = *off;
        states[i].size = sh.size;
        states[i].state = ELF_SEC_LOADED;
        if (sh.type == SHT_PREINIT_ARRAY || sh.type == SHT_INIT_ARRAY || sh.type == SHT_FINI_ARRAY) {
            char name[64];
            if (!section_name(fd, meta, &sh, name, sizeof(name))) return -1;
            states[i].startup_kind = startup_kind(name, sh.type, &states[i].startup_plain);
            if (!states[i].startup_kind || (sh.size & 3u)) return -1;
        }
        *off += sh.size;
    }
    return 0;
}

static int frank_symbol_rva(elf_load_meta *meta, const elf32_sym *sym, uint32_t *value)
{
    if (sym->shndx == SHN_ABS) { *value = sym->value; return 0; }
    if (!sym->shndx || sym->shndx >= meta->shnum) return -1;
    elf_sec_state *st = &elf_states(meta)[sym->shndx];
    uint32_t offset = (sym->info & 15u) == STT_FUNC ? sym->value & ~1u : sym->value;
    if (st->state != ELF_SEC_LOADED || offset > st->size) return -1;
    *value = EZ_IMAGE_RVA + st->offset + sym->value;
    return 0;
}

static int frank_relocate(int fd, uint8_t *base, elf_load_meta *meta,
                          frank_imports *imports)
{
    elf_sec_state *states = elf_states(meta);
    for (uint16_t i = 1; i < meta->shnum; ++i) {
        elf32_shdr sh, target;
        if (read_shdr(meta, i, &sh) != 0) return -1;
        if (sh.type != SHT_REL && sh.type != 4u /* SHT_RELA */) continue;
        if (sh.info >= meta->shnum) return -1;
        if (states[sh.info].state != ELF_SEC_LOADED) continue;
        if (sh.type != SHT_REL || sh.link != meta->symtab_index ||
            read_shdr(meta, (uint16_t)sh.info, &target) != 0 || target.type == SHT_NOBITS)
            return -1;
        uint32_t entsize = sh.entsize ? sh.entsize : sizeof(elf32_rel);
        if (entsize < sizeof(elf32_rel) || sh.size % entsize) return -1;
        for (uint32_t j = 0; j < sh.size / entsize; ++j) {
            elf32_rel rel;
            elf32_sym sym;
            uint32_t value = 0;
            if (read_exact_at(fd, sh.offset + j * entsize, &rel, sizeof(rel)) != 0) return -1;
            uint32_t index = rel.info >> 8;
            uint8_t type = (uint8_t)rel.info;
            if (type == R_ARM_NONE) continue;
            if (rel.offset > target.size || target.size - rel.offset < 4 ||
                read_symbol(fd, meta, index, &sym) != 0) return -1;
            uint32_t off = states[sh.info].offset + rel.offset;
            uint32_t rva = EZ_IMAGE_RVA + off;
            uint8_t *place = base + off;
            frank_import *item = NULL;
            if (sym.shndx == SHN_UNDEF) {
                item = frank_get_import(fd, meta, imports, index, &sym);
                if (!item) goto bad;
            } else if (frank_symbol_rva(meta, &sym, &value) != 0) goto bad;

            const int target_ram = meta->flash_size && !item && sym.shndx != SHN_ABS &&
                                   states[sym.shndx].offset >= meta->flash_size;
            const int site_ram = meta->flash_size && off >= meta->flash_size;
            const uint8_t target_flags = target_ram ? EZ_XIP_RELOC_RAM : 0;

            /* The existing synthesized arrays copy internal function RVAs.
             * Refuse external/absolute entries rather than rebasing them. */
            if (states[sh.info].startup_kind &&
                (type != R_ARM_ABS32 || item || sym.shndx == SHN_ABS || target_ram)) goto bad;
            if (type == R_ARM_ABS32 || type == R_ARM_TARGET1) {
                if (item) {
                    if (frank_emit_import(meta, rva, item) != 0) return -1;
                } else {
                    ez_write32(place, ez_read32(place) + value);
                    if (sym.shndx != SHN_ABS && emit_ez_reloc_ex(meta, rva, EZ_RELOC_ABS32, 0, target_flags) != 0)
                        return -1;
                }
            } else if (type == R_ARM_REL32 || type == R_ARM_PREL31) {
                if (item || sym.shndx == SHN_ABS) goto bad;
                const uint32_t word = ez_read32(place);
                if (site_ram != target_ram) {
                    const int32_t addend = type == R_ARM_PREL31
                                         ? (int32_t)(word << 1) >> 1 : (int32_t)word;
                    uint8_t flags = target_flags;
                    if (type == R_ARM_PREL31 && (word >> 31)) flags |= EZ_XIP_RELOC_BIT31;
                    ez_write32(place, value + (uint32_t)addend);
                    if (emit_ez_reloc_ex(meta, rva,
                            type == R_ARM_REL32 ? EZ_RELOC_REL32 : EZ_RELOC_PREL31,
                            0, flags) != 0) return -1;
                } else if (type == R_ARM_REL32) {
                    ez_write32(place, word + value - rva);
                } else {
                    const int32_t addend = (int32_t)(word << 1) >> 1;
                    const int64_t delta = (int64_t)value + addend - rva;
                    if (delta < -(1ll << 30) || delta >= (1ll << 30)) goto bad;
                    ez_write32(place, (word & 0x80000000u) | ((uint32_t)delta & 0x7fffffffu));
                }
            } else if (type == R_ARM_THM_MOVW_ABS_NC || type == R_ARM_THM_MOVT_ABS) {
                const int high = type == R_ARM_THM_MOVT_ABS;
                if ((rva & 1u) ||
                    (ez_read16(place) & 0xfbf0u) != (high ? 0xf2c0u : 0xf240u)) goto bad;
                if (item) {
                    /* Preserve the original signed REL addend until load time. */
                    if (frank_emit_import_kind(meta, rva, item,
                            high ? EZ_RELOC_NAMED_MOVT : EZ_RELOC_NAMED_MOVW) != 0) return -1;
                } else {
                    value += (uint32_t)(int32_t)(int16_t)ez_thumb_mov_get(place);
                    ez_thumb_mov_set(place, (uint16_t)(high ? value >> 16 : value));
                    if (sym.shndx != SHN_ABS && emit_ez_reloc_ex(meta, rva,
                            high ? EZ_RELOC_THM_MOVT_ABS : EZ_RELOC_THM_MOVW_ABS_NC,
                            high ? (uint16_t)value : 0, target_flags) != 0) return -1;
                }
            } else if (type == R_ARM_THM_PC22 || type == R_ARM_THM_JUMP24) {
                int jump = type == R_ARM_THM_JUMP24;
                /* Code and import veneers must share the Flash load bias. */
                if ((rva & 1u) || site_ram || target_ram) goto bad;
                if (item) {
                    if (ez_read16(place) != 0xf7ffu || ez_read16(place + 2) != (jump ? 0xbffeu : 0xfffeu)) goto bad;
                    if (!item->veneer) {
                        if (imports->veneer_count >= imports->capacity - 1u) return -1;
                        uint32_t voff = imports->veneer_off + 8u * imports->veneer_count++;
                        item->veneer = EZ_IMAGE_RVA + voff;
                        ez_write16(base + voff, 0xf8dfu); /* ldr.w pc,[pc,#0] */
                        ez_write16(base + voff + 2, 0xf000u);
                        if (frank_emit_import(meta, item->veneer + 4, item) != 0) return -1;
                    }
                    value = item->veneer | 1u;
                } else if (sym.shndx == SHN_ABS) goto bad;
                if (resolve_thm_branch(place, rva, value, jump) != 0) goto bad;
            } else goto bad;
            if (++meta->relocation_progress >= ELF2EZ_PROGRESS_RELOCS) {
                meta->relocation_progress = 0;
                putchar('.');
            }
            continue;
        bad:
            print_relocation_symbol_error(fd, meta, index, type, (uint16_t)sh.info,
                                          rel.offset, "unsupported Frank relocation");
            return -1;
        }
    }
    return 0;
}

static int frank_startup(int fd, uint8_t *base, elf_load_meta *meta,
                         frank_imports *imports, const uint32_t roots[3], uint32_t off)
{
    /* Thumb-1 entry: r0/r1 remain argc/argv; r2 = descriptor, r3 = adapter.
     * BX preserves the return address from the standard EZ loader. */
    ez_write16(base + off, 0x4a01u);     /* ldr r2,[pc,#4] */
    ez_write16(base + off + 2, 0x4b02u); /* ldr r3,[pc,#8] */
    ez_write16(base + off + 4, 0x4718u); /* bx r3 */
    ez_write16(base + off + 6, 0xbf00u);
    ez_write32(base + off + 8, EZ_IMAGE_RVA + off + 16u);
    if (emit_ez_reloc(meta, EZ_IMAGE_RVA + off + 8, EZ_RELOC_ABS32) != 0) return -1;
    frank_import *adapter = frank_add_import(imports, ELF_NO_SYMBOL, EZ_FRANK_START_SYMBOL);
    if (!adapter || frank_emit_import(meta, EZ_IMAGE_RVA + off + 12, adapter) != 0) return -1;
    uint32_t desc = off + 16u;
    for (unsigned i = 0; i < 3; ++i) {
        if (roots[i] == ELF_NO_SYMBOL) continue;
        elf32_sym sym;
        elf32_shdr sh;
        uint32_t value;
        if (read_symbol(fd, meta, roots[i], &sym) != 0 ||
            !sym.shndx || sym.shndx >= meta->shnum ||
            read_shdr(meta, sym.shndx, &sh) != 0 || !(sh.flags & SHF_EXECINSTR) ||
            (sym.value & ~1u) >= sh.size ||
            frank_symbol_rva(meta, &sym, &value) != 0 || !(value & 1u)) return -1;
        ez_write32(base + desc + 4u*i, value);
        if (emit_ez_reloc(meta, EZ_IMAGE_RVA + desc + 4u*i, EZ_RELOC_ABS32) != 0) return -1;
    }
    uint32_t arrays[6] = {meta->preinit_array_rva, meta->preinit_array_count,
        meta->init_array_rva, meta->init_array_count, meta->fini_array_rva, meta->fini_array_count};
    for (unsigned i = 0; i < 6; i += 2) {
        if (!arrays[i+1]) continue;
        ez_write32(base + desc + 12u + 4u*i, arrays[i]);
        ez_write32(base + desc + 16u + 4u*i, arrays[i+1]);
        const uint8_t flags = meta->flash_size ? EZ_XIP_RELOC_RAM : 0;
        if (emit_ez_reloc_ex(meta, EZ_IMAGE_RVA + desc + 12u + 4u*i,
                             EZ_RELOC_ABS32, 0, flags) != 0) return -1;
    }
    return 0;
}

static int convert_frank_elf(int input, int output, dos_block *block,
                             elf_load_meta *meta, uint8_t *image, int xip)
{
    uint32_t roots[3], capacity, off = 0;
    frank_imports imports = {0};
    struct ez_file_header header;
    if (frank_roots(input, meta, roots, &capacity) != 0) return -1;
    /* Keep file-backed section/relocation reads within the 32-bit seek ABI. */
    for (uint16_t i = 1; i < meta->shnum; ++i) {
        elf32_shdr sh;
        if (read_shdr(meta, i, &sh) != 0 ||
            (sh.type != SHT_NOBITS && (sh.offset > INT32_MAX ||
             sh.size > (uint32_t)INT32_MAX - sh.offset))) return -1;
        if (xip && (sh.flags & SHF_ALLOC) && (sh.flags & SHF_EXECINSTR) &&
            ((sh.flags & SHF_WRITE) || sh.type == SHT_NOBITS)) {
            printf("\nFrank ELF: XIP cannot place writable executable sections\n");
            return -1;
        }
    }
    if (capacity > UINT32_MAX / sizeof(frank_import)) return -1;
    uint32_t bytes = capacity * (uint32_t)sizeof(frank_import);
    /* Metadata shares the existing largest-block allocation, not SRAM or a
     * second malloc. Keep the relocation stack below the import dictionary. */
    uint32_t top = block->size & ~3u;
    if (bytes > top || (uint32_t)(image - block->ptr) > top - bytes) return -1;
    imports.items = (frank_import *)(block->ptr + top - bytes);
    imports.capacity = capacity;
    meta->reloc_store_addr -= block->size - top + bytes;
    if (frank_layout(input, meta, &off, 0, xip ? 0 : -1) != 0 ||
        (!xip && startup_layout_from_states(meta, off, &off) != 0)) return -1;
    off = align_up(off, 4u);
    const uint32_t startup_off = off;
    const uint32_t startup_size = 16u + sizeof(struct ez_frank_runtime_v1);
    if (off > UINT32_MAX - EZ_IMAGE_RVA - startup_size) return -1;
    off += startup_size;
    imports.veneer_off = off;
    if (capacity - 1u > (UINT32_MAX - EZ_IMAGE_RVA - off) / 8u) return -1;
    off += (capacity - 1u) * 8u;
    if (xip) {
        /* Start adapter and all call veneers live with the text. The
         * synthesized arrays follow writable file-backed data in RAM. */
        off = align_up(off, 16u);
        if (off == UINT32_MAX || off > UINT32_MAX - EZ_IMAGE_RVA) return -1;
        meta->flash_size = off;
        meta->ram_alignment = 16u;
        if (frank_layout(input, meta, &off, 0, 1) != 0 ||
            startup_layout_from_states(meta, off, &off) != 0) return -1;
    }
    uint32_t file_end = off;
    if (frank_layout(input, meta, &off, 1, -1) != 0) return -1;
    uint32_t memory_end = align_up(off, 4u);
    if (memory_end > UINT32_MAX - EZ_IMAGE_RVA || ensure_capacity(meta, memory_end) != 0) {
        printf("\nFrank ELF: image does not fit work block\n");
        return -1;
    }
    meta->cursor = memory_end;
    memset(image, 0, memory_end);
    for (uint16_t i = 1; i < meta->shnum; ++i) {
        elf32_shdr sh;
        elf_sec_state *st = &elf_states(meta)[i];
        if (st->state != ELF_SEC_LOADED) continue;
        if (read_shdr(meta, i, &sh) != 0 || (sh.type != SHT_NOBITS && sh.size &&
            read_section(input, image, st->offset, sh.offset, sh.size) != 0)) return -1;
    }
    if (frank_relocate(input, image, meta, &imports) != 0 ||
        emit_final_startup_arrays(input, image, meta) != 0 ||
        frank_startup(input, image, meta, &imports, roots, startup_off) != 0) return -1;
    memset(&header, 0, sizeof(header));
    header.magic = EZ_MAGIC;
    header.version = EZ_FORMAT_VERSION;
    header.header_size = sizeof(header);
    header.flags = EZ_FLAG_THUMB | EZ_FLAG_THUMB2 | EZ_FLAG_SOFT_FLOAT;
    if (xip) {
        header.flags |= EZ_FLAG_XIP;
        header.required_dos_api_version = EZ_XIP_DOS_API_VERSION;
        header.reserved[0] = meta->flash_size;
        header.reserved[1] = meta->ram_alignment;
    }
    header.native_stack_size = EZ_FRANK_STACK_SIZE;
    header.image_file_size = file_end;
    header.image_mem_size = memory_end;
    header.entry_rva = (EZ_IMAGE_RVA + startup_off) | 1u;
    if (file_end > UINT32_MAX - sizeof(header) - imports.names_size) return -1;
    header.reloc_offset = sizeof(header) + file_end + imports.names_size;
    header.reloc_count = meta->ez_reloc_count;
    header.reloc_entry_size = sizeof(struct ez_reloc);
#ifdef ELF2EZ_HOST
    struct ez_reloc *relocs = (struct ez_reloc *)((uint8_t *)meta + meta->reloc_store_addr);
#else
    struct ez_reloc *relocs = (struct ez_reloc *)(uintptr_t)meta->reloc_store_addr;
#endif
    if (xip && sort_xip_relocs(relocs, meta->ez_reloc_count) != 0) {
        printf("\nFrank ELF: overlapping XIP relocations\n");
        return -1;
    }
    if (xip)
        printf("\nFrank XIP: %lu Flash, %lu initialized RAM, %lu total RAM\n",
               (unsigned long)meta->flash_size, (unsigned long)(file_end - meta->flash_size),
               (unsigned long)(memory_end - meta->flash_size));
    if (write_exact(output, &header, sizeof(header)) != 0 ||
        write_exact(output, image, file_end) != 0) return 1;
    for (uint32_t i = 0; i < imports.count; ++i)
        if (write_exact(output, imports.items[i].name, (uint32_t)strlen(imports.items[i].name) + 1u) != 0) return 1;
    if (write_exact(output, relocs, meta->ez_reloc_count * sizeof(struct ez_reloc)) != 0) return 1;
    printf("\nFrank EZ: %lu file, %lu memory, %lu imports, %lu veneers, %lu relocations\n",
           (unsigned long)(header.reloc_offset + meta->ez_reloc_count * sizeof(struct ez_reloc)),
           (unsigned long)memory_end, (unsigned long)imports.count,
           (unsigned long)imports.veneer_count, (unsigned long)meta->ez_reloc_count);
    return 0;
}
#endif
