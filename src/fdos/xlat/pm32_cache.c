/* PM32 coherent native cache. A native chain never calls the interpreter.
 * At a new outer CPU context discard links and validate regions lazily.
 * Adjacent native chains with no intervening guest/host execution may share
 * this validation pass. Native stores cannot touch already checked source
 * pages (or any RM16 code page). Unknown external writers are safe because
 * every entry after XRIP or device service starts a fresh pass.
 * Guest code mutation must be synchronous on core0. */
#include "pm32_cache.h"
#if XLAT_PM32
#include "xlat_internal.h"
#if XLAT_PM32_PAGED
#include <stdlib.h>
#include "ega128_paging.h"
#include "xlat_flags.inl"
#include "xlat_platform.inl"
#else
#include "xlat_write.h"
#endif
#define PAGE_SIZE (1u<<PM32_PAGE_SHIFT)
#if XLAT_PM32_PAGED
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (12u*1024u)
#endif
#define PM32_MAX_PHYS EGA128_VIRTUAL_RAM_SIZE
#define WINDOW EGA128_PAGE_SIZE
#define MAX_CODE 6144u
#define REGION_SLOTS 32u
#define INDEX_SLOTS 128u
#define PAGED_HEAP_HEADROOM (8u*1024u)
_Static_assert(WINDOW==(1u<<PM32_PAGER_SHIFT),"resident slot ABI");
#else
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (256u*1024u)
#endif
#define PM32_MAX_PHYS (16u*1024u*1024u)
#define WINDOW (2u*PAGE_SIZE)
#define MAX_CODE (24u*1024u)
#define REGION_SLOTS 256u
#define INDEX_SLOTS 2048u
_Static_assert(XLAT_CODE_BLOCK_SHIFT==6u && PM32_PAGE_SHIFT==12u,"RM16 page union");
#endif
#define MIN_ARENA (MAX_CODE+WINDOW)
#define INDEX_WAYS 4u
#define HOT_SLOTS PM32_RESUME_SLOTS
#define HOT_THRESHOLD 8u
#define COMPILE_IDLE_MULTIPLIER 9u
#define COMPILE_CREDIT_MAX 32768
#define SRAM_HOT_HITS 32u
#define SRAM_SLOTS 2u
#define SRAM_TRAMP_BYTES 256u
#define PAGE_RM16 1u
#define PAGE_PM32 2u
/* At most REGION_SLOTS windows are validated during a native chain. */
#define PASS_PAGES (REGION_SLOTS*((WINDOW+PAGE_SIZE-1u)/PAGE_SIZE))
#define ALIGN4(n) (((n)+3u)&~3u)
_Static_assert(XLAT_PM32_ARENA_SIZE>=MIN_ARENA,"PM32 arena too small");

typedef struct {
    uint32_t serial, pass, offset, end, lo, len, source;
    uint8_t sram_slot, heat;
} region_t;
typedef struct { uint32_t ip, serial, offset, slot; } index_t;
typedef struct { uint32_t ip; uint8_t hits, wait; } hot_t;
typedef struct {
    pm32_link_t links[PM32_LINK_SLOTS];
    index_t index[INDEX_SLOTS];
    hot_t hot[HOT_SLOTS];
    /* Direct-mapped, non-authoritative published-entry tags. Collisions
     * can delay a branch cut, never authorize native execution. */
    uint32_t resume_tags[HOT_SLOTS];
    region_t regions[REGION_SLOTS];
    uint8_t pages[PM32_MAX_PHYS/PAGE_SIZE];
    uint16_t touched_pages[PASS_PAGES];
    uint8_t touched_links[PM32_LINK_SLOTS];
    unsigned n_pages, n_links;
    bool rm16_dirty;
    pm32_graph_t graph;
    pm32_native_workspace_t ws;
    pm32_native_region_t output;
    uint8_t snapshot[WINDOW];
    _Alignas(4) uint8_t code[MAX_CODE];
    _Alignas(4) uint8_t trampoline[256];
    pm32_trampoline_t tramp;
    uint32_t cursor, serial, pass, next_slot;
    uint8_t *mem;
    uint32_t low_end, ext_end;
    uint32_t arena_size;
    int32_t compile_credit;
    uint8_t *sram;
    uint32_t sram_slot_size;
    uint32_t sram_serial[SRAM_SLOTS];
    uint16_t sram_region[SRAM_SLOTS];
    unsigned sram_next;
    _Alignas(4) uint8_t arena[];
} cache_t;
#if XLAT_PM32_PAGED
bool pm32_paged_enabled = true;
static cache_t *paged_sram;
static uint32_t paged_sram_arena_size;

