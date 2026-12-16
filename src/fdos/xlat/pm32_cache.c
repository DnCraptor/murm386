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
#include "xlat_write.h"
#ifndef PM32_COMPACT_MAX_BYTES
#define PM32_COMPACT_MAX_BYTES (64u*1024u)
#endif
/* Copy budget of one placement: what the evictions it avoids are worth.
 * Measured on RP2350 (PMB4 log): a translation costs ~4 ms of compile,
 * relocation ~0.12 ms/KiB. A victim reused in two passes (LRU-2) is
 * likely recompiled: worth HOT bytes; one used once: COLD bytes. The
 * total never exceeds PM32_COMPACT_MAX_BYTES. Assumptions, tune by
 * PMBENCH v2 (PM32D, PM32V, PM32R compile_us). */
#ifndef PM32_COMPACT_HOT_BYTES
#define PM32_COMPACT_HOT_BYTES (16u*1024u)
#endif
#ifndef PM32_COMPACT_COLD_BYTES
#define PM32_COMPACT_COLD_BYTES (2u*1024u)
#endif
#if PM32_COMPACT_MAX_BYTES
#include "pm32_compact.h"
#endif
#if XLAT_MPU
#include "pm32_mpu.h"
#endif
#include "stream_trace.h"
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (256u*1024u)
#endif
#define PM32_MAX_PHYS (16u*1024u*1024u)
#define PAGE_SIZE (1u<<PM32_PAGE_SHIFT)
#define WINDOW (2u*PAGE_SIZE)
#define MAX_CODE (24u*1024u)
#define MIN_ARENA (MAX_CODE+WINDOW)
#define REGION_SLOTS 256u
#define INDEX_SLOTS 2048u
#define INDEX_WAYS 4u
#define HOT_SLOTS PM32_RESUME_SLOTS
#define HOT_THRESHOLD PM32_HOT_THRESHOLD
#define COMPILE_IDLE_MULTIPLIER 9u
#define COMPILE_CREDIT_MAX 32768
#define SRAM_HOT_HITS 32u
/* A root inside a live region's span which is not one of its entries is
 * mostly a one-off resume point (an XRIP chunk boundary, a side exit). Let
 * XRIP run on to a published entry; translate it only once it recurs. */
#define COVERED_HITS 4u
#define COVERED_WAIT 8u
#define SRAM_SLOTS 2u
#define SRAM_TRAMP_BYTES 256u
#define PAGE_RM16 1u
#define PAGE_PM32 2u
/* A region is confined to WINDOW (two pages). At most REGION_SLOTS
 * distinct regions can be validated during one native chain. */
#define PASS_PAGES (REGION_SLOTS*2u)
#define ALIGN4(n) (((n)+3u)&~3u)
_Static_assert(XLAT_CODE_BLOCK_SHIFT==6u && PM32_PAGE_SHIFT==12u,"RM16 page union");
_Static_assert(XLAT_PM32_ARENA_SIZE>=MIN_ARENA,"PM32 arena too small");

typedef struct {
    uint32_t serial, pass, offset, end, lo, len, source;
    uint32_t previous_pass; /* second most recent validated use */
#if XLAT_LOG
    uint32_t root;          /* compiled entry EIP, for PM32X */
#endif
    uint8_t sram_slot, heat, segmented, has_call_ret;
#if XLAT_MPU
    uint8_t mpu_slot, mpu_heat;
    uint32_t mpu_token;
#endif
} region_t;
/* Kept links. A fresh pass normally discards every link, because XRIP and
 * device service may have written guest code since the last check. A link
 * into a region whose whole source is write-protected (MPU token still
 * trusted) is still exact if no protection was revoked since: it survives,
 * and so do the checked source pages, so that native stores keep refusing
 * them. Any revocation, RM16 change, a half-full page journal, compile,
 * compaction, SRAM replacement or a model switch drops all of them. */
#if XLAT_MPU
#define PM32_STICKY 1
static bool region_protected(const region_t *r)
{
    return r->mpu_token && pm32_mpu_trusted(r->mpu_slot,r->mpu_token);
}
static uint32_t protect_epoch(void) { return pm32_mpu_revocations; }
#elif defined(XLAT_HOST_TEST)
#define PM32_STICKY 1
bool (*pm32_test_protected)(uint32_t lo,uint32_t len);
uint32_t pm32_test_revocations;
static bool region_protected(const region_t *r)
{
    return pm32_test_protected && pm32_test_protected(r->lo,r->len);
}
static uint32_t protect_epoch(void) { return pm32_test_revocations; }
#else
#define PM32_STICKY 0
#endif
/* Entry offsets are relative to their region, not to the PSRAM arena. */
typedef struct { uint32_t ip, serial, entry, slot; } index_t;
typedef struct { uint32_t ip; uint8_t hits, wait, covered; } hot_t;
typedef struct {
    pm32_link_t links[PM32_LINK_SLOTS];
    index_t index[INDEX_SLOTS];
    hot_t hot[HOT_SLOTS];
    /* Direct-mapped, non-authoritative published-entry tags. Collisions
     * can delay a branch cut, never authorize native execution. */
    uint32_t resume_tags[HOT_SLOTS];
    region_t regions[REGION_SLOTS];
#if XLAT_LOG
    /* PM32X: roots compiled before, direct-mapped (collisions forget).
     * Value root+1; class of the last eviction: 0 live, 1 cold, 2 hot. */
    uint32_t seen_root[512];
    uint8_t seen_class[512];
#endif
    /* Address-ordered live slots; invalidations are removed at allocation. */
    uint8_t order[REGION_SLOTS];
    unsigned n_order;
    uint8_t pages[PM32_MAX_PHYS/PAGE_SIZE];
    uint16_t touched_pages[PASS_PAGES];
    uint8_t touched_links[PM32_LINK_SLOTS];
#if PM32_STICKY
    /* Region slot+1 of a link that may survive a fresh pass, else 0. */
    uint16_t link_owner[PM32_LINK_SLOTS];
    uint32_t sticky_epoch; /* protection epoch at the start of this pass */
#endif
    unsigned n_pages, n_links;
    bool rm16_dirty, segmented;
    uint8_t sram_next; /* two mirror slots, fits alongside the flags */
#if XLAT_PM32_POLL_AB
    bool preset;
#endif
    pm32_graph_t graph;
    pm32_native_workspace_t ws;
    pm32_native_region_t output;
    uint8_t snapshot[WINDOW];
    _Alignas(4) uint8_t code[MAX_CODE];
    _Alignas(4) uint8_t trampoline[256];
    pm32_trampoline_t tramp;
    uint32_t serial, pass;
#if XLAT_MPU
    uint32_t mpu_epoch;
#endif
    uint8_t *mem;
    uint32_t low_end, ext_end;
    uint32_t arena_size;
    int32_t compile_credit;
    uint8_t *sram;
    uint32_t sram_slot_size;
    uint32_t sram_serial[SRAM_SLOTS];
    uint16_t sram_region[SRAM_SLOTS];
    uint32_t pending_exit; /* guest EIP + 1, never a native pointer */
    _Alignas(4) uint8_t arena[];
} cache_t;
static cache_t *cache;
const uint32_t *pm32_resume_tags;
#if XLAT_MPU
static bool disabled, flush_pending;
static volatile bool active; /* observed by the synchronous fault handler */
#else
static bool disabled, active, flush_pending;
#endif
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
/* Spread colliding keys over independent alternate sets. The odd
 * displacement always selects a different set, including for EIP 0. */
