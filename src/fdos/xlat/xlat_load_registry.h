/* Pending executable-image discovery. Included by xlat_cache.c only.
 * Registration does not imply execution. Ordinary reads may contain data.
 * All calls run on core0; no generated ARM pointer depends on these records. */
#define XLAT_LOAD_SLOTS 16u
#define XLAT_LOAD_LIMIT 0x100000u

typedef struct { uint32_t lo, hi; uint8_t kind; } loaded_range_t;
static loaded_range_t loaded[XLAT_LOAD_SLOTS];
static loaded_range_t loaded_exec;
static uint32_t loaded_key;
static unsigned loaded_next;
bool xlat_load_exec_pending;
uint8_t xlat_load_pages[128];
#if XLAT_LOG
static uint32_t load_registered[3], load_consumed[3], load_dropped,
                load_deferred, load_attempted, load_regions, load_us;
#endif

static bool load_bounds(uint32_t lo, uint32_t size)
{
    return size && lo < XLAT_LOAD_LIMIT && size <= XLAT_LOAD_LIMIT - lo;
}

static void load_rebuild_pages(void)
{
    memset(xlat_load_pages, 0, sizeof(xlat_load_pages));
    for (unsigned i = 0; i < XLAT_LOAD_SLOTS; ++i) {
        const loaded_range_t *r = &loaded[i];
        if (r->hi <= r->lo)
            continue;
        for (uint32_t p = r->lo >> 10; p <= (r->hi - 1u) >> 10; ++p)
            xlat_load_pages[p >> 3] |= (uint8_t)(1u << (p & 7u));
    }
}

static int load_find(uint32_t linear)
{
    /* Newest registration wins on overlap. */
    for (unsigned n = 0; n < XLAT_LOAD_SLOTS; ++n) {
        unsigned i = (loaded_next + XLAT_LOAD_SLOTS - 1u - n) % XLAT_LOAD_SLOTS;
        if (loaded[i].lo <= linear && linear < loaded[i].hi)
            return (int)i;
    }
    return -1;
}

bool xlat_load_target(uint32_t linear)
{
    return load_find(linear) >= 0;
}

void xlat_load_reset(void)
{
    memset(loaded, 0, sizeof(loaded));
    memset(xlat_load_pages, 0, sizeof(xlat_load_pages));
    xlat_load_exec_pending = false;
    loaded_next = 0;
}

void xlat_load_register(uint32_t lo, uint32_t size, unsigned kind)
{
    if (!load_bounds(lo, size) || kind > XLAT_LOAD_READ)
        return;
    const uint32_t hi = lo + size;
#if XLAT_LOG
    ++load_registered[kind];
#endif
    /* Replace the same buffer instead of retaining repeated stale entries.
     * Partial overlaps are removed rather than combining unrelated data. */
    for (unsigned i = 0; i < XLAT_LOAD_SLOTS; ++i)
        if (loaded[i].hi && lo < loaded[i].hi && loaded[i].lo < hi)
            loaded[i].hi = 0;
    unsigned slot = loaded_next;
    for (unsigned n = 0; n < XLAT_LOAD_SLOTS; ++n) {
        const unsigned i = (loaded_next + n) % XLAT_LOAD_SLOTS;
        if (!loaded[i].hi) {
            slot = i;
            break;
        }
    }
#if XLAT_LOG
    if (loaded[slot].hi)
        ++load_dropped;
#endif
    loaded[slot] = (loaded_range_t){lo, hi, (uint8_t)kind};
    loaded_next = (slot + 1u) % XLAT_LOAD_SLOTS;
    load_rebuild_pages();
}

void xlat_load_exec(uint32_t lo, uint32_t size, uint32_t key)
{
    const uint32_t entry = ((key >> 16) << 4) + (uint16_t)key;
    if (!load_bounds(lo, size) || entry - lo >= size)
        return;
    loaded_exec = (loaded_range_t){lo, lo + size, XLAT_LOAD_EXEC};
    loaded_key = key;
    xlat_load_exec_pending = true;
#if XLAT_LOG
    ++load_registered[XLAT_LOAD_EXEC];
#endif
}

static void load_forget(uint32_t lo, uint32_t len)
{
    if (!len || lo >= XLAT_LOAD_LIMIT)
        return;
    const uint32_t hi = len > XLAT_LOAD_LIMIT - lo ? XLAT_LOAD_LIMIT : lo + len;
    bool changed = false;
    if (xlat_load_exec_pending && lo < loaded_exec.hi && loaded_exec.lo < hi)
        xlat_load_exec_pending = false;
    for (unsigned i = 0; i < XLAT_LOAD_SLOTS; ++i) {
        if (loaded[i].hi && lo < loaded[i].hi && loaded[i].lo < hi) {
            loaded[i].hi = 0;
            changed = true;
        }
    }
    if (changed)
        load_rebuild_pages();
}