uintptr_t pm32_cache_reserve_sram(uintptr_t base, uintptr_t limit)
{
    const uintptr_t start=(base+7u)&~(uintptr_t)7u;
    limit&=~(uintptr_t)7u;
    if(start>=limit||limit-start<sizeof(cache_t)+MIN_ARENA)
        return base;

    const uint32_t room=(uint32_t)(limit-start-sizeof(cache_t))&~7u;
    paged_sram_arena_size=room<XLAT_PM32_ARENA_SIZE ? room : XLAT_PM32_ARENA_SIZE;
    paged_sram=(cache_t *)start;
    return (start+sizeof(cache_t)+paged_sram_arena_size+7u)&~(uintptr_t)7u;
}

static cache_t *alloc_paged_cache(uint32_t *arena_size)
{
    if(paged_sram) {
        *arena_size=paged_sram_arena_size;
        return paged_sram;
    }

    /* The 256 KiB video profiles use RAM_4_EXT for their page cache.
     * Try the heap on the first eligible PM32 entry, after PC devices have
     * started. Hold a separate allocation so JIT leaves room for DOS/OSD. */
    void *headroom=malloc(PAGED_HEAP_HEADROOM);
    if(!headroom)
        return NULL;
    cache_t *storage=malloc(sizeof(cache_t)+*arena_size);
    if(!storage&&*arena_size>MIN_ARENA) {
        *arena_size=MIN_ARENA;
        storage=malloc(sizeof(cache_t)+*arena_size);
    }
    free(headroom);
    return storage;
}
#endif
static cache_t *cache;
const uint32_t *pm32_resume_tags;
static bool disabled, active, flush_pending;
pm32_stats_t pm32_stats PM32_SRAM_DATA(stats) = {0};
#if XLAT_LOG
pm32_prof_t pm32_prof[PM32_PROF_SLOTS] PM32_SRAM_DATA(profile) = {0};
void pm32_profile_note(unsigned kind,uint32_t ip,uint32_t address,
                       const uint8_t *mem,uint32_t low_end,uint32_t ext_end)
{
    /* Do not let frequent XRIP chunk samples displace rare exit/reject keys. */
    const unsigned h=ip^(ip>>8)^(ip>>16)^kind;
    const unsigned slot=kind<=PM32_PROF_CODE?(h&15u):
                        kind==PM32_PROF_XRIP?24u+(h&7u):16u+(h&7u);
    pm32_prof_t *p=&pm32_prof[slot];
    if(!p->count||p->ip!=ip||p->kind!=kind) {
        pm32_stats.profile_lost+=p->count;
        uint32_t bytes=0;
        const uint32_t end=ip<low_end?low_end:ip>=PM32_EXT_BASE?ext_end:0;
        if(mem&&ip<end) for(unsigned i=0;i<4&&i<end-ip;i++)
            bytes|=(uint32_t)mem[ip+i]<<(8u*i);
        *p=(pm32_prof_t){.ip=ip,.address=address,.bytes=bytes,.kind=kind};
    }
    p->address=address; /* most recent access at this EIP */
    ++p->count;
}
#endif