static unsigned index_alternate(uint32_t key,unsigned primary)
{
    const unsigned mix=(key*2654435761u)>>23;
    return primary^(((mix|1u)*INDEX_WAYS)&(INDEX_SLOTS-1u));
}
static unsigned hot_hash(uint32_t ip)
{
    return (ip^(ip>>10)^(ip>>20))&(HOT_SLOTS-1u);
}
static bool direct(const pm32_runtime_t *rt,uint32_t lo,uint32_t n)
{
    return n && ((lo<rt->x.mem_size && n<=rt->x.mem_size-lo) ||
                 (lo>=PM32_EXT_BASE && lo<rt->ext_end && n<=rt->ext_end-lo));
}
#if XLAT_MPU
bool pm32_mpu_fault_safe(uint32_t lo,uint32_t hi)
{
    if(!active) return true;
    if(!cache || cache->mem!=(uint8_t *)(uintptr_t)PM32_MPU_BASE ||
       lo<PM32_MPU_BASE || hi>PM32_MPU_END || hi<=lo) return false;
    /* All ordinary PM32 stores (including string/FPU/system stores) already
     * preflight this map. A fault in an unpublished region is restartable;
     * never resume a chain after a write to its checked source. */
    const uint32_t first=(lo-PM32_MPU_BASE)>>PM32_PAGE_SHIFT;
    const uint32_t last=(hi-1u-PM32_MPU_BASE)>>PM32_PAGE_SHIFT;
    for(uint32_t i=first;i<=last;i++)
        if(cache->pages[i]&PAGE_PM32) return false;
    return true;
}
#endif
static void clear_cache(void)
{
    ST_REC(ST_PM32_EVENT, ST_EV_CLEAR, 3u, cache->serial, cache->n_order, 0, 0, 0);
#if XLAT_MPU
    pm32_mpu_clear();
    cache->mpu_epoch=pm32_mpu_fault_epoch;
#endif
    xlat_memset(cache->index,0,sizeof(cache->index));
    xlat_memset(cache->hot,0,sizeof(cache->hot));
    xlat_memset(cache->resume_tags,0,sizeof(cache->resume_tags));
    xlat_memset(cache->regions,0,sizeof(cache->regions));
    xlat_memset(cache->links,0,sizeof(cache->links));
#if PM32_STICKY
    xlat_memset(cache->link_owner,0,sizeof(cache->link_owner));
    cache->sticky_epoch=protect_epoch();
#endif
    xlat_memset(cache->pages,0,sizeof(cache->pages));
    cache->n_pages=cache->n_links=0;
    xlat_memset(cache->sram_serial,0,sizeof(cache->sram_serial));
    cache->sram_next=0;
    cache->pending_exit=0;
    cache->rm16_dirty=true;
    cache->n_order=0;
    cache->serial=cache->pass=0;
#if XLAT_PM32_POLL_AB
    cache->preset=false;
#endif
}
void pm32_cache_flush(void)
{
    if(active) { flush_pending=true; ST_REC(ST_PM32_EVENT,ST_EV_FLUSH_REQ,3u,0,0,0,0,0); return; }
    if(cache) clear_cache();
    disabled=false;
}
bool pm32_cache_release(void)
{
    /* No native return addresses may point into memory returned to RM16. */
    if(active) { flush_pending=true; return false; }
#if XLAT_MPU
    pm32_mpu_clear();
#endif
    pm32_resume_tags=NULL;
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
    uint32_t arena_size=xlat_pm32_arena_cap();
    cache=xlat_pm32_alloc(sizeof(*cache),MIN_ARENA,&arena_size);
    if(!cache) { disabled=true; ++pm32_stats.alloc_failed; return false; }
    cache->arena_size=arena_size;
    cache->compile_credit=0;
    uint32_t sram_size=0;
    cache->sram=xlat_pm32_sram(&sram_size);
    if(sram_size<SRAM_TRAMP_BYTES+SRAM_SLOTS*128u) cache->sram=NULL;
    cache->sram_slot_size=cache->sram?((sram_size-SRAM_TRAMP_BYTES)/SRAM_SLOTS)&~3u:0;
    clear_cache(); cache->mem=NULL;
#if XLAT_LOG
    xlat_memset(cache->seen_root,0,sizeof(cache->seen_root));
#endif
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
    for(unsigned i=0;i<cache->n_links;i++) {
        cache->links[cache->touched_links[i]].code=0;
#if PM32_STICKY
        cache->link_owner[cache->touched_links[i]]=0;
#endif
    }
    cache->n_links=0;
}
#if PM32_STICKY
/* Keep protected links (see PM32_STICKY), drop the rest. True if any. */
static bool keep_sticky_links(void)
{
    unsigned kept=0;
    for(unsigned i=0;i<cache->n_links;i++) {
        const uint8_t slot=cache->touched_links[i];
        if(cache->link_owner[slot]) cache->touched_links[kept++]=slot;
        else cache->links[slot].code=0;
    }
    cache->n_links=kept;
#if XLAT_LOG
    pm32_stats.links_kept+=kept;
#endif
    return kept!=0;
}
/* A region moved to SRAM: kept links still enter its PSRAM copy, which
 * is valid but slower. Drop them; the next refill links the SRAM copy. */
static void drop_region_links(unsigned region)
{
    unsigned kept=0;
    for(unsigned i=0;i<cache->n_links;i++) {
        const uint8_t slot=cache->touched_links[i];
        if(cache->link_owner[slot]==region+1u) {
            cache->links[slot].code=0; cache->link_owner[slot]=0;
        } else cache->touched_links[kept++]=slot;
    }
    cache->n_links=kept;
}
/* Before a compile drops the links: their regions were used in passes
 * that never refilled them. Record that use for LRU-2 retention. Exact
 * validation: protected without a revocation since the link was made,
 * and the source pages are still in the journal. */
static void stamp_sticky_links(void)
{
    if(protect_epoch()!=cache->sticky_epoch) return;
    for(unsigned i=0;i<cache->n_links;i++) {
        const unsigned owner=cache->link_owner[cache->touched_links[i]];
        if(!owner) continue;
        region_t *r=&cache->regions[owner-1u];
        if(!r->serial || r->pass==cache->pass || !region_protected(r)) continue;
        r->previous_pass=r->pass;
        r->pass=cache->pass;
    }
}
#endif
static void begin_pass(void)
{
#if XLAT_MPU
    pm32_mpu_tick();
#endif
    /* Only reset links and PM32 source pages actually published in the
     * previous pass. RM16 protection survives until its owner changes it.
     * Kept links keep the whole page journal: it holds their sources. */
#if PM32_STICKY
    const bool keep=!cache->rm16_dirty && cache->n_pages<PASS_PAGES/2u &&
                    protect_epoch()==cache->sticky_epoch && keep_sticky_links();
    if(!keep) clear_published_links();
    cache->sticky_epoch=protect_epoch();
    if(keep) return;
#else
    clear_published_links();
#endif
    for(unsigned i=0;i<cache->n_pages;i++)
        cache->pages[cache->touched_pages[i]]&=(uint8_t)~PAGE_PM32;
    cache->n_pages=0;
    if(!cache->rm16_dirty) return;
    /* Eight RM16 bitmap bytes cover one 4 KiB page, including HLE. */
    for(unsigned p=0;p<XLAT_CODE_MAP_BYTES/8u;p++) {
        const uint8_t *m=xlat_code_map+p*8u;
        cache->pages[p]=(m[0]|m[1]|m[2]|m[3]|m[4]|m[5]|m[6]|m[7])?PAGE_RM16:0;
    }
    cache->rm16_dirty=false;
}
static bool index_live(const index_t *e)
{
    return e->serial && e->slot<REGION_SLOTS &&
           cache->regions[e->slot].serial==e->serial;
}
/* Physical PM32 code addresses are below 16 MiB. Bit 24 belongs only
 * to cache keys, never to EIP, source addresses or native dispatch. */
