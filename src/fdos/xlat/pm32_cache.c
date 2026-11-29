/* PM32 coherent native cache. A native chain never calls the interpreter.
 * On each outer entry discard published links, then validate cached source
 * lazily on first entry to each region. Native stores cannot touch already
 * checked source pages (or any RM16 code page). Thus external writers do
 * not need a second hot write hook, and no full-cache scan is required.
 * As for RM16, guest code mutation must be synchronous on core0. */
#include "pm32_cache.h"
#if XLAT_PM32
#include "xlat_internal.h"
#include "xlat_write.h"
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (256u*1024u)
#endif
#define PM32_MAX_PHYS (16u*1024u*1024u)
#define PAGE_SIZE (1u<<PM32_PAGE_SHIFT)
#define WINDOW (2u*PAGE_SIZE)
#define MAX_CODE (24u*1024u)
#define REGION_SLOTS 64u
#define INDEX_SLOTS 1024u
#define HOT_SLOTS 256u
#define ALIGN4(n) (((n)+3u)&~3u)
_Static_assert(XLAT_CODE_BLOCK_SHIFT==6u && PM32_PAGE_SHIFT==12u,"RM16 page union");
_Static_assert(XLAT_PM32_ARENA_SIZE>=MAX_CODE+WINDOW,"PM32 arena too small");

typedef struct {
    uint32_t serial, pass, offset, end, lo, len, source;
} region_t;
typedef struct { uint32_t ip, serial, offset, slot; } index_t;
typedef struct { uint32_t ip; uint8_t hits, wait; } hot_t;
typedef struct {
    pm32_link_t links[PM32_LINK_SLOTS];
    index_t index[INDEX_SLOTS];
    hot_t hot[HOT_SLOTS];
    region_t regions[REGION_SLOTS];
    uint8_t pages[PM32_MAX_PHYS/PAGE_SIZE];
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
    _Alignas(4) uint8_t arena[XLAT_PM32_ARENA_SIZE];
} cache_t;
static cache_t *cache;
static bool disabled, active, flush_pending;
pm32_stats_t pm32_stats;