static uint32_t thumb(const void *p) { return (uint32_t)(uintptr_t)p|1u; }
static bool expired(const pm32_runtime_t *rt)
{
    return *rt->x.intr || (int32_t)(*rt->x.clock-rt->x.wall_deadline)>=0 || rt->x.budget<=0;
}
static unsigned index_hash(uint32_t ip)
{
    return ((ip^(ip>>9)^(ip>>18)^(ip>>27))&((INDEX_SLOTS/INDEX_WAYS)-1u))*INDEX_WAYS;
}
static unsigned hot_hash(uint32_t ip)
{
    return (ip^(ip>>10)^(ip>>20))&(HOT_SLOTS-1u);
}
static const uint8_t *source_span(const pm32_runtime_t *rt,uint32_t lo,uint32_t n)
{
    if(!n || !((lo<rt->x.mem_size && n<=rt->x.mem_size-lo) ||
               (lo>=PM32_EXT_BASE && lo<rt->ext_end && n<=rt->ext_end-lo))) return NULL;
#if XLAT_PM32_PAGED
    const uint32_t off=lo&(WINDOW-1u);
    const uint32_t slot=rt->resident_slots[lo>>PM32_PAGER_SHIFT];
    if(!slot || n>WINDOW-off) return NULL;
    return rt->x.mem+(slot-1u)*WINDOW+off;
#else
    return rt->x.mem+lo;
#endif
}
static void clear_cache(void)
{
    xlat_memset(cache->index,0,sizeof(cache->index));
    xlat_memset(cache->hot,0,sizeof(cache->hot));
    xlat_memset(cache->resume_tags,0,sizeof(cache->resume_tags));
    xlat_memset(cache->regions,0,sizeof(cache->regions));
    xlat_memset(cache->links,0,sizeof(cache->links));
    xlat_memset(cache->pages,0,sizeof(cache->pages));
    cache->n_pages=cache->n_links=0;
    xlat_memset(cache->sram_serial,0,sizeof(cache->sram_serial));
    cache->sram_next=0;
    cache->rm16_dirty=!XLAT_PM32_PAGED;
    cache->cursor=cache->serial=cache->pass=cache->next_slot=0;
}
void pm32_cache_flush(void)
{
    if(active) { flush_pending=true; return; }
    if(cache) clear_cache();
    disabled=false;
}
bool pm32_cache_release(void)
{
    /* No native return addresses may point into memory returned to RM16. */
    if(active) { flush_pending=true; return false; }
    pm32_resume_tags=NULL;
#if XLAT_PM32_PAGED
    if(cache&&cache!=paged_sram) free(cache);
#endif
    cache=NULL; disabled=flush_pending=false;
    return true;
}
static bool ready(void)
{
    if(cache) return true;
    if(disabled) return false;
    /* Emission is position independent. Do not consume an arena if it fails. */
    _Alignas(4) uint8_t trampoline[256];
    pm32_trampoline_t tramp;
    if(!pm32_emit_trampoline(trampoline,sizeof(trampoline),&tramp)) {
        disabled=true; ++pm32_stats.init_failed; return false;
    }
    uint32_t arena_size=XLAT_PM32_ARENA_SIZE;
#if XLAT_PM32_PAGED
    cache=alloc_paged_cache(&arena_size);
#else
    cache=xlat_pm32_alloc(sizeof(*cache),MIN_ARENA,&arena_size);
#endif
    if(!cache) { disabled=true; ++pm32_stats.alloc_failed; return false; }
    cache->arena_size=arena_size;
#if XLAT_PM32_PAGED
    cache->sram=NULL;
    cache->sram_slot_size=0;
#else
    uint32_t sram_size=0;
    cache->sram=xlat_pm32_sram(&sram_size);
    if(sram_size<SRAM_TRAMP_BYTES+SRAM_SLOTS*128u) cache->sram=NULL;
    cache->sram_slot_size=cache->sram?((sram_size-SRAM_TRAMP_BYTES)/SRAM_SLOTS)&~3u:0;
#endif
    cache->compile_credit=0;
    clear_cache(); cache->mem=NULL;
    cache->tramp=tramp;
    uint8_t *dst=cache->sram?cache->sram:cache->trampoline;
    xlat_memcpy(dst,trampoline,tramp.size);
    xlat_sync_code(dst,cache->tramp.size);
    pm32_resume_tags=cache->resume_tags;
    return true;
}
uint32_t pm32_cache_arena_size(void) { return cache?cache->arena_size:0; }
void pm32_cache_credit(uint32_t us)
{
    if(!cache) return;
    int64_t credit=(int64_t)cache->compile_credit+us;
    cache->compile_credit=credit>COMPILE_CREDIT_MAX?COMPILE_CREDIT_MAX:(int32_t)credit;
}
static uint8_t *trampoline_base(void)
{
    return cache->sram?cache->sram:cache->trampoline;
}
static uint8_t *sram_slot_base(unsigned slot)
{
    return cache->sram+SRAM_TRAMP_BYTES+slot*cache->sram_slot_size;
}
void pm32_cache_rm16_changed(void)
{
    /* Called only by the RM16 map owner, on core0, at publication or reset. */
    if(cache) cache->rm16_dirty=true;
}
static bool mark_source(uint32_t lo,uint32_t n)
{
    uint32_t first=lo>>PM32_PAGE_SHIFT,last=(lo+n-1u)>>PM32_PAGE_SHIFT;
    for(uint32_t i=first;i<=last;i++) {
        if(!(cache->pages[i]&PAGE_PM32)) {
            /* A continued pass can retain pages of evicted regions. Refuse
             * publication if its bounded journal is full. */
            if(cache->n_pages==PASS_PAGES) return false;
            cache->touched_pages[cache->n_pages++]=(uint16_t)i;
            cache->pages[i]|=PAGE_PM32;
        }
    }
    return true;
}
static void clear_published_links(void)
{
    for(unsigned i=0;i<cache->n_links;i++)
        cache->links[cache->touched_links[i]].code=0;
    cache->n_links=0;
}
static void begin_pass(void)
{
    /* Only reset links and PM32 source pages actually published in the
     * previous pass. RM16 protection survives until its owner changes it. */
    clear_published_links();
    for(unsigned i=0;i<cache->n_pages;i++)
        cache->pages[cache->touched_pages[i]]&=(uint8_t)~PAGE_PM32;
    cache->n_pages=0;
#if !XLAT_PM32_PAGED
    if(!cache->rm16_dirty) return;
    /* Eight RM16 bitmap bytes cover one 4 KiB page, including HLE. */
    for(unsigned p=0;p<XLAT_CODE_MAP_BYTES/8u;p++) {
        const uint8_t *m=xlat_code_map+p*8u;
        cache->pages[p]=(m[0]|m[1]|m[2]|m[3]|m[4]|m[5]|m[6]|m[7])?PAGE_RM16:0;
    }
    cache->rm16_dirty=false;
#endif
}
static bool index_live(const index_t *e)
{
    return e->serial && e->slot<REGION_SLOTS &&
           cache->regions[e->slot].serial==e->serial;
}
static index_t *find_entry(uint32_t ip)
{
    index_t *set=&cache->index[index_hash(ip)];
    for(unsigned i=0;i<INDEX_WAYS;i++)
        if(set[i].ip==ip && index_live(&set[i])) return &set[i];
    return NULL;
}
/* The hint is cheap on a negative branch probe, and must still be backed
 * by the live index. Neither this nor the admission probe validates bytes. */