static uint32_t model_key(uint32_t ip,bool segmented)
{
    return ip|(segmented?PM32_MAX_PHYS:0u);
}
static index_t *find_entry_mode(uint32_t ip,bool segmented)
{
    const uint32_t key=model_key(ip,segmented);
    const unsigned primary=index_hash(key);
    index_t *set=&cache->index[primary];
    for(unsigned i=0;i<INDEX_WAYS;i++)
        if(set[i].ip==key && index_live(&set[i])) return &set[i];
    /* A spill requires a previously full primary set. Only clear_cache
     * zeroes index serials, even when a region is invalidated or evicted. */
    if(!set[INDEX_WAYS-1u].serial) return NULL;
    set=&cache->index[index_alternate(key,primary)];
    for(unsigned i=0;i<INDEX_WAYS;i++)
        if(set[i].ip==key && index_live(&set[i])) return &set[i];
    return NULL;
}
static index_t *find_entry(uint32_t ip)
{
    return find_entry_mode(ip,cache->segmented);
}
static void publish_hint(uint32_t ip,bool segmented)
{
    uint32_t *tag=&cache->resume_tags[hot_hash(ip)];
    const uint32_t base=ip+1u;
    const uint32_t flag=segmented?PM32_HINT_SEGMENTED:PM32_HINT_FLAT;
    *tag=((*tag&PM32_HINT_IP_MASK)==base?*tag:base)|flag;
}
static void drop_hint(uint32_t ip,bool segmented)
{
    uint32_t *tag=&cache->resume_tags[hot_hash(ip)];
    if((*tag&PM32_HINT_IP_MASK)!=ip+1u) return;
    *tag&=~(segmented?PM32_HINT_SEGMENTED:PM32_HINT_FLAT);
    if(!(*tag&~PM32_HINT_IP_MASK)) *tag=0;
}
/* The hint is cheap on a negative branch probe, and must still be backed
 * by the live index. Neither this nor the admission probe validates bytes. */
bool pm32_cache_resume_live_mode(uint32_t ip,bool segmented)
{
    if(!cache||active||ip>=PM32_MAX_PHYS) return false;
    if(find_entry_mode(ip,segmented)) return true;
    drop_hint(ip,segmented);
    return false;
}
bool pm32_cache_resume_live(uint32_t ip)
{
    return pm32_cache_resume_live_mode(ip,false);
}
bool pm32_cache_has_entry(uint32_t ip)
{
    return cache&&!active&&ip<PM32_MAX_PHYS&&find_entry(ip)!=NULL;
}
bool pm32_cache_probe(const uint8_t *mem,uint32_t low_end,uint32_t ext_end,
                      uint32_t ip,bool can_compile)
{
    return pm32_cache_probe_mode(mem,low_end,ext_end,ip,can_compile,false);
}
bool pm32_cache_probe_mode(const uint8_t *mem,uint32_t low_end,uint32_t ext_end,
                           uint32_t ip,bool can_compile,bool segmented)
{
    ST_PM32_SET(why,ST_WHY_BUSY);
    if(active||disabled) return false;
    ST_PM32_SET(why,ST_WHY_RANGE);
    if(ip>=low_end&&(ip<PM32_EXT_BASE||ip>=ext_end)) return false;
    if(!cache||cache->mem!=mem||cache->low_end!=low_end||cache->ext_end!=ext_end)
        return true; /* normal begin owns allocation/rebinding */
    const uint32_t tag=cache->resume_tags[hot_hash(ip)];
    const uint32_t flag=segmented?PM32_HINT_SEGMENTED:PM32_HINT_FLAT;
    if((tag&PM32_HINT_IP_MASK)==ip+1u&&(tag&flag)) return true;
    if(find_entry_mode(ip,segmented)) { publish_hint(ip,segmented); return true; }
#if XLAT_PM32_POLL_AB
    if(cache->preset) return false;
#endif
    const uint32_t key=model_key(ip,segmented);
    hot_t *h=&cache->hot[hot_hash(key)];
    if(h->ip!=key) *h=(hot_t){.ip=key};
    if(h->wait) { --h->wait; ST_PM32_SET(why,ST_WHY_WAIT); return false; }
    if(h->hits+1u<HOT_THRESHOLD||!can_compile||cache->compile_credit<0) {
        ST_PM32_SET(why,h->hits+1u<HOT_THRESHOLD?ST_WHY_COLD:
                        !can_compile?ST_WHY_NOCOMPILE:ST_WHY_CREDIT);
        if(h->hits<HOT_THRESHOLD) ++h->hits;
        return false;
    }
    /* begin consumes this sample and performs all remaining checks. */
    return true;
}
static void put_entry(index_t value)
{
    publish_hint(value.ip,cache->segmented);
    value.ip=model_key(value.ip,cache->segmented);
    const unsigned primary=index_hash(value.ip);
    index_t *set=&cache->index[primary], *free_slot=NULL, *oldest=set;
    for(unsigned probe=0;probe<2;probe++) {
        if(probe) set=&cache->index[index_alternate(value.ip,primary)];
        for(unsigned i=0;i<INDEX_WAYS;i++) {
            index_t *e=&set[i];
            /* Fill in order. A never-used slot ends the search, but a
             * stale region can precede a live copy of this key. */
            if(!e->serial) { *(free_slot?free_slot:e)=value; return; }
            if(e->ip==value.ip) { *e=value; return; }
            if(!free_slot && !index_live(e)) free_slot=e;
            if(e->serial<oldest->serial) oldest=e;
        }
    }
#if XLAT_LOG
    if(!free_slot) ++pm32_stats.index_replaced;
#endif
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
#if PM32_STICKY
    drop_region_links(region);
#endif
    ++pm32_stats.sram_promotions;
    pm32_stats.sram_copy_us+=*rt->x.clock-start;
}
#if XLAT_MPU
/* Only fresh-pass source comparisons earn admission credit. SRAM promotion
 * heat has a different meaning and is deliberately not reused here. */
