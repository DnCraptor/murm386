#include "ega128_paging.h"

#if !defined(NO_PAGING)
#include <string.h>
#include <stdio.h>
#include "ff.h"
#include "board_config.h"
#include "video_profile.h"
#include "mem.h"
#include "pico/platform.h"

#if XLAT_PAGING_LOG
#include "pico/time.h"
#if XLAT_PM32_PAGED
#include "fdos/xlat/pm32_cache.h"
#endif
#endif

#ifdef BOARD_M1
#include "psram_spi.h"
#endif

#define PAGE_COUNT       (EGA128_VIRTUAL_RAM_SIZE / EGA128_PAGE_SIZE)
#define CACHE_PAGE_COUNT_MAX (RAM_PAGES_MAX_SIZE / EGA128_PAGE_SIZE)
#define INVALID_PAGE     0xffffu

static uint16_t cache_page[CACHE_PAGE_COUNT_MAX];
static uint8_t cache_dirty[CACHE_PAGE_COUNT_MAX];
static bool cache_pinned[CACHE_PAGE_COUNT_MAX];
static uint8_t backing_valid[PAGE_COUNT / 8u];
_Static_assert(CACHE_PAGE_COUNT_MAX <= UINT8_MAX, "page slot must fit in the resident map");
uint8_t ega128_resident_slots[PAGE_COUNT];

static uint16_t victim;
static uint32_t cache_page_count;
static bool active;
static bool use_spi_psram;
static FIL pagefile;
static bool pagefile_open;

#if XLAT_PAGING_LOG
/* Count pagefile operations, not guest RAM hits or other SD traffic. */
static struct {
    uint32_t misses, reads, writes, read_us, write_us, errors;
} paging_stats;

void ega128_paging_log_write(uint16_t psp, const char *name, uint32_t guest_steps)
{
    static FIL log;
    const FRESULT open=f_open(&log, SD_DATA_DIR_SLASH "xlat.log", FA_OPEN_APPEND|FA_WRITE);
    if(open!=FR_OK) {
        printf("xlat.log open=%d\n",(int)open);
        return;
    }
#if XLAT_PM32_PAGED
    const unsigned pm32=active && pm32_paged_enabled;
#else
    const unsigned pm32=0;
#endif
    /* Cumulative from boot, like the direct-mode XLAT log. */
    bool ok=f_printf(&log,"== exit PSP %04X %s ==\r\n",(unsigned)psp,name)>=0 &&
            f_printf(&log,"PAGING backend=%s video=%s slots=%lu pm32=%u insns=%lu ms=%lu\r\n",
             active ? (use_spi_psram ? "spi" : "sd") : "qspi",
             video_profile_config_value(),(unsigned long)cache_page_count,pm32,
             (unsigned long)guest_steps,(unsigned long)to_ms_since_boot(get_absolute_time()))>=0 &&
            f_printf(&log,"PAGE misses=%lu reads=%lu writes=%lu read_us=%lu write_us=%lu errors=%lu\r\n",
             (unsigned long)paging_stats.misses,(unsigned long)paging_stats.reads,
             (unsigned long)paging_stats.writes,(unsigned long)paging_stats.read_us,
             (unsigned long)paging_stats.write_us,(unsigned long)paging_stats.errors)>=0;
#if XLAT_PM32_PAGED
    ok=ok && f_printf(&log,"PM32 trans=%lu reject=%lu evict=%lu invalid=%lu alloc_fail=%lu init_fail=%lu arena_kb=%lu\r\n",
             (unsigned long)pm32_stats.translations,(unsigned long)pm32_stats.rejected,
             (unsigned long)pm32_stats.evicted,(unsigned long)pm32_stats.invalid,
             (unsigned long)pm32_stats.alloc_failed,(unsigned long)pm32_stats.init_failed,
             (unsigned long)(pm32_cache_arena_size()>>10))>=0 &&
            f_printf(&log,"PM32R entries=%lu refill=%lu miss=%lu insns=%lu us=%lu compile_us=%lu\r\n",
             (unsigned long)pm32_stats.entries,(unsigned long)pm32_stats.refills,
             (unsigned long)pm32_stats.misses,(unsigned long)pm32_stats.insns,
             (unsigned long)pm32_stats.us,(unsigned long)pm32_stats.compile_us)>=0 &&
            f_printf(&log,"PM32C calls=%lu runs=%lu branch=%lu budget=%lu side=%lu stop=%lu\r\n",
             (unsigned long)pm32_stats.ctx_calls,(unsigned long)pm32_stats.ctx_runs,
             (unsigned long)pm32_stats.exit_count[XLAT_EXIT_BRANCH],
             (unsigned long)pm32_stats.exit_count[XLAT_EXIT_BUDGET],
             (unsigned long)pm32_stats.exit_count[XLAT_EXIT_SIDE],
             (unsigned long)pm32_stats.exit_count[XLAT_EXIT_STOP])>=0;
#endif
    const FRESULT closed=f_close(&log);
    if(!ok || closed!=FR_OK)
        printf("xlat.log write=%u close=%d\n",(unsigned)ok,(int)closed);
}
#endif