bool pm32_cache_resume_live(uint32_t ip)
{
    if(!cache||active||ip>=PM32_MAX_PHYS) return false;
    uint32_t *tag=&cache->resume_tags[hot_hash(ip)];
    if(*tag!=ip+1u) return false;
    if(find_entry(ip)) return true;
    *tag=0;
    return false;
}
bool pm32_cache_has_entry(uint32_t ip)
{
    return cache&&!active&&ip<PM32_MAX_PHYS&&find_entry(ip)!=NULL;
}
bool pm32_cache_probe(const uint8_t *mem,uint32_t low_end,uint32_t ext_end,
                      uint32_t ip,bool can_compile)
{
    if(active||disabled) return false;
    if(ip>=low_end&&(ip<PM32_EXT_BASE||ip>=ext_end)) return false;
    if(!cache||cache->mem!=mem||cache->low_end!=low_end||cache->ext_end!=ext_end)
        return true; /* normal begin owns allocation/rebinding */
    const unsigned hash=hot_hash(ip);
    if(cache->resume_tags[hash]==ip+1u) return true; /* begin checks liveness */
    if(find_entry(ip)) { cache->resume_tags[hash]=ip+1u; return true; }
    hot_t *h=&cache->hot[hash];
    if(h->ip!=ip) *h=(hot_t){.ip=ip};
    if(h->wait) { --h->wait; return false; }
    if(h->hits+1u<HOT_THRESHOLD||!can_compile||cache->compile_credit<0) {
        if(h->hits<HOT_THRESHOLD) ++h->hits;
        return false;
    }
    /* begin consumes this sample and performs all remaining checks. */
    return true;
}
static void put_entry(index_t value)
{
    cache->resume_tags[hot_hash(value.ip)]=value.ip+1u;
    index_t *set=&cache->index[index_hash(value.ip)], *free_slot=NULL, *oldest=set;
    for(unsigned i=0;i<INDEX_WAYS;i++) {
        index_t *e=&set[i];
        if(e->ip==value.ip && index_live(e)) { *e=value; return; }
        if(!index_live(e) && !free_slot) free_slot=e;
        if(e->serial<oldest->serial) oldest=e;
    }
    *(free_slot?free_slot:oldest)=value;
}
/* All PM32 code is position independent: local edges are relative, external
 * edges use rt->dispatch/leave, helpers use absolute firmware addresses.
 * Copy only at an outer entry. Drop published links before replacing live
 * SRAM code, including when continuing the same validation pass. */