static void mpu_candidate(pm32_runtime_t *rt,region_t *r)
{
    if(r->mpu_token || (r->pass && cache->pass-r->pass>32u))
        r->mpu_heat=0;
    r->mpu_slot=0; r->mpu_token=0;
    if(rt->x.mem!=(uint8_t *)(uintptr_t)PM32_MPU_BASE) return;
    const uint32_t lo=r->lo&~31u, hi=(r->lo+r->len+31u)&~31u;
    if(!direct(rt,lo,hi-lo)) return;
    /* Already covered by a (coalesced) region: no warm-up needed, the
     * comparison below is this source's single check under the token. */
    r->mpu_slot=(uint8_t)pm32_mpu_share(PM32_MPU_BASE+lo,PM32_MPU_BASE+hi,
                                        &r->mpu_token);
    if(r->mpu_slot) return;
    if(r->mpu_heat<248u) ++r->mpu_heat;
    if(r->mpu_heat<PM32_MPU_WARM_CHECKS || (r->mpu_heat&7u)) return;
    r->mpu_slot=(uint8_t)pm32_mpu_prepare(PM32_MPU_BASE+lo,
        PM32_MPU_BASE+hi,pm32_mpu_clock,(uint32_t)r->mpu_heat*r->len,
        &r->mpu_token);
    if(!r->mpu_slot && r->mpu_heat==248u) r->mpu_heat=240u;
}
#endif
static uint32_t lookup_entry(pm32_runtime_t *rt,uint32_t ip,const index_t *e)
{
    if(!e) return 0;
    region_t *r=&cache->regions[e->slot];
    if(r->pass!=cache->pass) {
#if PM32_MPU_TIMING
        const bool sample=pm32_mpu_sample();
        const uint32_t start=sample?pm32_mpu_cycles():0;
        bool hit=false;
        uint32_t cmp_cycles=0, cmp_kind=PM32_TIME_CMP_PSRAM;
#endif
#if XLAT_MPU
        const unsigned mpu_slot=r->mpu_slot;
        if(pm32_mpu_trusted(mpu_slot,r->mpu_token)) {
            /* The mapping is unchanged (begin owns rebind), and this
             * exact snapshot was checked after the MPU was armed. */
            pm32_mpu_hit(mpu_slot,r->len,pm32_mpu_clock);
#if PM32_MPU_TIMING
            hit=true;
#endif
        } else {
            mpu_candidate(rt,r);
#endif
        ++pm32_stats.checks; pm32_stats.checked_bytes+=r->len;
        const uint8_t *source=r->sram_slot
            ? sram_slot_base(r->sram_slot-1u)+(r->source-r->offset)
            : cache->arena+r->source;
#if PM32_MPU_TIMING
        if(!direct(rt,r->lo,r->len)) {
            r->serial=0; ++pm32_stats.invalid; return 0;
        }
        const uint32_t cmp_start=sample?pm32_mpu_cycles():0;
        const int different=xlat_memcmp(rt->x.mem+r->lo,source,r->len);
        if(sample) {
            cmp_cycles=pm32_mpu_cycles()-cmp_start;
            cmp_kind=r->sram_slot?PM32_TIME_CMP_SRAM:PM32_TIME_CMP_PSRAM;
        }
        if(different) {
#else
        if(!direct(rt,r->lo,r->len) || xlat_memcmp(rt->x.mem+r->lo,source,r->len)) {
#endif
            r->serial=0; ++pm32_stats.invalid; return 0;
        }
#if XLAT_MPU
            /* Protection may have been revoked while checking. Do not
             * publish an entry from a potentially mixed snapshot. */
            if(r->mpu_token && !pm32_mpu_trusted(r->mpu_slot,r->mpu_token)) {
                r->mpu_slot=0; r->mpu_token=0; r->mpu_heat=0;
                return 0;
            }
        }
#endif
#if PM32_MPU_TIMING
        if(sample) {
            const uint32_t elapsed=pm32_mpu_cycles()-start;
            pm32_mpu_record(hit?PM32_TIME_HIT:PM32_TIME_FALLBACK,elapsed,r->len);
            if(!hit) pm32_mpu_record(cmp_kind,cmp_cycles,r->len);
        }
#endif
        if(!mark_source(r->lo,r->len)) return 0;
        r->previous_pass=r->pass;
        r->pass=cache->pass;
    }
    promote(rt,r,e->slot);
    const uint32_t code=r->sram_slot
        ? thumb(sram_slot_base(r->sram_slot-1u)+e->entry)
        : thumb(cache->arena+r->offset+e->entry);
    if(r->sram_slot) ++pm32_stats.sram_hits;
    const unsigned slot=pm32_link_slot(ip);
    if(!cache->links[slot].code)
        cache->touched_links[cache->n_links++]=(uint8_t)slot;
    cache->links[slot]=(pm32_link_t){ip,code};
#if PM32_STICKY
    cache->link_owner[slot]=region_protected(r)?(uint16_t)(e->slot+1u):0u;
#endif
    return code;
}
static uint32_t refill(void *runtime,uint32_t ip)
{
    pm32_runtime_t *rt=runtime;
#if XLAT_STREAM_TRACE
    stream_trace_count(ST_CNT_REFILL);
    const uint32_t st_t0=*rt->x.clock;
#endif
    if(!active||flush_pending||expired(rt)) return 0;
    const uint32_t code=lookup_entry(rt,ip,find_entry(ip));
    if(code) ++pm32_stats.refills; else ++pm32_stats.misses;
#if XLAT_STREAM_TRACE
    stream_trace_refill_us(*rt->x.clock-st_t0);
#endif
    return code;
}
#if XLAT_LOG
static unsigned seen_slot(uint32_t ip)
{
    return (ip*2654435761u)>>23; /* 9 bits */
}
#endif
static void evict(region_t *r)
{
    if(!r->serial) return;
    r->serial=0; ++pm32_stats.evicted;
#if XLAT_LOG
    const unsigned k=seen_slot(r->root);
    const bool hot=r->previous_pass!=0;
    if(hot) ++pm32_stats.evict_hot; else ++pm32_stats.evict_cold;
    if(cache->seen_root[k]==r->root+1u) cache->seen_class[k]=hot?2u:1u;
#endif
}
/* LRU-2, measured in distinct validation passes. A region used only once
 * ranks below a reused region. The latter ages naturally by its second
 * most recent use, so old hot code is not pinned forever. The low word
 * resolves ties in favor of retaining the most recently validated region.
 * All timestamps reset with the cache on pass/serial wrap. */
static uint64_t retention(const region_t *r)
{
    return ((uint64_t)r->previous_pass<<32)|r->pass;
}
_Static_assert(REGION_SLOTS<=256u,"byte-sized arena order and deque");
#if PM32_COMPACT_MAX_BYTES
/* The planner sees the address-ordered live prefix built by place().
 * No descriptor or index scratch table is needed. */
static pm32_gap_t compact_gap(const void *context,unsigned n,unsigned i)
{
    const cache_t *c=context;
    const uint32_t prev=i?c->regions[c->order[i-1u]].end:0;
    if(i==n) return (pm32_gap_t){c->arena_size-prev,0};
    const region_t *r=&c->regions[c->order[i]];
    return (pm32_gap_t){r->offset-prev,r->end-r->offset};
}

/* Never move a region with an outstanding native frame. The SRAM mirrors,
 * source addresses, tokens, serials and relative entry offsets stay valid.
 * Only raw Thumb pointers (the published links) must be withdrawn first. */
static bool compact(unsigned n,uint32_t need,uint32_t limit,uint32_t *at)
{
    pm32_compact_plan_t plan={0};
    if(active || !limit || !pm32_compact_plan(n,need,limit,
                                   cache,compact_gap,&plan)) return false;
    clear_published_links();
    const uint32_t start=plan.left?cache->regions[cache->order[plan.left-1u]].end:0;
    uint32_t dst=start;
    for(unsigned i=plan.left;i<plan.right;i++) {
        region_t *r=&cache->regions[cache->order[i]];
        const uint32_t bytes=r->end-r->offset;
        if(dst!=r->offset) {
            const uint32_t source_off=r->source-r->offset;
            if(bytes<=r->offset-dst)
                xlat_memcpy(cache->arena+dst,cache->arena+r->offset,bytes);
            else
                pm32_move_down(cache->arena+dst,cache->arena+r->offset,bytes);
            r->offset=dst; r->end=dst+bytes; r->source=dst+source_off;
#if XLAT_LOG
            ++pm32_stats.compact_moves;
            pm32_stats.compact_bytes+=bytes;
#endif
        }
        dst+=bytes;
    }
    if(dst!=start) xlat_sync_code(cache->arena+start,dst-start);
    *at=dst;
    return true;
}
#endif
/* Select a contiguous free interval first. Otherwise choose the cheapest
 * bounded compaction (when total free space and a descriptor suffice),
 * or fall back to the existing LRU-2 eviction policy.
 * A candidate starts at zero or at the end of a live region: sliding any
 * other candidate left to such a boundary cannot add an overlap. Prefer a
 * free interval and descriptor. Otherwise minimize the highest LRU-2 rank
 * of the victims, then their number. A monotonic deque tracks that maximum
 * in O(REGION_SLOTS) rather than rescanning the arena for every candidate.
 * Only called after successful translation and source comparison, inactive.
 * need is aligned, nonzero and <= arena_size; the order array covers every
 * live descriptor, including both segment models. */
static uint32_t place(uint32_t need,unsigned *slot,const volatile uint32_t *clock)
{
    (void)clock;
    unsigned n=0,coldest=REGION_SLOTS,free_slot=REGION_SLOTS;
#if XLAT_LOG || PM32_COMPACT_MAX_BYTES
    uint32_t used_bytes=0;
#endif
    for(unsigned i=0;i<cache->n_order;i++) {
        const unsigned s=cache->order[i];
        const region_t *r=&cache->regions[s];
        if(!r->serial) continue;
#if XLAT_LOG || PM32_COMPACT_MAX_BYTES
        used_bytes+=r->end-r->offset;
#endif
        cache->order[n++]=(uint8_t)s;
        if(coldest==REGION_SLOTS||retention(r)<retention(&cache->regions[coldest])) coldest=s;
    }
    if(n<REGION_SLOTS) {
        for(unsigned s=0;s<REGION_SLOTS;s++) if(!cache->regions[s].serial) {
            free_slot=s; break;
        }
    }
    uint8_t deque[REGION_SLOTS];
    unsigned head=0,tail=0,right=0,best_left=0,best_right=0;
    unsigned best_count=REGION_SLOTS+1u;
    uint64_t best_rank=UINT64_MAX;
    uint32_t best_at=0;
    for(unsigned left=0;left<=n;left++) {
        const uint32_t at=left?cache->regions[cache->order[left-1u]].end:0;
        if(at>cache->arena_size-need) break;
        const uint32_t end=at+need;
        while(head<tail&&deque[head]<left) ++head;
        if(right<left) right=left;
        while(right<n&&cache->regions[cache->order[right]].offset<end) {
            const uint64_t rank=retention(&cache->regions[cache->order[right]]);
            while(tail>head&&retention(&cache->regions[cache->order[deque[tail-1u]]])<=rank)
                --tail;
            deque[tail++]=(uint8_t)right++;
        }
        unsigned count=right-left;
        uint64_t rank=count?retention(&cache->regions[cache->order[deque[head]]]):0;
        if(!count&&free_slot==REGION_SLOTS) {
            /* Enough bytes but all descriptors occupied. Reclaim the
             * coldest descriptor, even if its bytes lie elsewhere. */
            count=1; rank=retention(&cache->regions[coldest]);
        }
        if(rank<best_rank||(rank==best_rank&&count<best_count)) {
            best_at=at; best_left=left; best_right=right;
            best_rank=rank; best_count=count;
            if(!count) break;
        }
    }
    /* A missing contiguous gap need not cost a live translation. Only
     * consider moving bytes when no eviction is necessary in principle. */
#if PM32_COMPACT_MAX_BYTES
    if(best_left!=best_right && free_slot!=REGION_SLOTS &&
       need<=cache->arena_size-used_bytes) {
#if XLAT_LOG
        const uint32_t start=*clock;
#endif
        uint32_t limit=0;
        for(unsigned i=best_left;i<best_right&&limit<PM32_COMPACT_MAX_BYTES;i++)
            limit+=cache->regions[cache->order[i]].previous_pass?
                PM32_COMPACT_HOT_BYTES:PM32_COMPACT_COLD_BYTES;
        if(limit>PM32_COMPACT_MAX_BYTES) limit=PM32_COMPACT_MAX_BYTES;
        const bool packed=compact(n,need,limit,&best_at);
#if XLAT_LOG
        {
            const uint32_t us=*clock-start;
            pm32_stats.compact_us+=us;
            if(us>pm32_stats.compact_max_us) pm32_stats.compact_max_us=us;
        }
        if(packed) ++pm32_stats.compact_count;
        else ++pm32_stats.compact_refused;
#endif
        ST_PM32_SET(compact,packed?1u:2u);
        if(packed) best_left=best_right; /* preserve every live descriptor */
    }
#endif
    /* Candidate zero always fits in the arena, so a choice exists. */
    if(best_left!=best_right) {
#if XLAT_LOG
        /* Count allocation events, not individual evicted translations.
         * A descriptor shortage is ambiguous; classify it separately. */
        if(need>cache->arena_size-used_bytes) ++pm32_stats.space_full;
        else if(free_slot==REGION_SLOTS) ++pm32_stats.space_slots;
        else ++pm32_stats.space_fragmented;
        pm32_stats.space_need_bytes+=need;
#endif
        for(unsigned i=best_left;i<best_right;i++) {
            const unsigned s=cache->order[i];
#if XLAT_LOG
            pm32_stats.space_victim_bytes+=cache->regions[s].end-cache->regions[s].offset;
#endif
#if XLAT_STREAM_TRACE
            {
                const region_t *v=&cache->regions[s];
                ST_REC(ST_PM32_EVICT,0,3u,v->lo,v->len,v->pass,v->previous_pass,v->end-v->offset);
                ST_PM32_SET(victims,ST_PM32_GET(victims)<255u?ST_PM32_GET(victims)+1u:255u);
                ST_PM32_SET(space,need>cache->arena_size-used_bytes?1u:
                                  free_slot==REGION_SLOTS?2u:3u);
            }
#endif
            evict(&cache->regions[s]);
            if(free_slot==REGION_SLOTS) free_slot=s;
#if XLAT_LOG
            ++pm32_stats.arena_evicted;
#endif
        }
    } else if(free_slot==REGION_SLOTS) {
#if XLAT_STREAM_TRACE
        {
            const region_t *v=&cache->regions[coldest];
            ST_REC(ST_PM32_EVICT,1,3u,v->lo,v->len,v->pass,v->previous_pass,v->end-v->offset);
            ST_PM32_SET(victims,1u); ST_PM32_SET(space,4u);
        }
#endif
        evict(&cache->regions[coldest]); free_slot=coldest;
#if XLAT_LOG
        ++pm32_stats.slot_evicted;
#endif
    } else {
#if XLAT_LOG
        ++pm32_stats.free_placements;
#endif
    }
    unsigned out=0,pos=0;
    for(unsigned i=0;i<n;i++) {
        const unsigned s=cache->order[i];
        const region_t *r=&cache->regions[s];
        if(!r->serial) continue;
        if(r->offset<best_at) ++pos;
        cache->order[out++]=(uint8_t)s;
    }
    /* Compact first, then shift backwards so unread entries survive. */
    for(unsigned i=out;i>pos;i--) cache->order[i]=cache->order[i-1u];
    cache->order[pos]=(uint8_t)free_slot;
    cache->n_order=out+1u;
    *slot=free_slot;
    return best_at;
}
/* Only called before entry to native code: never overwrite live return
 * addresses. Compilation uses a private snapshot, not live x86 bytes. */
static bool published(void *context,uint32_t ip)
{
    (void)context;
    return find_entry(ip)!=NULL;
}
typedef struct { uint8_t *snap; const uint8_t *live; uint32_t size, filled, cut; } window_fill_t;
static void fill_window(void *context,uint32_t off,uint32_t n);
/* Starting in the middle of a loop can leave its CALL and RET linked
 * through the dispatcher on every iteration. Only look beyond a published
 * entry in a region containing a CALL or RET. The first such cut must be
 * strictly above the unpublished root, so zero means no speculation. */
#define LOOP_INSNS 32u
#define LOOP_BYTES 128u
/* A closed loop needs a near CALL and its target inside the same
 * window. E8 inside an operand can only cause extra discovery. The
 * decoder and closed_call_loop still validate every accepted join. */
static bool possible_local_call(window_fill_t *w,uint32_t root)
{
    const uint32_t off=root&(PAGE_SIZE-1u);
    uint32_t len=w->size-off;
    if(len>LOOP_BYTES) len=LOOP_BYTES;
    fill_window(w,off,len);
    const uint8_t *p=w->snap+off;
    for(uint32_t i=0;i+5u<=len;i++) {
        if(p[i]!=0xe8) continue;
        const uint32_t rel=(uint32_t)p[i+1]|(uint32_t)p[i+2]<<8|
                           (uint32_t)p[i+3]<<16|(uint32_t)p[i+4]<<24;
        if(i+5u+rel<len) return true; /* unsigned wrap for backward calls */
    }
    return false;
}
static bool loop_stop(void *context,uint32_t ip)
{
    window_fill_t *w=context;
    const pm32_graph_t *g=&cache->graph;
    if(!w->cut) {
        const index_t *e=find_entry(ip);
        if(!e) return false;
        if(!cache->regions[e->slot].has_call_ret) return true;
    }
    if(g->count>=LOOP_INSNS||ip-g->start[0]>=LOOP_BYTES) return true;
    if(!w->cut) {
        /* Avoid decoding a long prefix twice when a join cannot succeed. */
        if(g->count>LOOP_INSNS/2u&&!possible_local_call(w,g->start[0])) return true;
        w->cut=ip;
    }
    return false;
}
/* local_leaf appends a single straight-line continuation. Require its
 * conditional back edge to reach the CALL via forward steps in the graph.
 * Keep an existing complete loop shared across different entry points. */
static bool closed_call_loop(const pm32_graph_t *g,uint32_t cut)
{
    const pm32_node_t *end=&g->nodes[g->count-1u];
    if((end->insn.op!=PM32_JCC&&end->insn.op!=PM32_LOOP)||
       end->taken==PM32_NO_EDGE||cut<end->insn.target) return false;
    for(unsigned i=0;i<g->count;i++)
        if(g->start[i]-g->start[0]>LOOP_BYTES-g->len[i]) return false;
    uint16_t i=end->taken;
    while(g->start[i]<end->insn.ip) {
        const pm32_node_t *p=&g->nodes[i];
        if(p->insn.op==PM32_CALL) {
            if(p->taken==PM32_NO_EDGE||p->fall==PM32_NO_EDGE) return false;
            const index_t *head=find_entry(end->insn.target), *leaf=find_entry(p->insn.target);
            const index_t *back=find_entry(g->start[p->fall]);
            return !head||!leaf||!back||head->serial!=leaf->serial||head->serial!=back->serial;
        }
        const uint16_t next=p->insn.op==PM32_JMP?p->taken:p->fall;
        if(next==PM32_NO_EDGE||g->start[next]<=g->start[i]) break;
        i=next;
    }
    return false;
}
/* Is ip inside the source span of a live region of the current model? */
static bool covered(uint32_t ip)
{
    for(unsigned i=0;i<REGION_SLOTS;i++) {
        const region_t *r=&cache->regions[i];
        if(r->serial&&r->segmented==cache->segmented&&ip-r->lo<r->len) return true;
    }
    return false;
}
#define FILL_CHUNK 256u
_Static_assert(WINDOW<=32u*FILL_CHUNK,"window_fill_t.filled has 32 chunks");
static void fill_window(void *context,uint32_t off,uint32_t n)
{
    window_fill_t *w=context;
    for(uint32_t c=off/FILL_CHUNK;c<=(off+n-1u)/FILL_CHUNK;c++) {
        if(w->filled&(1u<<c)) continue;
        const uint32_t at=c*FILL_CHUNK, len=w->size-at<FILL_CHUNK?w->size-at:FILL_CHUNK;
        xlat_memcpy(w->snap+at,w->live+at,len);
        w->filled|=1u<<c;
    }
}
static bool compile(pm32_runtime_t *rt,uint32_t ip)
{
    uint32_t end=ip<rt->x.mem_size?rt->x.mem_size:rt->ext_end;
    ST_PM32_SET(reject,ST_RJ_DIRECT);
    ST_PM32_SET(victims,0); ST_PM32_SET(compact,0); ST_PM32_SET(space,0);
    if(!direct(rt,ip,1)) return false;
    ST_PM32_SET(reject,ST_RJ_DECODE);
    /* A root which cannot enter the native backend must not copy a full
     * two-page window or build an otherwise unreachable instruction graph.
     * Decode again from the snapshot below before publishing any code. */
    pm32_insn_t first;
    size_t available=end-ip;
    if(available>15u) available=15u;
    if(!pm32_decode(rt->x.mem+ip,available,ip,&first)) {
#if XLAT_LOG
        ++pm32_stats.reject_decode;
        pm32_profile_note(PM32_PROF_DECODE,ip,0,rt->x.mem,rt->x.mem_size,rt->ext_end);
#endif
        return false;
    }
    ST_PM32_SET(reject,ST_RJ_NATIVE);
    if(!pm32_native_supported(&first)) {
#if XLAT_LOG
        ++pm32_stats.reject_native;
        pm32_profile_note(PM32_PROF_BACKEND,ip,0,rt->x.mem,rt->x.mem_size,rt->ext_end);
#endif
        return false;
    }
    const uint32_t base=ip&~(PAGE_SIZE-1u);
    uint32_t n=end-base; if(n>WINDOW)n=WINDOW;
#if XLAT_LOG
    uint32_t phase=*rt->x.clock;
#define PM32_PHASE(i) do { const uint32_t now_=*rt->x.clock; \
        pm32_stats.compile_phase_us[i]+=now_-phase; phase=now_; } while(0)
#else
#define PM32_PHASE(i) ((void)0)
#endif
    /* The snapshot is filled in 256-byte chunks as discovery reaches them
     * (copying the whole 8 KiB window cost 0.7 ms of PSRAM bandwidth per
     * compilation; a region reads about 150 bytes). The rest of [lo, hi),
     * which the source recheck and the stored copy cover, is filled below. */
    window_fill_t window={cache->snapshot,rt->x.mem+base,n,0,0};
    PM32_PHASE(0);
    ST_PM32_SET(reject,ST_RJ_DISCOVER);
    /* Reuse the same graph and source snapshot. On a rejected candidate
     * repeat discovery with the original strict published-entry boundary. */
    bool discovered=pm32_discover_fill(cache->snapshot,n,base,ip,&cache->graph,loop_stop,&window,
                                       fill_window,&window);
    const uint32_t cut=window.cut;
    if(cut&&(!discovered||!closed_call_loop(&cache->graph,cut)))
        discovered=pm32_discover_fill(cache->snapshot,n,base,ip,&cache->graph,published,NULL,
                                      fill_window,&window);
    PM32_PHASE(1);
    if(!discovered) return false;
    ST_PM32_SET(reject,ST_RJ_EMIT);
    const bool emitted=pm32_emit_region_mode(cache->code,sizeof(cache->code),&cache->graph,&cache->ws,&cache->output,cache->segmented);
    PM32_PHASE(2);
    if(!emitted) return false;
    ST_PM32_SET(reject,ST_RJ_CHANGED);
    bool has_call_ret=false;
    uint32_t lo=ip,hi=ip;
    for(unsigned i=0;i<cache->graph.count;i++) {
        const pm32_insn_t *in=&cache->graph.nodes[i].insn;
        if(in->op==PM32_CALL||in->op==PM32_RET) has_call_ret=true;
        if(in->ip<lo)lo=in->ip;
        if(in->ip+in->len>hi)hi=in->ip+in->len;
    }
    const uint32_t len=hi-lo,code_size=ALIGN4(cache->output.size);
    /* [lo, hi) also covers bytes between the nodes that discovery never
     * read (a jumped-over gap); the recheck and the stored copy need them. */
    fill_window(&window,lo-base,len);
    /* dos_api_memcmp uses its word loop only when both pointers have the
     * same low two bits. Preserve the guest source alignment in PSRAM and
     * in any aligned SRAM mirror; leave the ARM entry four-byte aligned. */
    const uint32_t source_off=code_size+((uintptr_t)(rt->x.mem+lo)&3u);
    const uint32_t need=ALIGN4(source_off+len);
    const bool unchanged=need<=cache->arena_size&&direct(rt,lo,len)&&
                         !xlat_memcmp(rt->x.mem+lo,cache->snapshot+(lo-base),len);
    PM32_PHASE(3);
    if(!unchanged) return false;
    /* Serial wrap is practically unreachable, but never allow stale index
     * entries to become live again. No links have been executed yet. */
    if(cache->serial==UINT32_MAX) { clear_cache(); cache->pass=1; }
    unsigned slot;
#if XLAT_LOG
    const uint32_t place_start=*rt->x.clock;
#endif
    const uint32_t at=place(need,&slot,rt->x.clock);
#if XLAT_LOG
    pm32_stats.placement_us+=*rt->x.clock-place_start;
    phase=*rt->x.clock;
#endif
    xlat_memcpy(cache->arena+at,cache->code,cache->output.size);
    xlat_memcpy(cache->arena+at+source_off,cache->snapshot+(lo-base),len);
    xlat_sync_code(cache->arena+at,cache->output.size);
    region_t *r=&cache->regions[slot];
    *r=(region_t){.serial=++cache->serial,.offset=at,.end=at+need,
                  .lo=lo,.len=len,.source=at+source_off,.segmented=cache->segmented,
                  .has_call_ret=has_call_ret};
#if XLAT_LOG
    r->root=ip;
    {
        const unsigned k=seen_slot(ip);
        if(cache->seen_root[k]==ip+1u) {
            if(cache->seen_class[k]==1u) ++pm32_stats.recompile_cold;
            if(cache->seen_class[k]==2u) ++pm32_stats.recompile_hot;
        }
        cache->seen_root[k]=ip+1u; cache->seen_class[k]=0;
    }
#endif
    /* Root published last so collisions cannot hide the entry we built. */
    for(unsigned i=cache->output.count;i>0;i--) {
        const pm32_native_entry_t *e=&cache->output.entries[i-1];
        put_entry((index_t){e->eip,r->serial,e->offset,slot});
    }
    PM32_PHASE(4);
#undef PM32_PHASE
    ++pm32_stats.translations;
    ST_PM32_SET(reject,ST_RJ_OK);
    return true;
}
#if XLAT_PM32_POLL_AB
/* Diagnostic only. Build one flat entry per real-mode request, before
 * the first native pass. Keep normal source checks, IRQs and time limits
 * on execution. No credit from guest execution is needed during setup. */