static inline bool backing_page_valid(uint32_t page)
{
    return (backing_valid[page >> 3] >> (page & 7)) & 1u;
}

static inline void backing_page_set_valid(uint32_t page)
{
    backing_valid[page >> 3] |= (uint8_t)(1u << (page & 7));
}

static bool pagefile_seek(uint32_t offset)
{
    return pagefile_open && f_lseek(&pagefile, offset) == FR_OK;
}

static bool backing_read(uint32_t page, uint8_t *dst)
{
    if (!backing_page_valid(page)) {
        nf_memset(dst, 0, EGA128_PAGE_SIZE);
        return true;
    }
#ifdef BOARD_M1
    if (use_spi_psram) {
        /*
         * psram_read() encodes the requested read length in one byte as a
         * bit count (PIO: out y, 8), so a single transaction is limited to
         * 255 bits.  Keep each transfer at <= 31 bytes.
         */
        uint32_t addr = page * EGA128_PAGE_SIZE;
        size_t left = EGA128_PAGE_SIZE;
        while (left) {
            size_t chunk = left > 31u ? 31u : left;
            psram_read(&psram_spi, addr, dst, chunk);
            addr += (uint32_t)chunk;
            dst += chunk;
            left -= chunk;
        }
        return true;
    }
#endif
    UINT got = 0;
#if XLAT_PAGING_LOG
    const uint32_t start=time_us_32();
#endif
    const bool ok=pagefile_seek(page * EGA128_PAGE_SIZE) &&
                  f_read(&pagefile, dst, EGA128_PAGE_SIZE, &got) == FR_OK &&
                  got == EGA128_PAGE_SIZE;
#if XLAT_PAGING_LOG
    ++paging_stats.reads;
    paging_stats.read_us+=time_us_32()-start;
    if(!ok) ++paging_stats.errors;
#endif
    return ok;
}

static bool backing_write(uint32_t page, const uint8_t *src)
{
#ifdef BOARD_M1
    if (use_spi_psram) {
        /*
         * psram_write() encodes (4 + payload_bytes) * 8 in one byte
         * (PIO: out x, 8), so the payload is limited to 27 bytes.
         */
        uint32_t addr = page * EGA128_PAGE_SIZE;
        size_t left = EGA128_PAGE_SIZE;
        while (left) {
            size_t chunk = left > 27u ? 27u : left;
            psram_write(&psram_spi, addr, src, chunk);
            addr += (uint32_t)chunk;
            src += chunk;
            left -= chunk;
        }
        backing_page_set_valid(page);
        return true;
    }
#endif
    UINT put = 0;
#if XLAT_PAGING_LOG
    const uint32_t start=time_us_32();
#endif
    const bool ok=pagefile_seek(page * EGA128_PAGE_SIZE) &&
                  f_write(&pagefile, src, EGA128_PAGE_SIZE, &put) == FR_OK &&
                  put == EGA128_PAGE_SIZE;
#if XLAT_PAGING_LOG
    ++paging_stats.writes;
    paging_stats.write_us+=time_us_32()-start;
    if(!ok) ++paging_stats.errors;
#endif
    if(ok) backing_page_set_valid(page);
    return ok;
}

static inline void unmap_slot(uint32_t slot)
{
    const uint16_t page = cache_page[slot];
    if (page != INVALID_PAGE)
        ega128_resident_slots[page] = 0;
    cache_page[slot] = INVALID_PAGE;
}

static inline void publish_slot(uint32_t slot, uint32_t page, bool dirty)
{
    cache_page[slot] = (uint16_t)page;
    cache_dirty[slot] = dirty;
    ega128_resident_slots[page] = (uint8_t)(slot + 1u);
}