static uint32_t thumb(const void *p) { return (uint32_t)(uintptr_t)p|1u; }
static bool expired(const pm32_runtime_t *rt)
{
    return *rt->x.intr || (int32_t)(*rt->x.clock-rt->x.wall_deadline)>=0 || rt->x.budget<=0;
}
static unsigned index_hash(uint32_t ip)
{
    return (ip^(ip>>10)^(ip>>20))&(INDEX_SLOTS-1u);
}
static bool direct(const pm32_runtime_t *rt,uint32_t lo,uint32_t n)
{
    return n && ((lo<rt->x.mem_size && n<=rt->x.mem_size-lo) ||
                 (lo>=PM32_EXT_BASE && lo<rt->ext_end && n<=rt->ext_end-lo));
}
static void clear_cache(void)
{
    xlat_memset(cache->index,0,sizeof(cache->index));
    xlat_memset(cache->hot,0,sizeof(cache->hot));
    xlat_memset(cache->regions,0,sizeof(cache->regions));
    xlat_memset(cache->links,0,sizeof(cache->links));
    cache->cursor=cache->serial=cache->pass=cache->next_slot=0;
}
void pm32_cache_flush(void)
{
    if(active) { flush_pending=true; return; }
    if(cache) clear_cache();
    disabled=false;
}
void pm32_cache_release(void)
{
    /* Same allocation lifetime as RM16: release before the native pool
     * is reset, never while a trampoline frame is outstanding. */
    if(active) { flush_pending=true; return; }
    cache=NULL; disabled=flush_pending=false;
}
static bool ready(void)
{
    if(cache) return true;
    if(disabled) return false;
    cache=xlat_pm32_alloc(sizeof(*cache));
    if(!cache) { disabled=true; ++pm32_stats.alloc_failed; return false; }
    clear_cache(); cache->mem=NULL;
    if(!pm32_emit_trampoline(cache->trampoline,sizeof(cache->trampoline),&cache->tramp)) {
        cache=NULL; disabled=true; ++pm32_stats.alloc_failed; return false;
    }
    xlat_sync_code(cache->trampoline,cache->tramp.size);
    return true;
}
static void mark_source(uint32_t lo,uint32_t n)
{
    uint32_t first=lo>>PM32_PAGE_SHIFT,last=(lo+n-1u)>>PM32_PAGE_SHIFT;
    for(uint32_t i=first;i<=last;i++) cache->pages[i]=1;
}
static void begin_pages(const pm32_runtime_t *rt)
{
    const unsigned n=((rt->ext_end-1u)>>PM32_PAGE_SHIFT)+1u;
    xlat_memset(cache->pages,0,n);
    /* Eight RM16 bitmap bytes cover one 4 KiB page. The map also marks
     * HLE source; conservatively reject writes to any such page. */
    const unsigned low=XLAT_CODE_MAP_BYTES/8u;
    for(unsigned p=0;p<n && p<low;p++) {
        const uint8_t *m=xlat_code_map+p*8u;
        if(m[0]|m[1]|m[2]|m[3]|m[4]|m[5]|m[6]|m[7]) cache->pages[p]=1;
    }
}
static index_t *find_entry(uint32_t ip)
{
    index_t *e=&cache->index[index_hash(ip)];
    return e->serial && e->ip==ip && e->slot<REGION_SLOTS &&
        cache->regions[e->slot].serial==e->serial ? e : NULL;
}
static uint32_t lookup(pm32_runtime_t *rt,uint32_t ip)
{
    index_t *e=find_entry(ip);
    if(!e) return 0;
    region_t *r=&cache->regions[e->slot];
    if(r->pass!=cache->pass) {
        ++pm32_stats.checks; pm32_stats.checked_bytes+=r->len;
        if(!direct(rt,r->lo,r->len) || xlat_memcmp(rt->x.mem+r->lo,cache->arena+r->source,r->len)) {
            r->serial=0; ++pm32_stats.invalid; return 0;
        }
        mark_source(r->lo,r->len);
        r->pass=cache->pass;
    }
    const uint32_t code=thumb(cache->arena+e->offset);
    cache->links[pm32_link_slot(ip)]=(pm32_link_t){ip,code};
    return code;
}
static uint32_t refill(void *runtime,uint32_t ip)
{
    pm32_runtime_t *rt=runtime;
    if(!active||flush_pending||expired(rt)) return 0;
    const uint32_t code=lookup(rt,ip);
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
    uint32_t end=ip<rt->x.mem_size?rt->x.mem_size:rt->ext_end;
    if(!direct(rt,ip,1)) return false;
    const uint32_t base=ip&~(PAGE_SIZE-1u);
    uint32_t n=end-base; if(n>WINDOW)n=WINDOW;
    xlat_memcpy(cache->snapshot,rt->x.mem+base,n);
    if(!pm32_discover(cache->snapshot,n,base,ip,&cache->graph) ||
       !pm32_emit_region(cache->code,sizeof(cache->code),&cache->graph,&cache->ws,&cache->output)) return false;
    uint32_t lo=ip,hi=ip;
    for(unsigned i=0;i<cache->graph.count;i++) {
        const pm32_insn_t *in=&cache->graph.nodes[i].insn;
        if(in->ip<lo)lo=in->ip;
        if(in->ip+in->len>hi)hi=in->ip+in->len;
    }
    const uint32_t len=hi-lo,code_size=ALIGN4(cache->output.size),need=code_size+ALIGN4(len);
    if(need>sizeof(cache->arena)||!direct(rt,lo,len)||
       xlat_memcmp(rt->x.mem+lo,cache->snapshot+(lo-base),len)) return false;
    /* Serial wrap is practically unreachable, but never allow stale index
     * entries to become live again. No links have been executed yet. */
    if(cache->serial==UINT32_MAX) { clear_cache(); cache->pass=1; }
    uint32_t at=cache->cursor;
    if(need>sizeof(cache->arena)-at) at=0;
    const uint32_t slot=cache->next_slot++&(REGION_SLOTS-1u);
    for(unsigned i=0;i<REGION_SLOTS;i++) {
        region_t *r=&cache->regions[i];
        if(i==slot || (r->serial && r->offset<at+need && at<r->end)) evict(r);
    }
    xlat_memcpy(cache->arena+at,cache->code,cache->output.size);
    xlat_memcpy(cache->arena+at+code_size,cache->snapshot+(lo-base),len);
    xlat_sync_code(cache->arena+at,cache->output.size);
    region_t *r=&cache->regions[slot];
    *r=(region_t){++cache->serial,0,at,at+need,lo,len,at+code_size};
    /* Root published last so collisions cannot hide the entry we built. */
    for(unsigned i=cache->output.count;i>0;i--) {
        const pm32_native_entry_t *e=&cache->output.entries[i-1];
        cache->index[index_hash(e->eip)]=(index_t){e->eip,r->serial,at+e->offset,slot};
    }
    cache->cursor=at+need; ++pm32_stats.translations;
    return true;
}
uint32_t pm32_cache_begin(pm32_runtime_t *rt,bool *compile_allowed)
{
    if(active||!rt||!rt->x.mem||!rt->x.mem_size||rt->x.mem_size>0xa0000u||
       rt->ext_end<PM32_EXT_BASE||rt->ext_end>PM32_MAX_PHYS||!rt->x.clock||!rt->x.intr||
       expired(rt)||!direct(rt,rt->x.ip,1)||!ready()) return 0;
    if(cache->mem!=rt->x.mem||cache->low_end!=rt->x.mem_size||cache->ext_end!=rt->ext_end) {
        clear_cache(); cache->mem=rt->x.mem; cache->low_end=rt->x.mem_size; cache->ext_end=rt->ext_end;
    }
    /* Do not clear 2 KiB of links or rebuild the page map on a cold miss. */
    if(!find_entry(rt->x.ip)) {
        hot_t *h=&cache->hot[pm32_link_slot(rt->x.ip)];
        if(h->ip!=rt->x.ip) *h=(hot_t){.ip=rt->x.ip};
        if(h->wait) { --h->wait; return 0; }
        if(h->hits<2u) ++h->hits;
        if(h->hits<2u||!compile_allowed||!*compile_allowed||expired(rt)) return 0;
        *compile_allowed=false;
        uint32_t start=*rt->x.clock;
        const bool ok=compile(rt,rt->x.ip);
        pm32_stats.compile_us+=*rt->x.clock-start;
        if(!ok) { h->wait=32; ++pm32_stats.rejected; return 0; }
    }
    /* A fresh validation pass, not an epoch check on every native edge. */
    if(++cache->pass==0) { clear_cache(); cache->pass=1; }
    xlat_memset(cache->links,0,sizeof(cache->links));
    begin_pages(rt);
    rt->links=cache->links; rt->write_pages=cache->pages;
    rt->page_count=((rt->ext_end-1u)>>PM32_PAGE_SHIFT)+1u;
    rt->dispatch=thumb(cache->trampoline+cache->tramp.dispatch);
    rt->leave=thumb(cache->trampoline+cache->tramp.leave);
    rt->link_miss=refill;
    if(!pm32_runtime_ready(rt)) return 0;
    uint32_t code=lookup(rt,rt->x.ip);
    if(!code||expired(rt)) return 0;
    active=true; ++pm32_stats.entries;
    return code;
}
uint32_t pm32_cache_entry(void) { return active?thumb(cache->trampoline+cache->tramp.entry):0; }
void pm32_cache_end(void)
{
    active=false;
    if(flush_pending) { flush_pending=false; pm32_cache_flush(); }
}
#endif