static void promote(pm32_runtime_t *rt,region_t *r,unsigned region)
{
    if(!cache->sram||r->sram_slot||active||r->end-r->offset>cache->sram_slot_size)
        return;
    if(r->heat<SRAM_HOT_HITS) ++r->heat;
    if(r->heat<SRAM_HOT_HITS||expired(rt)) return;
    unsigned slot=cache->sram_next;
    for(unsigned i=0;i<SRAM_SLOTS;i++) {
        if(!cache->sram_serial[i]||
           cache->regions[cache->sram_region[i]].serial!=cache->sram_serial[i]) { slot=i; break; }
    }
    if(cache->sram_serial[slot]) {
        region_t *old=&cache->regions[cache->sram_region[slot]];
        if(old->serial==cache->sram_serial[slot]) {
            clear_published_links();
            old->sram_slot=0; old->heat=0;
        }
    }
    uint32_t start=*rt->x.clock;
    uint8_t *dst=sram_slot_base(slot);
    const uint32_t size=r->source-r->offset;
    /* The source snapshot is immutable and fits in the same slot.
     * Avoid reading both sides of a source comparison from PSRAM. */
    xlat_memcpy(dst,cache->arena+r->offset,size+r->len);
    xlat_sync_code(dst,size);
    cache->sram_serial[slot]=r->serial;
    cache->sram_region[slot]=(uint16_t)region;
    cache->sram_next=(slot+1u)%SRAM_SLOTS;
    r->sram_slot=(uint8_t)(slot+1u);
    r->heat=0;
    ++pm32_stats.sram_promotions;
    pm32_stats.sram_copy_us+=*rt->x.clock-start;
}
static uint32_t lookup_entry(pm32_runtime_t *rt,uint32_t ip,const index_t *e)
{
    if(!e) return 0;
    region_t *r=&cache->regions[e->slot];
    if(r->pass!=cache->pass) {
        const uint8_t *src=source_span(rt,r->lo,r->len);
#if XLAT_PM32_PAGED
        /* A guest-page eviction only removes its SRAM address. Keep the
         * translation until resident source bytes prove it has changed. */
        if(!src) return 0;
#endif
        ++pm32_stats.checks; pm32_stats.checked_bytes+=r->len;
        const uint8_t *source=r->sram_slot
            ? sram_slot_base(r->sram_slot-1u)+(r->source-r->offset)
            : cache->arena+r->source;
        if(!src || xlat_memcmp(src,source,r->len)) {
            r->serial=0; ++pm32_stats.invalid; return 0;
        }
        if(!mark_source(r->lo,r->len)) return 0;
        r->pass=cache->pass;
    }
    promote(rt,r,e->slot);
    const uint32_t code=r->sram_slot
        ? thumb(sram_slot_base(r->sram_slot-1u)+(e->offset-r->offset))
        : thumb(cache->arena+e->offset);
    if(r->sram_slot) ++pm32_stats.sram_hits;
    const unsigned slot=pm32_link_slot(ip);
    if(!cache->links[slot].code)
        cache->touched_links[cache->n_links++]=(uint8_t)slot;
    cache->links[slot]=(pm32_link_t){ip,code};
    return code;
}
static uint32_t refill(void *runtime,uint32_t ip)
{
    pm32_runtime_t *rt=runtime;
    if(!active||flush_pending||expired(rt)) return 0;
    const uint32_t code=lookup_entry(rt,ip,find_entry(ip));
    if(code) ++pm32_stats.refills; else ++pm32_stats.misses;
    return code;
}
static void evict(region_t *r)
{
    if(r->serial) { r->serial=0; ++pm32_stats.evicted; }
}
/* Only called before entry to native code: never overwrite live return
 * addresses. Compilation uses a private snapshot, not live x86 bytes. */