static uint32_t __attribute__((noinline)) load_page(uint32_t page)
{
#if XLAT_PAGING_LOG
    ++paging_stats.misses;
#endif
    uint32_t slot;
    do {
        slot = victim++;
        if (victim == cache_page_count) victim = 0;
    } while (cache_pinned[slot]);

    if (cache_page[slot] != INVALID_PAGE && cache_dirty[slot]) {
        if (!backing_write(cache_page[slot], ram_pages + slot * EGA128_PAGE_SIZE)) {
            printf("guest-RAM paging: backing write failed for page %u\n", cache_page[slot]);
        }
    }
    unmap_slot(slot);
    if (!backing_read(page, ram_pages + slot * EGA128_PAGE_SIZE)) {
        nf_memset(ram_pages + slot * EGA128_PAGE_SIZE, 0, EGA128_PAGE_SIZE);
        printf("guest-RAM paging: backing read failed for page %u\n", (unsigned)page);
    }
    publish_slot(slot, page, false);
    return slot;
}

static inline __attribute__((always_inline)) uint8_t *resident_byte(uint32_t addr, bool write_access)
{
    const uint32_t page = addr / EGA128_PAGE_SIZE;
    const uint32_t off = addr & (EGA128_PAGE_SIZE - 1u);
    const uint32_t entry = ega128_resident_slots[page];
    const uint32_t slot = entry ? entry - 1u : load_page(page);
    if (write_access)
        cache_dirty[slot] = 1;
    return ram_pages + slot * EGA128_PAGE_SIZE + off;
}

uint8_t *__not_in_flash_func(ega128_page_ptr)(uint32_t addr, uint32_t *span, bool write_access)
{
    if (span)
        *span = EGA128_PAGE_SIZE - (addr & (EGA128_PAGE_SIZE - 1u));
    return resident_byte(addr, write_access);
}

bool ega128_cache_ptr_to_linear(const void *ptr, uint32_t *linear)
{
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t base = (uintptr_t)ram_pages;
    if (p < base || p >= base + ram_pages_size)
        return false;

    uint32_t cache_off = (uint32_t)(p - base);
    uint32_t slot = cache_off / EGA128_PAGE_SIZE;
    uint32_t off = cache_off & (EGA128_PAGE_SIZE - 1u);
    if (cache_page[slot] == INVALID_PAGE)
        return false;

    if (linear)
        *linear = (uint32_t)cache_page[slot] * EGA128_PAGE_SIZE + off;
    return true;
}

/* Shared ARM/DOS buffers occupy whole guest pages in consecutive SRAM slots.
   Keep at least four slots available for the guest code, stack and DOS data. */
#define MIN_EVICTABLE_SLOTS 4u

void *ega128_pin_pages(uint32_t addr, uint32_t bytes)
{
    const uint32_t first_page = addr / EGA128_PAGE_SIZE;
    const uint32_t count = bytes / EGA128_PAGE_SIZE;
    if (!active || !count || (addr | bytes) % EGA128_PAGE_SIZE ||
        first_page >= PAGE_COUNT || count > PAGE_COUNT - first_page)
        return NULL;

    uint32_t pinned = 0, run = 0, start = cache_page_count;
    for (uint32_t i = 0; i < cache_page_count; ++i) {
        if (cache_pinned[i]) {
            if ((uint32_t)cache_page[i] - first_page < count)
                return NULL;
            ++pinned;
            run = 0;
        } else if (++run == count && start == cache_page_count) {
            start = i + 1 - count;
        }
    }
    if (start == cache_page_count || pinned + count + MIN_EVICTABLE_SLOTS > cache_page_count)
        return NULL;

    /* Flush displaced pages before changing any mapping. Also remove other
       cached copies of pages which are about to get a stable address. */
    for (uint32_t i = 0; i < cache_page_count; ++i) {
        if ((i - start < count || (uint32_t)cache_page[i] - first_page < count) &&
            cache_page[i] != INVALID_PAGE && cache_dirty[i] &&
            !backing_write(cache_page[i], ram_pages + i * EGA128_PAGE_SIZE))
            return NULL;
    }
    for (uint32_t i = 0; i < cache_page_count; ++i)
        if (i - start < count || (uint32_t)cache_page[i] - first_page < count)
            unmap_slot(i);

    uint8_t *base = ram_pages + start * EGA128_PAGE_SIZE;
    for (uint32_t i = 0; i < count; ++i)
        if (!backing_read(first_page + i, base + i * EGA128_PAGE_SIZE))
            return NULL;
    for (uint32_t i = 0; i < count; ++i) {
        cache_pinned[start + i] = true;
        publish_slot(start + i, first_page + i, true);
    }
    return base;
}

void ega128_unpin_pages(const void *ptr, uint32_t bytes)
{
    const uint32_t slot = ((const uint8_t *)ptr - ram_pages) / EGA128_PAGE_SIZE;
    const uint32_t count = bytes / EGA128_PAGE_SIZE;
    for (uint32_t i = slot; i < slot + count; ++i) {
        cache_pinned[i] = false;
        cache_dirty[i] = 1;  /* ARM writes bypass the guest dirty-bit path. */
    }
}