bool pm32_cache_preset(pm32_runtime_t *rt,uint32_t ip)
{
    if(active||disabled||flush_pending||!rt||!rt->x.mem||!rt->x.clock||
       ip>=rt->x.mem_size||rt->x.mem_size>0xa0000u||
       rt->ext_end<PM32_EXT_BASE||rt->ext_end>PM32_MAX_PHYS||!ready()) return false;
    if(cache->pass||(!cache->preset&&cache->serial)) return false;
    if(!cache->preset) {
        cache->mem=rt->x.mem;
        cache->low_end=rt->x.mem_size;
        cache->ext_end=rt->ext_end;
        cache->segmented=false;
        cache->preset=true;
    }
    if(cache->mem!=rt->x.mem||cache->low_end!=rt->x.mem_size||
       cache->ext_end!=rt->ext_end||cache->segmented) return false;
    if(find_entry(ip)) return true;
    const uint32_t start=*rt->x.clock;
    const uint32_t evicted=pm32_stats.evicted;
    const bool ok=compile(rt,ip);
    pm32_stats.compile_us+=*rt->x.clock-start;
    return ok&&pm32_stats.evicted==evicted&&find_entry(ip);
}

uint32_t pm32_cache_preset_count(void)
{
    return cache&&cache->preset&&!flush_pending ? cache->serial : 0;
}
#endif
static uint32_t begin(pm32_runtime_t *rt,bool *compile_allowed,bool continuation)
{
    ST_PM32_SET(why,ST_WHY_PRECOND);
    ST_PM32_SET(newpass,0);
    if(active||!rt||!rt->x.mem||!rt->x.mem_size||rt->x.mem_size>0xa0000u||
       rt->ext_end<PM32_EXT_BASE||rt->ext_end>PM32_MAX_PHYS||!rt->x.clock||!rt->x.intr||
       rt->x.seg_base[PM32_CS]||expired(rt)||!direct(rt,rt->x.ip,1)||
       (rt->x.lazy_op&XLAT_LAZY_PENDING)||!ready()) return 0;
    const bool segmented=pm32_nonflat(rt);
    if(cache->mem!=rt->x.mem||cache->low_end!=rt->x.mem_size||cache->ext_end!=rt->ext_end) {
        ST_REC(ST_PM32_EVENT,ST_EV_REBIND,3u,rt->x.ip,rt->ext_end,0,0,0);
        clear_cache(); cache->mem=rt->x.mem; cache->low_end=rt->x.mem_size; cache->ext_end=rt->ext_end;
        cache->segmented=segmented;
        continuation=false;
    }
    if(cache->segmented!=segmented) {
        ST_REC(ST_PM32_EVENT,ST_EV_MODEL,3u,rt->x.ip,segmented,0,0,0);
        /* No live native frame here. Published EIP-only links cannot cross
         * model boundaries, but indexed code, heat and SRAM copies can. */
        clear_published_links();
        cache->pending_exit=0;
        cache->segmented=segmented;
        continuation=false;
    }
    /* Do not clear 2 KiB of links or rebuild the page map on a cold miss. */
    index_t *root=find_entry(rt->x.ip);
    if(!root) {
#if XLAT_PM32_POLL_AB
        if(cache->preset) return 0;
#endif
        const uint32_t key=model_key(rt->x.ip,segmented);
        drop_hint(rt->x.ip,segmented);
        hot_t *h=&cache->hot[hot_hash(key)];
        if(h->ip!=key) *h=(hot_t){.ip=key};
        if(h->wait) { --h->wait; ST_PM32_SET(why,ST_WHY_WAIT); return 0; }
        if(h->hits<HOT_THRESHOLD) ++h->hits;
        /* A native branch actually reached this address. If the compiler
         * is throttled, save the first such miss rather than losing the
         * whole block prefix to an arbitrary later interpreter sample.
         * One slot, no source bytes or host pointers across passes. */
        if(continuation && !cache->pending_exit && h->hits>=HOT_THRESHOLD &&
           compile_allowed && (!*compile_allowed||cache->compile_credit<0))
            cache->pending_exit=rt->x.ip+1u;
        /* Guest IF does not matter: code that only runs in IRQ handlers
         * (interrupt gates, IF=0 throughout) must be compiled too. The
         * credit bounds the compiler share as everywhere else. */
        if(h->hits<HOT_THRESHOLD||!compile_allowed||!*compile_allowed||expired(rt)) {
            ST_PM32_SET(why,h->hits<HOT_THRESHOLD?ST_WHY_COLD:
                            (!compile_allowed||!*compile_allowed)?ST_WHY_NOCOMPILE:
                            ST_WHY_PRECOND);
            return 0;
        }
        const uint32_t start=*rt->x.clock;
        /* Earn credit only from executed guest CPU work, not from wall
         * time spent in video, sound, I/O or a stopped emulator. */
        if(cache->compile_credit<0) { ST_PM32_SET(why,ST_WHY_CREDIT); return 0; }
        uint32_t root_ip=rt->x.ip;
        const uint32_t pending=cache->pending_exit;
        cache->pending_exit=0;
        /* A current native continuation wins. A queued target was already
         * admitted before deferral. Recheck the index and the model's
         * direct range, and compile only from a fresh snapshot. */
        const bool deferred=!continuation && pending && direct(rt,pending-1u,1) && !find_entry(pending-1u);
        if(deferred) {
            root_ip=pending-1u;
            const uint32_t saved_key=model_key(root_ip,segmented);
            h=&cache->hot[hot_hash(saved_key)];
            if(h->ip!=saved_key) *h=(hot_t){.ip=saved_key};
        }
        if(!continuation && !deferred &&
           h->covered<COVERED_HITS&&covered(root_ip)) {
            ++h->covered; h->wait=COVERED_WAIT;
#if XLAT_LOG
            ++pm32_stats.covered_skips;
#endif
            ST_PM32_SET(why,ST_WHY_COVERED);
            return 0;
        }
        *compile_allowed=false;
        h->hits=0; /* evicted/invalidated roots must become hot again */
        /* The arena compiler may evict a region or reuse its SRAM mirror.
         * No published pointer may survive this, but checked source pages
         * remain protected until the next fresh pass. */
#if PM32_STICKY
        /* Kept links may survive this pass: drop them before eviction. */
        stamp_sticky_links();
        clear_published_links();
#else
        if(continuation) clear_published_links();
#endif
        const bool ok=compile(rt,root_ip);
        const uint32_t elapsed=*rt->x.clock-start;
        int64_t credit=(int64_t)cache->compile_credit-(int64_t)elapsed*COMPILE_IDLE_MULTIPLIER;
        cache->compile_credit=credit<INT32_MIN?INT32_MIN:(int32_t)credit;
        pm32_stats.compile_us+=elapsed;
#if XLAT_STREAM_TRACE
        {
            unsigned live=0;
            for(unsigned i=0;i<cache->n_order;i++) live+=cache->regions[cache->order[i]].serial!=0;
            const index_t *built=ok?find_entry(root_ip):NULL;
            const region_t *br=built?&cache->regions[built->slot]:NULL;
            ST_REC(ST_PM32_COMPILE,ok?0u:ST_PM32_GET(reject),3u,root_ip,
                   ok?cache->output.size:0u,elapsed,br?br->len:0u,
                   ST_PM32_GET(victims)|ST_PM32_GET(compact)<<8|ST_PM32_GET(space)<<12|live<<16);
        }
#endif
        if(!ok) { h->wait=32; ++pm32_stats.rejected; ST_PM32_SET(why,ST_WHY_REJECT); return 0; }
        /* Dispatch only the actual guest PC, even if the deferred
         * translation also published other entries. */
        root=find_entry(rt->x.ip);
        if(!root) return 0;
    }
#if XLAT_MPU
    if(cache->mpu_epoch!=pm32_mpu_fault_epoch) {
        ST_REC(ST_PM32_EVENT,ST_EV_MPU_EPOCH,3u,rt->x.ip,pm32_mpu_fault_epoch-cache->mpu_epoch,0,0,0);
        cache->mpu_epoch=pm32_mpu_fault_epoch;
        continuation=false;
    }
#endif
    /* Only an explicit adjacent native continuation may retain validation.
     * If the page journal is nearly full, reset at this safe boundary. */
    if(continuation&&cache->pass&&!cache->rm16_dirty&&cache->n_pages<PASS_PAGES-1u) {
        ++pm32_stats.pass_reuses;
    } else {
        /* A pass wrap clears the index: discard the saved pointer. */
        if(++cache->pass==0) { clear_cache(); cache->pass=1; ST_PM32_SET(why,ST_WHY_PASSWRAP); return 0; }
        begin_pass();
        ST_PM32_SET(newpass,1);
    }
    rt->links=cache->links; rt->write_pages=cache->pages;
    rt->page_count=((rt->ext_end-1u)>>PM32_PAGE_SHIFT)+1u;
    rt->dispatch=thumb(trampoline_base()+cache->tramp.dispatch);
    rt->leave=thumb(trampoline_base()+cache->tramp.leave);
    rt->link_miss=refill;
    if(!pm32_runtime_ready(rt)) { ST_PM32_SET(why,ST_WHY_RUNTIME); return 0; }
    uint32_t code=lookup_entry(rt,rt->x.ip,root);
    if(!code||expired(rt)) { ST_PM32_SET(why,ST_WHY_LOOKUP); return 0; }
    ST_PM32_SET(why,0);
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