static bool compile(pm32_runtime_t *rt,uint32_t ip)
{
    const uint32_t end=ip<rt->x.mem_size?rt->x.mem_size:rt->ext_end;
    if(ip>=end) return false;
    const uint32_t base=ip&~((XLAT_PM32_PAGED?WINDOW:PAGE_SIZE)-1u);
    uint32_t n=end-base; if(n>WINDOW)n=WINDOW;
    const uint8_t *src=source_span(rt,base,n);
    if(!src) return false;
    /* A root which cannot enter the native backend must not copy a full
     * window or build an otherwise unreachable instruction graph.
     * Decode again from the snapshot below before publishing any code. */
    pm32_insn_t first;
    const uint32_t offset=ip-base;
    size_t available=n-offset;
    if(available>15u) available=15u;
    if(!pm32_decode(src+offset,available,ip,&first)) {
#if XLAT_LOG
        ++pm32_stats.reject_decode;
        pm32_profile_note(PM32_PROF_DECODE,ip,0,rt->x.mem,rt->x.mem_size,rt->ext_end);
#endif
        return false;
    }
    if(!pm32_native_supported(&first)) {
#if XLAT_LOG
        ++pm32_stats.reject_native;
        pm32_profile_note(PM32_PROF_BACKEND,ip,0,rt->x.mem,rt->x.mem_size,rt->ext_end);
#endif
        return false;
    }
    xlat_memcpy(cache->snapshot,src,n);
    if(!pm32_discover(cache->snapshot,n,base,ip,&cache->graph) ||
       !pm32_emit_region(cache->code,sizeof(cache->code),&cache->graph,&cache->ws,&cache->output)) return false;
    uint32_t lo=ip,hi=ip;
    for(unsigned i=0;i<cache->graph.count;i++) {
        const pm32_insn_t *in=&cache->graph.nodes[i].insn;
        if(in->ip<lo)lo=in->ip;
        if(in->ip+in->len>hi)hi=in->ip+in->len;
    }
    const uint32_t len=hi-lo,code_size=ALIGN4(cache->output.size);
    src=source_span(rt,lo,len);
    if(!src) return false;
    /* dos_api_memcmp uses its word loop only when both pointers have the
     * same low two bits. Preserve the guest source alignment in PSRAM and
     * in any aligned SRAM mirror; leave the ARM entry four-byte aligned. */
    const uint32_t source_off=code_size+((uintptr_t)src&3u);
    const uint32_t need=ALIGN4(source_off+len);
    if(need>cache->arena_size||
       xlat_memcmp(src,cache->snapshot+(lo-base),len)) return false;
    /* Serial wrap is practically unreachable, but never allow stale index
     * entries to become live again. No links have been executed yet. */
    if(cache->serial==UINT32_MAX) { clear_cache(); cache->pass=1; }
    uint32_t at=cache->cursor;
    if(need>cache->arena_size-at) at=0;
    /* Reuse invalid/overwritten descriptors before evicting another region. */
    uint32_t slot=cache->next_slot;
    bool free_slot=false;
    for(unsigned k=0;k<REGION_SLOTS;k++) {
        const unsigned i=(cache->next_slot+k)&(REGION_SLOTS-1u);
        region_t *r=&cache->regions[i];
        if(r->serial && r->offset<at+need && at<r->end) evict(r);
        if(!r->serial && !free_slot) { slot=i; free_slot=true; }
    }
    if(!free_slot) evict(&cache->regions[slot]);
    cache->next_slot=(slot+1u)&(REGION_SLOTS-1u);
    xlat_memcpy(cache->arena+at,cache->code,cache->output.size);
    xlat_memcpy(cache->arena+at+source_off,cache->snapshot+(lo-base),len);
    xlat_sync_code(cache->arena+at,cache->output.size);
    region_t *r=&cache->regions[slot];
    *r=(region_t){.serial=++cache->serial,.offset=at,.end=at+need,
                  .lo=lo,.len=len,.source=at+source_off};
    /* Root published last so collisions cannot hide the entry we built. */
    for(unsigned i=cache->output.count;i>0;i--) {
        const pm32_native_entry_t *e=&cache->output.entries[i-1];
        put_entry((index_t){e->eip,r->serial,at+e->offset,slot});
    }
    cache->cursor=at+need; ++pm32_stats.translations;
    return true;
}
static uint32_t begin(pm32_runtime_t *rt,bool *compile_allowed,bool continuation)
{
    if(active||!rt||!rt->x.mem||!rt->x.mem_size||rt->x.mem_size>0xa0000u||
#if XLAT_PM32_PAGED
       !rt->resident_slots||!rt->dirty_slots||
#endif
       rt->ext_end<PM32_EXT_BASE||rt->ext_end>PM32_MAX_PHYS||!rt->x.clock||!rt->x.intr||
       expired(rt)||!source_span(rt,rt->x.ip,1)||
       (rt->x.lazy_op&XLAT_LAZY_PENDING)||!ready()) return 0;
    if(cache->mem!=rt->x.mem||cache->low_end!=rt->x.mem_size||cache->ext_end!=rt->ext_end) {
        clear_cache(); cache->mem=rt->x.mem; cache->low_end=rt->x.mem_size; cache->ext_end=rt->ext_end;
        continuation=false;
    }
    /* Do not clear 2 KiB of links or rebuild the page map on a cold miss. */
    index_t *root=find_entry(rt->x.ip);
    if(!root) {
        const unsigned hash=hot_hash(rt->x.ip);
        if(cache->resume_tags[hash]==rt->x.ip+1u) cache->resume_tags[hash]=0;
        hot_t *h=&cache->hot[hash];
        if(h->ip!=rt->x.ip) *h=(hot_t){.ip=rt->x.ip};
        if(h->wait) { --h->wait; return 0; }
        if(h->hits<HOT_THRESHOLD) ++h->hits;
        if(h->hits<HOT_THRESHOLD||!compile_allowed||!*compile_allowed||
           !(rt->x.eflags&0x200u)||expired(rt)) return 0;
        const uint32_t start=*rt->x.clock;
        /* Earn credit only from executed guest CPU work, not from wall
         * time spent in video, sound, I/O or a stopped emulator. */
        if(cache->compile_credit<0) return 0;
        *compile_allowed=false;
        h->hits=0; /* evicted/invalidated roots must become hot again */
        /* The ring compiler may evict a region or reuse its SRAM mirror.
         * No published pointer may survive this, but checked source pages
         * remain protected until the next fresh pass. */
        if(continuation) clear_published_links();
        const bool ok=compile(rt,rt->x.ip);
        const uint32_t elapsed=*rt->x.clock-start;
        int64_t credit=(int64_t)cache->compile_credit-(int64_t)elapsed*COMPILE_IDLE_MULTIPLIER;
        cache->compile_credit=credit<INT32_MIN?INT32_MIN:(int32_t)credit;
        pm32_stats.compile_us+=elapsed;
        if(!ok) { h->wait=32; ++pm32_stats.rejected; return 0; }
        root=find_entry(rt->x.ip);
    }
    /* Only an explicit adjacent native continuation may retain validation.
     * If the page journal is nearly full, reset at this safe boundary. */
    if(continuation&&cache->pass&&!cache->rm16_dirty&&cache->n_pages<PASS_PAGES-1u) {
        ++pm32_stats.pass_reuses;
    } else {
        /* A pass wrap clears the index: discard the saved pointer. */
        if(++cache->pass==0) { clear_cache(); cache->pass=1; return 0; }
        begin_pass();
    }
    rt->links=cache->links; rt->write_pages=cache->pages;
    rt->page_count=((rt->ext_end-1u)>>PM32_PAGE_SHIFT)+1u;
    rt->dispatch=thumb(trampoline_base()+cache->tramp.dispatch);
    rt->leave=thumb(trampoline_base()+cache->tramp.leave);
    rt->link_miss=refill;
    if(!pm32_runtime_ready(rt)) return 0;
    uint32_t code=lookup_entry(rt,rt->x.ip,root);
    if(!code||expired(rt)) return 0;
    active=true; ++pm32_stats.entries;
    return code;
}
uint32_t pm32_cache_begin(pm32_runtime_t *rt,bool *compile_allowed)
{
    return begin(rt,compile_allowed,false);
}
uint32_t pm32_cache_continue(pm32_runtime_t *rt,bool *compile_allowed)
{
    return begin(rt,compile_allowed,true);
}
uint32_t pm32_cache_entry(void) { return active?thumb(trampoline_base()+cache->tramp.entry):0; }
void pm32_cache_end(void)
{
    active=false;
    if(flush_pending) { flush_pending=false; pm32_cache_flush(); }
}
#endif