uint8_t __not_in_flash_func(ega128_pload8)(uint32_t addr)
{
    return *resident_byte(addr, false);
}

uint16_t __not_in_flash_func(ega128_pload16)(uint32_t addr)
{
    if ((addr & (EGA128_PAGE_SIZE - 1u)) <= EGA128_PAGE_SIZE - 2u) {
        uint16_t value;
        __builtin_memcpy(&value, resident_byte(addr, false), sizeof(value));
        return value;
    }
    return (uint16_t)ega128_pload8(addr) | ((uint16_t)ega128_pload8(addr + 1) << 8);
}

uint32_t __not_in_flash_func(ega128_pload32)(uint32_t addr)
{
    if ((addr & (EGA128_PAGE_SIZE - 1u)) <= EGA128_PAGE_SIZE - 4u) {
        uint32_t value;
        __builtin_memcpy(&value, resident_byte(addr, false), sizeof(value));
        return value;
    }
    return (uint32_t)ega128_pload8(addr) |
           ((uint32_t)ega128_pload8(addr + 1) << 8) |
           ((uint32_t)ega128_pload8(addr + 2) << 16) |
           ((uint32_t)ega128_pload8(addr + 3) << 24);
}

void __not_in_flash_func(ega128_pstore8)(uint32_t addr, uint8_t value)
{
    *resident_byte(addr, true) = value;
}

void __not_in_flash_func(ega128_pstore16)(uint32_t addr, uint16_t value)
{
    if ((addr & (EGA128_PAGE_SIZE - 1u)) <= EGA128_PAGE_SIZE - 2u) {
        __builtin_memcpy(resident_byte(addr, true), &value, sizeof(value));
        return;
    }
    ega128_pstore8(addr, (uint8_t)value);
    ega128_pstore8(addr + 1, (uint8_t)(value >> 8));
}

void __not_in_flash_func(ega128_pstore32)(uint32_t addr, uint32_t value)
{
    if ((addr & (EGA128_PAGE_SIZE - 1u)) <= EGA128_PAGE_SIZE - 4u) {
        __builtin_memcpy(resident_byte(addr, true), &value, sizeof(value));
        return;
    }
    ega128_pstore8(addr, (uint8_t)value);
    ega128_pstore8(addr + 1, (uint8_t)(value >> 8));
    ega128_pstore8(addr + 2, (uint8_t)(value >> 16));
    ega128_pstore8(addr + 3, (uint8_t)(value >> 24));
}


static uint8_t __not_in_flash_func(ega128_direct_read8)(uint32_t addr)
{
    return guest_ram_base[addr];
}

static uint16_t __not_in_flash_func(ega128_direct_read16)(uint32_t addr)
{
    return *(uint16_t *)(guest_ram_base + addr);
}

static uint32_t __not_in_flash_func(ega128_direct_read32)(uint32_t addr)
{
    return *(uint32_t *)(guest_ram_base + addr);
}

static void __not_in_flash_func(ega128_direct_write8)(uint32_t addr, uint8_t value)
{
    guest_ram_base[addr] = value;
}

static void __not_in_flash_func(ega128_direct_write16)(uint32_t addr, uint16_t value)
{
    *(uint16_t *)(guest_ram_base + addr) = value;
}

static void __not_in_flash_func(ega128_direct_write32)(uint32_t addr, uint32_t value)
{
    *(uint32_t *)(guest_ram_base + addr) = value;
}

static uint8_t *__not_in_flash_func(ega128_direct_guest_ptr)(uint32_t addr, bool write_access)
{
    (void)write_access;
    return guest_ram_base + addr;
}

static uint8_t *__not_in_flash_func(ega128_paged_guest_ptr)(uint32_t addr, bool write_access)
{
    return ega128_page_ptr(addr, NULL, write_access);
}

static uint8_t *__not_in_flash_func(ega128_direct_span_ptr)(uint32_t addr, uint32_t *span, bool write_access)
{
    (void)write_access;
    if (span) *span = 0x4000u - (addr & 0x3fffu);
    return guest_ram_base + addr;
}

static uint8_t *__not_in_flash_func(ega128_paged_span_ptr)(uint32_t addr, uint32_t *span, bool write_access)
{
    return ega128_page_ptr(addr, span, write_access);
}

ega128_read8_fn ega128_mem_read8 = ega128_direct_read8;
ega128_read16_fn ega128_mem_read16 = ega128_direct_read16;
ega128_read32_fn ega128_mem_read32 = ega128_direct_read32;
ega128_write8_fn ega128_mem_write8 = ega128_direct_write8;
ega128_write16_fn ega128_mem_write16 = ega128_direct_write16;
ega128_write32_fn ega128_mem_write32 = ega128_direct_write32;
ega128_guest_ptr_fn ega128_guest_ptr = ega128_direct_guest_ptr;
ega128_span_ptr_fn ega128_mem_span_ptr = ega128_direct_span_ptr;

void ega128_select_direct_backend(void)
{
    ega128_mem_read8 = ega128_direct_read8;
    ega128_mem_read16 = ega128_direct_read16;
    ega128_mem_read32 = ega128_direct_read32;
    ega128_mem_write8 = ega128_direct_write8;
    ega128_mem_write16 = ega128_direct_write16;
    ega128_mem_write32 = ega128_direct_write32;
    ega128_guest_ptr = ega128_direct_guest_ptr;
    ega128_mem_span_ptr = ega128_direct_span_ptr;
}

static void ega128_select_paged_backend(void)
{
    ega128_mem_read8 = ega128_pload8;
    ega128_mem_read16 = ega128_pload16;
    ega128_mem_read32 = ega128_pload32;
    ega128_mem_write8 = ega128_pstore8;
    ega128_mem_write16 = ega128_pstore16;
    ega128_mem_write32 = ega128_pstore32;
    ega128_guest_ptr = ega128_paged_guest_ptr;
    ega128_mem_span_ptr = ega128_paged_span_ptr;
}

bool ega128_paging_flush(void)
{
    if (!active) return true;

    for (uint32_t slot = 0; slot < cache_page_count; ++slot) {
        if (cache_page[slot] == INVALID_PAGE || (!cache_dirty[slot] && !cache_pinned[slot]))
            continue;
        if (!backing_write(cache_page[slot],
                           ram_pages + slot * EGA128_PAGE_SIZE))
            return false;
        cache_dirty[slot] = 0;
    }

    if (pagefile_open && f_sync(&pagefile) != FR_OK)
        return false;
    return true;
}

bool ega128_paging_active(void)
{
    return active;
}

uint8_t *ega128_paging_dirty_slots(void)
{
    return cache_dirty;
}

const char *ega128_paging_post_label(void)
{
    static char label[48];
#ifdef BOARD_M1
    const char *kind = (active && use_spi_psram) ? "SPI PSRAM" : "SWAP @ SD";
#else
    const char *kind = "SWAP @ SD";
#endif
    snprintf(label, sizeof(label), "%s: 8 MB [%u KB / %u pages]",
             kind, (unsigned)(ram_pages_size >> 10),
             (unsigned)cache_page_count);
    return label;
}

bool ega128_paging_init(void)
{
    cache_page_count = video_profile_page_cache_count();
    if (!cache_page_count || cache_page_count > CACHE_PAGE_COUNT_MAX)
        return false;
    nf_memset(cache_page, 0xff, sizeof(cache_page));
    nf_memset(cache_dirty, 0, sizeof(cache_dirty));
    nf_memset(cache_pinned, 0, sizeof(cache_pinned));
    nf_memset(backing_valid, 0, sizeof(backing_valid));
    nf_memset(ega128_resident_slots, 0, sizeof(ega128_resident_slots));
    nf_memset(ram_pages, 0, ram_pages_size);
    victim = 0;

#ifdef BOARD_M1
    psram_spi = psram_spi_init_clkdiv(pio1, -1, 2.4f, false);
    psram_write32(&psram_spi, 0x313373u, 0xDEADBEEFu);
    use_spi_psram = psram_read32(&psram_spi, 0x313373u) == 0xDEADBEEFu;
    PSRAM_AVAILABLE = use_spi_psram;
    if (use_spi_psram) {
        ega128_select_paged_backend();
        active = true;
        printf("guest-RAM paging: %u KiB cache -> SPI PSRAM\n", (unsigned)(ram_pages_size >> 10));
        return true;
    }
#endif

    FRESULT fr = f_open(&pagefile, "tmp/pagefile.sys",
                FA_READ | FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK)
        return false;
    fr = f_expand(&pagefile, EGA128_VIRTUAL_RAM_SIZE, 1);
    if (fr != FR_OK) {
        f_close(&pagefile);
        return false;
    }
    pagefile_open = true;
    ega128_select_paged_backend();
    active = true;
    printf("guest-RAM paging: %u KiB cache -> tmp/pagefile.sys\n", (unsigned)(ram_pages_size >> 10));
    return true;
}
#endif
