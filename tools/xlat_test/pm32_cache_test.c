/* Test the real cache owner. ARM/Linux also executes a chain through
 * the lazy link resolver; other hosts test publication and invalidation. */
#define _GNU_SOURCE
#include "pm32_cache.h"
#include "xlat_write.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__arm__) && defined(__linux__)
#include <sys/mman.h>
#define RUN_NATIVE 1
#else
#define RUN_NATIVE 0
#endif

uint8_t xlat_code_map[XLAT_CODE_MAP_BYTES];
static void *storage;
static size_t storage_size;
static size_t storage_limit=SIZE_MAX;
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (256u*1024u)
#endif
static uint32_t clock_word, compile_cost_us;
#ifndef XLAT_PM32_ARENA_SIZE
#define XLAT_PM32_ARENA_SIZE (256u*1024u)
#endif
uint32_t xlat_pm32_arena_cap(void) { return XLAT_PM32_ARENA_SIZE; }
static uint8_t *sram;
uint8_t *xlat_pm32_sram(uint32_t *size)
{
    *size=sram?8192u:0;
    return sram;
}
void *xlat_pm32_alloc(size_t metadata, uint32_t minimum, uint32_t *arena_size)
{
    assert(!storage);
    if(metadata>storage_limit || minimum>storage_limit-metadata) return NULL;
    if(*arena_size>storage_limit-metadata) *arena_size=(uint32_t)(storage_limit-metadata);
    size_t n=metadata+*arena_size;
    storage_size=n;
#if RUN_NATIVE
    storage=mmap(NULL,n,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(storage!=MAP_FAILED);
#else
    storage=calloc(1,n);
#endif
    return storage;
}
void xlat_sync_code(void *start,uint32_t len)
{
    clock_word+=compile_cost_us;
#if RUN_NATIVE
    __builtin___clear_cache((char *)start,(char *)start+len);
#else
    (void)start; (void)len;
#endif
}
static uint32_t cond(xlat_rt_t *rt,uint32_t cc) { (void)rt; (void)cc; return 0; }
static uint32_t resolve(xlat_rt_t *rt) { return rt->eflags; }
static uint8_t ram[0x400000];
static uint32_t gpr[8];
static uint8_t irq;
static pm32_runtime_t rt;
static uint32_t enter(uint32_t ip,bool allow)
{
    rt.x.ip=ip; rt.x.budget=4096; rt.x.wall_deadline=(clock_word+1000u)|1u;
    return pm32_cache_begin(&rt,&allow);
}
static uint32_t warm(uint32_t ip)
{
    uint32_t code=0;
    for(unsigned i=0;i<16 && !code;i++) code=enter(ip,true);
    assert(code && pm32_cache_entry());
    return code;
}
static uint32_t protect_lo, protect_hi;
static bool protected_range(uint32_t lo,uint32_t len)
{
    return lo>=protect_lo && len<=protect_hi-lo && lo<protect_hi;
}
static uint32_t link_code(uint32_t ip)
{
    const pm32_link_t *l=&rt.links[pm32_link_slot(ip)];
    return l->eip==ip?l->code:0;
}
static void program(uint32_t ip,unsigned value)
{
    /* MOV EAX,imm32; RET -- direct code source, full EIP. */
    const uint8_t p[]={0xb8,(uint8_t)value,0,0,0,0xc3};
    memcpy(ram+ip,p,sizeof(p));
}
int main(void)
{
    /* JITPM x64 returns to a 12 or 13 instruction path through the
     * caller. A missing CALL target must not reset the cut counter. */
    assert(!pm32_rearm_cuts(12,XLAT_EXIT_BRANCH));
    assert(!pm32_rearm_cuts(13,XLAT_EXIT_BRANCH));
    assert(!pm32_rearm_cuts(PM32_BLOCK_INSNS,XLAT_EXIT_BRANCH));
    assert(pm32_rearm_cuts(PM32_BLOCK_INSNS+1u,XLAT_EXIT_BRANCH));
    for(unsigned k=XLAT_EXIT_BUDGET;k<=XLAT_EXIT_STOP;k++) {
        assert(!pm32_rearm_cuts(0,k));
        assert(!pm32_rearm_cuts(7,k));
        assert(pm32_rearm_cuts(8,k));
    }
    rt.x.mem=ram; pm32_runtime_set_memory(&rt,0xa0000u,sizeof(ram));
    rt.x.gpr=gpr; rt.x.intr=&irq; rt.x.clock=&clock_word; rt.x.eflags=0x202u;
    rt.condition=cond; rt.resolve=resolve;
#if XLAT_PM32_POLL_AB
    const uint32_t low=0x24100u;
    program(low,1); program(low+256,2);
    assert(!pm32_cache_preset(&rt,rt.x.mem_size));
    assert(!pm32_cache_preset_count());
    assert(pm32_cache_preset(&rt,low) && pm32_cache_preset(&rt,low));
    assert(pm32_cache_preset_count()==1);
    assert(!pm32_cache_probe(ram,rt.x.mem_size,rt.ext_end,low+256,true));
    assert(!enter(low+256,true) && enter(low,false));
    assert(!pm32_cache_preset(&rt,low+256));
    pm32_cache_end();
    assert(!pm32_cache_preset(&rt,low+256));
    program(low,3);
    assert(!enter(low,true) && pm32_stats.invalid==1);
    assert(!enter(low,true) && pm32_stats.translations==1);
    pm32_cache_flush();
    assert(!pm32_cache_preset_count());
    memset(&pm32_stats,0,sizeof(pm32_stats));
#endif
    const uint32_t a=0x120100,b=0x223200,c=0x33affe;
    program(a,1); program(b,2); program(c,3);
    /* Both pages must be protected for a source crossing 4 KiB. */
    xlat_code_map[0x4000u>>9]=1;
    /* A cold root is not compiled before PM32_HOT_THRESHOLD samples. */
    if(PM32_HOT_THRESHOLD>1u) assert(!enter(a,true));
    uint32_t first=warm(a); assert(rt.write_pages[a>>12]&&rt.write_pages[4]);
    assert(rt.links[pm32_link_slot(a)].code==first);
    assert(!rt.link_miss(&rt,b)); pm32_cache_end();
    /* RM16 protection changes independently of PM32 translations. */
    xlat_code_map[0x4000u>>9]=0;
    xlat_code_map[0x5000u>>9]=1;
    pm32_cache_rm16_changed();
    assert(enter(a,false)==first);
    assert(!rt.write_pages[4] && rt.write_pages[5]);
    pm32_cache_end();
    xlat_code_map[0x5000u>>9]=0;
    pm32_cache_rm16_changed();
    uint32_t second=warm(b); pm32_cache_end();
    uint32_t third=warm(c); assert(rt.write_pages[c>>12]&&rt.write_pages[(c+5)>>12]); pm32_cache_end();
    /* Each outer pass begins with no old native links. On first link miss
     * validate the target, then repeated lookups of the same region do not
     * compare source again. */
    assert(enter(a,false)==first); assert(rt.links[pm32_link_slot(b)].code==0);
    assert(!rt.write_pages[5] && !rt.write_pages[c>>12] && !rt.write_pages[(c+5)>>12]);
    uint32_t checks=pm32_stats.checks;
    assert(rt.link_miss(&rt,b)==second); assert(pm32_stats.checks==checks+1);
    assert(rt.link_miss(&rt,b)==second); assert(pm32_stats.checks==checks+1);
    assert(rt.link_miss(&rt,c)==third); pm32_cache_end();
    /* A new chain must clear only its predecessor's published links/pages.
     * Check repeated transitions and deduplication of repeated publications. */
    for(unsigned k=0;k<1000;k++) {
        assert(enter(a,false)==first);
        assert(!rt.write_pages[b>>12] && !rt.write_pages[c>>12]);
        assert(!rt.links[pm32_link_slot(b)].code);
        for(unsigned j=0;j<8;j++) assert(rt.link_miss(&rt,b)==second);
        assert(rt.link_miss(&rt,c)==third);
        pm32_cache_end();
    }
    /* Host/interpreter writes may bypass the PM32 map between passes. */
    ram[b+1]^=0x40;
    assert(enter(a,false)==first); assert(!rt.link_miss(&rt,b));
    assert(!rt.links[pm32_link_slot(b)].code); assert(pm32_stats.invalid==1); pm32_cache_end();
    warm(b); pm32_cache_end();
    /* A native write to an unchecked source page is allowed. The target
     * must subsequently fail validation, not execute its old translation. */
    assert(enter(a,false)==first);
    assert(!rt.write_pages[b>>12]);
    ram[b+1]^=0x20;
    assert(!rt.link_miss(&rt,b) && pm32_stats.invalid==2);
    pm32_cache_end();
    warm(b); pm32_cache_end();
    /* Deadline, IRQ, direct hole, no compilation credit and rebinding. */
    irq=1; assert(!enter(a,true)); irq=0;
    assert(!enter(0xa0000,true));
    assert(!enter(0x100000,false));
    /* Exercise both slot and byte-arena eviction, using different roots.
     * No old link can survive another pass, including reuse of a slot. */
    for(unsigned i=0;i<300;i++) {
        uint32_t ip=0x140000+i*0x1000; program(ip,i);
        warm(ip); pm32_cache_end();
    }
    assert(pm32_stats.evicted>0);
    /* A repeatedly validated region must survive one-shot churn. */
    assert(enter(a,false)==first); pm32_cache_end();
    unsigned retained=0;
    for(unsigned i=0;i<300;i++) {
        if(enter(0x140000+i*0x1000,false)) { ++retained; pm32_cache_end(); }
    }
    assert(retained<=256u);
    pm32_cache_flush(); assert(!enter(b,false));
    warm(b); pm32_cache_end();
    pm32_runtime_set_memory(&rt,rt.x.mem_size,0x300000); assert(!enter(b,false));
    warm(b); pm32_cache_end();
    {
        /* JMP over 0x300 bytes that discovery never reads: the source
         * recheck covers the whole [lo, hi), so the gap must be copied. */
        const uint32_t g=0x2c0010;
        uint8_t over[]={0xe9,0,0,0,0};
        const uint32_t rel=0x300u-sizeof(over);
        for(unsigned i=0;i<4;i++) over[1+i]=(uint8_t)(rel>>(8*i));
        memset(ram+g,0x90,0x300);
        memcpy(ram+g,over,sizeof(over));
        const uint8_t tail[]={0xb8,1,0,0,0,0xc3};
        memcpy(ram+g+0x300,tail,sizeof(tail));
        const uint32_t rejected=pm32_stats.rejected;
        warm(g); pm32_cache_end();
        assert(pm32_stats.rejected==rejected);
    }
#if RUN_NATIVE
    /* Force a real lazy link miss within the same native frame, including
     * preservation of guest GPRs across the AAPCS resolver call. */
    const uint32_t from=0x121000, to=0x251000;
    uint8_t jump[]={0xb9,0x78,0x56,0x34,0x12,0xe9,0,0,0,0};
    uint32_t rel=to-(from+sizeof(jump));
    for(unsigned i=0;i<4;i++) jump[6+i]=(uint8_t)(rel>>(8*i));
    memcpy(ram+from,jump,sizeof(jump));
    /* MOV EAX,0x78563412; INT 3 (unsupported, exit before execution). */
    const uint8_t target[]={0xb8,0x12,0x34,0x56,0x78,0xcc};
    memcpy(ram+to,target,sizeof(target));
    warm(to); pm32_cache_end();
    warm(from); pm32_cache_end();
    uint32_t entry=enter(from,false); assert(entry);
    uint32_t refills=pm32_stats.refills;
    ((void (*)(pm32_runtime_t *,uint32_t))(uintptr_t)pm32_cache_entry())(&rt,entry);
    assert(rt.x.ip==to+5 && gpr[0]==0x78563412 && gpr[1]==0x12345678);
    assert(rt.x.budget==4093 && pm32_stats.refills==refills+1);
    pm32_cache_end();
    puts("PM32 native lazy link execution OK");
#endif
    pm32_cache_release();
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    printf("PM32 cache: %zu bytes, %u compilations, %u evictions, %u invalidations, %u source checks OK\n",
        storage_size,
        pm32_stats.translations,pm32_stats.evicted,pm32_stats.invalid,pm32_stats.checks);
    /* No room at all, then retry at the 32 KiB minimum after reset. */
    const size_t minimum=storage_size-XLAT_PM32_ARENA_SIZE+32768u;
    storage_limit=0;
    const uint32_t failures=pm32_stats.alloc_failed;
    assert(!enter(a,true) && !pm32_cache_arena_size());
    assert(!enter(a,true) && pm32_stats.alloc_failed==failures+1);
    pm32_cache_release();
    storage_limit=minimum;
    warm(a); pm32_cache_end();
    assert(storage_size==minimum && pm32_cache_arena_size()==32768u);
    for(unsigned i=0;i<200;i++) {
        uint32_t ip=0x140000+i*0x1000; program(ip,i);
        warm(ip); pm32_cache_end();
    }
    /* Release must refuse while an entry still owns a native frame. */
    warm(a);
    assert(!pm32_cache_release() && pm32_cache_entry());
    pm32_cache_end();
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    puts("PM32 allocation refusal and 32 KiB fallback OK");
    /* Fake a 100 us compilation, then require 900 us of guest work.
     * A flush and arbitrarily long wall-clock idle cannot forgive debt.
     * Exercise wraparound of timerawl during compilation. */
    storage_limit=SIZE_MAX;
    clock_word=UINT32_MAX-200u;
    assert(!enter(a,false)); /* allocate with zero simulated cost */
    compile_cost_us=100;
    warm(a); pm32_cache_end();
    const uint32_t built=pm32_stats.translations;
    pm32_cache_flush();
    for(unsigned i=0;i<16;i++) assert(!enter(b,true));
    assert(pm32_stats.translations==built);
    clock_word+=1000000u;
    assert(!enter(b,true));
    pm32_cache_credit(899u);
    assert(!enter(b,true));
    pm32_cache_credit(1u);
    warm(b); pm32_cache_end();
    assert(pm32_stats.translations==built+1);
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    puts("PM32 guest-time compilation credit and timer wrap OK");
    compile_cost_us=0;
    pm32_runtime_set_memory(&rt,rt.x.mem_size,sizeof(ram));
#if RUN_NATIVE
    sram=mmap(NULL,8192,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(sram!=MAP_FAILED);
#else
    static _Alignas(8) uint8_t local_sram[8192];
    sram=local_sram;
#endif
    const uint32_t start_promotions=pm32_stats.sram_promotions;
    uint32_t roots[]={a,b,c}, promoted[3], psram[3];
    for(unsigned i=0;i<3;i++) {
        program(roots[i],i+1); psram[i]=warm(roots[i]); pm32_cache_end();
        for(unsigned j=0;j<40;j++) {
            promoted[i]=enter(roots[i],false); assert(promoted[i]);
            assert(pm32_cache_entry()==((uint32_t)(uintptr_t)sram|1u));
            pm32_cache_end();
        }
        assert(promoted[i]!=psram[i]);
    }
    assert(pm32_stats.sram_promotions==start_promotions+3);
    /* The third root replaced the first slot. No old SRAM pointer may be
     * returned for the first root, including during active refills. */
    assert(enter(b,false)==promoted[1]);
    for(unsigned i=0;i<100;i++) assert(rt.link_miss(&rt,a)==psram[0]);
    assert(pm32_stats.sram_promotions==start_promotions+3);
    pm32_cache_end();
    assert(enter(a,false)==psram[0]); pm32_cache_end();
    ram[c+1]^=0x80;
    assert(!enter(c,false)); /* SRAM copy must never bypass source validation */
    pm32_cache_flush(); assert(!enter(b,false));
    warm(b); pm32_cache_end();
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size); munmap(sram,8192);
#else
    free(storage);
#endif
    storage=NULL; sram=NULL;
    puts("PM32 shared SRAM promotion, eviction and validation OK");
    /* Preserve exact comparison for every guest byte alignment, including
     * a changed instruction after promotion to an SRAM mirror. */
    for(unsigned align=0;align<4;align++) {
        const uint32_t ip=0x160ffcu+align;
        program(ip,align+1);
#if RUN_NATIVE
        sram=mmap(NULL,8192,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(sram!=MAP_FAILED);
#else
        sram=local_sram;
#endif
        warm(ip); pm32_cache_end();
        for(unsigned i=0;i<40;i++) { assert(enter(ip,false)); pm32_cache_end(); }
        const uint32_t invalid=pm32_stats.invalid;
        ram[ip+1]^=0x40;
        assert(!enter(ip,false)&&pm32_stats.invalid==invalid+1u);
        warm(ip); pm32_cache_end();
        assert(pm32_cache_release());
#if RUN_NATIVE
        munmap(storage,storage_size); munmap(sram,8192);
#else
        free(storage);
#endif
        storage=NULL; sram=NULL;
    }
    /* F1 and 0F 0B are unsupported roots in this XRIP decoder.
     * Neither may publish a native region. A changed root can warm again. */
    const uint32_t rejected_ip=0x170003u;
    ram[rejected_ip]=0xf1;
    const uint32_t rejects=pm32_stats.rejected, published=pm32_stats.translations;
    for(unsigned i=0;i<8;i++) assert(!enter(rejected_ip,true));
    assert(pm32_stats.rejected==rejects+1u&&pm32_stats.translations==published);
    pm32_cache_flush();
    ram[rejected_ip]=0x0f; ram[rejected_ip+1]=0x0b;
    for(unsigned i=0;i<8;i++) assert(!enter(rejected_ip,true));
    assert(pm32_stats.rejected==rejects+2u&&pm32_stats.translations==published);
    pm32_cache_flush(); program(rejected_ip,7); warm(rejected_ip); pm32_cache_end();
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    puts("PM32 source alignment, mutation and root refusal OK");
    /* The admission filter consumes exactly the cold samples skipped by
     * the full entry path. Published hints never authorize execution. */
    program(a,11); program(b,12); warm(a); pm32_cache_end();
    assert(pm32_cache_has_entry(a)&&pm32_cache_resume_hint(a));
    assert(!pm32_cache_has_entry(b)&&!pm32_cache_resume_hint(b));
    for(unsigned j=0;j+1u<PM32_HOT_THRESHOLD;j++)
        assert(!pm32_cache_probe(ram,rt.x.mem_size,rt.ext_end,b,true));
    assert(pm32_cache_probe(ram,rt.x.mem_size,rt.ext_end,b,true));
    assert(enter(b,true)); pm32_cache_end();
    assert(pm32_cache_has_entry(b));
    assert(enter(a,false));
    const uint32_t bcode=rt.link_miss(&rt,b); assert(bcode);
    pm32_cache_end();
    const uint32_t old_checks=pm32_stats.checks, old_reuse=pm32_stats.pass_reuses;
    bool allow=false; rt.x.ip=b;
    assert(pm32_cache_continue(&rt,&allow)==bcode);
    assert(pm32_stats.checks==old_checks&&pm32_stats.pass_reuses==old_reuse+1u);
    assert(rt.write_pages[a>>12]&&rt.write_pages[b>>12]);
    pm32_cache_end();
    /* Normal begin must recheck after an arbitrary external write. */
    ram[b+1]^=0x20;
    assert(pm32_cache_has_entry(b));
    assert(!enter(b,false));
    assert(!pm32_cache_has_entry(b)&&!pm32_cache_resume_hint(b));
    /* Compile between native chains: retain protected pages but clear
     * pointers before eviction, including on a small arena. */
    const uint32_t d=0x190003u; program(d,3);
    for(unsigned j=0;j+1u<PM32_HOT_THRESHOLD;j++)
        assert(!pm32_cache_probe(ram,rt.x.mem_size,rt.ext_end,d,true));
    assert(enter(a,false)); pm32_cache_end();
    rt.x.ip=d; allow=true;
    assert(pm32_cache_continue(&rt,&allow));
    assert(rt.write_pages[a>>12]&&rt.write_pages[d>>12]);
    assert(!rt.links[pm32_link_slot(a)].code||pm32_link_slot(a)==pm32_link_slot(d));
    pm32_cache_end();
    pm32_cache_rm16_changed(); rt.x.ip=a; allow=false;
    const uint32_t recheck=pm32_stats.checks;
    assert(pm32_cache_continue(&rt,&allow));
    assert(pm32_stats.checks==recheck+1u); pm32_cache_end();
    pm32_cache_flush(); assert(!pm32_cache_resume_hint(a));
    /* Repeated adjacent compilation may leave checked pages of evicted
     * regions in the journal. Force a reset at its capacity. */
    const uint32_t reuse_before=pm32_stats.pass_reuses;
    const uint32_t evict_before=pm32_stats.evicted;
    for(unsigned k=0;k<600;k++) program(0x100000u+k*4096u,k);
    warm(0x100000u); pm32_cache_end();
    for(unsigned k=1;k<600;k++) {
        const uint32_t ip=0x100000u+k*4096u;
        for(unsigned j=0;j+1u<PM32_HOT_THRESHOLD;j++)
            assert(!pm32_cache_probe(ram,rt.x.mem_size,rt.ext_end,ip,true));
        rt.x.ip=ip; allow=true;
        assert(pm32_cache_continue(&rt,&allow));
        assert(rt.write_pages[ip>>12]);
        pm32_cache_end();
    }
    assert(pm32_stats.pass_reuses>=reuse_before+590u);
    assert(pm32_stats.evicted>evict_before);
    /* The two low 9-bit groups cancel in the primary index hash.
     * Five or more roots here used to hide live entries without any
     * region eviction. All eight must remain usable without compiling. */
    pm32_cache_flush();
    pm32_cache_credit(32768u);
    const uint32_t collision=0x180000u, stride=0x201u;
    const uint32_t initial_evictions=pm32_stats.evicted;
    for(unsigned i=0;i<8;i++) {
        const uint32_t ip=collision+i*stride;
        program(ip,i); warm(ip); pm32_cache_end();
    }
    assert(pm32_stats.evicted==initial_evictions);
    for(unsigned i=0;i<8;i++) {
        assert(enter(collision+i*stride,false)); pm32_cache_end();
    }
    /* A stale primary slot must not end the search. Validate the
     * alternate entry against guest writes and reuse the vacant slot. */
    const uint32_t alternate=collision+4u*stride;
    ram[collision+1u]^=1u;
    assert(!enter(collision,false));
    assert(enter(alternate,false)); pm32_cache_end();
    ram[alternate+1u]^=1u;
    assert(!enter(alternate,false));
    warm(alternate); pm32_cache_end();
    warm(collision); pm32_cache_end();
    for(unsigned i=0;i<8;i++) {
        assert(enter(collision+i*stride,false)); pm32_cache_end();
    }
    /* Both models coexist; EIP-only links must not survive a switch.
     * Alternate real entries, including native continuations, without
     * recompilation, and revalidate both variants after guest mutation. */
    pm32_cache_flush();
    pm32_cache_credit(32768u);
    program(a,1); const uint32_t flat_code=warm(a); pm32_cache_end();
    rt.x.seg_base[PM32_DS]=0x100000u;
    assert(!pm32_cache_probe_mode(ram,rt.x.mem_size,rt.ext_end,a,false,true));
    assert(!enter(a,false)&&!pm32_cache_has_entry(a));
    assert(pm32_cache_resume_hint(a));
    assert(!pm32_cache_resume_hint_mode(a,true));
    const uint32_t segmented_code=warm(a); pm32_cache_end();
    assert(segmented_code!=flat_code);
    assert(pm32_cache_resume_hint(a)&&pm32_cache_resume_hint_mode(a,true));
    const uint32_t model_translations=pm32_stats.translations;
    for(unsigned i=0;i<16;i++) {
        rt.x.seg_base[PM32_DS]=0;
        assert(enter(a,false)==flat_code); pm32_cache_end();
        rt.x.seg_base[PM32_DS]=0x100000u+(i<<12);
        rt.x.ip=a; allow=false;
        assert(pm32_cache_continue(&rt,&allow)==segmented_code);
        assert(rt.links[pm32_link_slot(a)].code==segmented_code);
        pm32_cache_end();
    }
    assert(pm32_stats.translations==model_translations);
    ram[a+1]^=0x20;
    rt.x.seg_base[PM32_DS]=0;
    assert(!enter(a,false)&&!pm32_cache_resume_hint(a));
    rt.x.seg_base[PM32_DS]=0x100000u;
    assert(!enter(a,false)&&!pm32_cache_resume_hint_mode(a,true));
    rt.x.seg_base[PM32_DS]=0;
    /* Kept links: a link into a protected source survives a fresh pass,
     * and its source page stays refused to native stores. A revocation,
     * an RM16 change and a compile drop them; an unprotected target is
     * never kept. */
    pm32_cache_flush(); pm32_cache_credit(32768u);
    program(a,1); program(b,2); program(c,3);
    const uint32_t ka=warm(a); pm32_cache_end();
    const uint32_t kb=warm(b); pm32_cache_end();
    const uint32_t kc=warm(c); pm32_cache_end();
    protect_lo=b; protect_hi=b+6u; pm32_test_protected=protected_range;
    assert(enter(a,false)==ka);
    assert(rt.link_miss(&rt,b)==kb && rt.link_miss(&rt,c)==kc); pm32_cache_end();
#if XLAT_LOG
    const uint32_t kept=pm32_stats.links_kept;
#endif
    const uint32_t kchecks=pm32_stats.checks;
    for(unsigned i=0;i<4;i++) {
        assert(enter(a,false)==ka);
        assert(link_code(b)==kb && !link_code(c));
        /* The whole journal is kept: c's page too (only conservative). */
        assert(rt.write_pages[b>>12] && rt.write_pages[c>>12]);
        pm32_cache_end();
    }
#if XLAT_LOG
    assert(pm32_stats.links_kept==kept+4u);
#endif
    /* Only the root itself is checked in each of these passes. */
    assert(pm32_stats.checks==kchecks+4u);
    /* Revoked protection (an MPU fault on a guest write): the next pass
     * drops the link and the target is checked again. */
    ram[b+1]^=0x40; ++pm32_test_revocations;
    assert(enter(a,false)==ka && !link_code(b) && !rt.write_pages[b>>12]);
    const uint32_t kinvalid=pm32_stats.invalid;
    assert(!rt.link_miss(&rt,b) && pm32_stats.invalid==kinvalid+1u); pm32_cache_end();
    program(b,2); const uint32_t kb2=warm(b); pm32_cache_end();
    assert(enter(a,false)==ka && rt.link_miss(&rt,b)==kb2); pm32_cache_end();
    assert(enter(a,false)==ka && link_code(b)==kb2); pm32_cache_end();
    pm32_cache_rm16_changed();
    assert(enter(a,false)==ka && !link_code(b) && !rt.write_pages[b>>12]);
    assert(rt.link_miss(&rt,b)==kb2); pm32_cache_end();
    assert(enter(a,false)==ka && link_code(b)==kb2); pm32_cache_end();
    /* A compile may evict or move code: no link survives it. */
    const uint32_t f=0x34a000; program(f,4);
    warm(f); pm32_cache_end();
    assert(enter(a,false)==ka && !link_code(b) && !rt.write_pages[b>>12]); pm32_cache_end();
    pm32_test_protected=NULL; ++pm32_test_revocations;
    assert(enter(a,false)==ka && rt.link_miss(&rt,b)==kb2); pm32_cache_end();
    assert(enter(a,false)==ka && !link_code(b)); pm32_cache_end();
    /* A kept link must not keep entering the PSRAM copy of a region that
     * has since been promoted to SRAM. */
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size);
    sram=mmap(NULL,8192,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(sram!=MAP_FAILED);
#else
    free(storage);
    static _Alignas(8) uint8_t sticky_sram[8192];
    sram=sticky_sram;
#endif
    storage=NULL;
    pm32_cache_credit(32768u);
    /* MOV EAX,1; JZ +0; RET: two published entries, b and b+7. The kept
     * link enters b+7; promotion happens at the root b. */
    const uint8_t two[]={0xb8,1,0,0,0,0x74,0x00,0xc3};
    memcpy(ram+b,two,sizeof(two));
    const uint32_t b7=b+7u;
    const uint32_t sa=warm(a); pm32_cache_end();
    warm(b); pm32_cache_end();
    protect_lo=b; protect_hi=b+8u;
    pm32_test_protected=protected_range; ++pm32_test_revocations;
    assert(enter(a,false)==sa);
    const uint32_t sb7=rt.link_miss(&rt,b7); assert(sb7); pm32_cache_end();
    assert(enter(a,false)==sa && link_code(b7)==sb7); pm32_cache_end();
    for(unsigned j=0;j<40;j++) { assert(enter(b,false)); pm32_cache_end(); }
    assert(enter(a,false)==sa && link_code(b7)!=sb7);
    const uint32_t sb7s=rt.link_miss(&rt,b7);
    assert(sb7s && sb7s!=sb7); pm32_cache_end();
    assert(enter(a,false)==sa && link_code(b7)==sb7s); pm32_cache_end();
    pm32_test_protected=NULL; ++pm32_test_revocations;
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(sram,8192);
#endif
    sram=NULL;
    assert(!pm32_resume_tags&&!pm32_cache_resume_hint(a));
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    /* A native branch runs out of compile credit. The next interpreter
     * sample is in the middle of a different block. Only the queued EIP
     * should compile, and it must never be returned for that other PC. */
    program(a,1); program(b,2); program(c,3);
    compile_cost_us=100;
    warm(a); pm32_cache_end();
    const uint32_t queued_before=pm32_stats.translations;
    for(unsigned j=0;j<PM32_HOT_THRESHOLD;j++) {
        assert(enter(a,false)); pm32_cache_end();
        rt.x.ip=b; allow=true;
        assert(!pm32_cache_continue(&rt,&allow) && allow);
    }
    assert(!pm32_cache_has_entry(b));
    program(b,4); /* data changed while the address was pending */
    pm32_cache_credit(900u);
    for(unsigned j=0;j<PM32_HOT_THRESHOLD;j++) assert(!enter(c,true));
    assert(rt.x.ip==c && !pm32_cache_entry() && !pm32_cache_has_entry(c));
    assert(pm32_stats.translations==queued_before+1 && pm32_cache_has_entry(b));
    assert(enter(b,false)); pm32_cache_end();
    program(b,5);
    assert(!enter(b,false) && !pm32_cache_has_entry(b));
    assert(!enter(c,true)); /* deferred work was charged, too */
    pm32_cache_credit(900u);
    compile_cost_us=0;
    warm(c); pm32_cache_end();

    /* An unavailable compiler slot also defers. A flush or memory model
     * change must forget it, even with the same backing and guest EIP. */
    for(unsigned mode=0;mode<2;mode++) {
        pm32_cache_flush();
        warm(a); pm32_cache_end();
        for(unsigned j=0;j<PM32_HOT_THRESHOLD;j++) {
            assert(enter(a,false)); pm32_cache_end();
            rt.x.ip=b; allow=false;
            assert(!pm32_cache_continue(&rt,&allow));
        }
        if(mode) rt.x.seg_base[PM32_DS]=0x100000u;
        else pm32_cache_flush();
        warm(c); pm32_cache_end();
        assert(!pm32_cache_has_entry(b));
        rt.x.seg_base[PM32_DS]=0;
    }
    pm32_cache_flush();
    puts("PM32 deferred branch admission, source, credit and reset OK");
    /* Local leaf across a page boundary. Mutating only the callee
     * invalidates the caller and both secondary entries together. */
    const uint32_t caller=0x13fff8;
    const uint8_t local[]={0xe8,3,0,0,0,0x49,0x75,0xf8,0x40,0xc3};
    memcpy(ram+caller,local,sizeof local);
    warm(caller);
    assert(rt.write_pages[caller>>12] && rt.write_pages[(caller+8)>>12]);
    pm32_cache_end();
    assert(pm32_cache_has_entry(caller+5) && pm32_cache_has_entry(caller+8));
    ram[caller+8]=0x48;
    assert(!enter(caller,false));
    assert(!pm32_cache_has_entry(caller+5) && !pm32_cache_has_entry(caller+8));
    /* Compile the leaf first, then its caller. A local loop must still
     * cover both pages and validate the callee as part of the caller. */
    pm32_cache_flush();
    memcpy(ram+caller,local,sizeof local);
    warm(caller+8); pm32_cache_end();
    warm(caller);
    assert(rt.write_pages[caller>>12] && rt.write_pages[(caller+8)>>12]);
    pm32_cache_end();
    assert(pm32_cache_has_entry(caller+5));
    ram[caller+8]=0x48;
    assert(!enter(caller,false));
    assert(!pm32_cache_has_entry(caller+5));
    /* A new entry before an already complete loop should link to it. */
    pm32_cache_flush();
    memcpy(ram+caller,local,sizeof local);
    ram[caller-1]=0x90;
    const uint32_t complete=warm(caller); pm32_cache_end();
    warm(caller-1); pm32_cache_end();
    assert(enter(caller,false)==complete); pm32_cache_end();
    /* Last byte of the RET inside and just outside the 128-byte limit. */
    for(unsigned off=126;off<=127;off++) {
        pm32_cache_flush();
        memcpy(ram+caller,local,sizeof local);
        ram[caller+1]=(uint8_t)(off-5u);
        ram[caller+off]=0x40; ram[caller+off+1]=0xc3;
        warm(caller+off); pm32_cache_end();
        warm(caller); pm32_cache_end();
        assert(pm32_cache_has_entry(caller+5)==(off==126));
    }
    /* A distant caller owns the leaf. Keep both forward and backward
     * CALLs in the loop even when the owner extends beyond the window.
     * Place the CALL across a snapshot chunk boundary. */
    for(unsigned backward=0;backward<2;backward++) {
        pm32_cache_flush();
        const uint32_t start=0x1520ea, loop=start+20, other=start+160;
        const uint32_t leaf=backward?start+2:loop+8;
        const uint8_t distant[]={0xe8,(uint8_t)(leaf-(other+5u)),0xff,0xff,0xff,0xc3};
        memset(ram+start,0x90,20);
        memcpy(ram+loop,local,sizeof local);
        if(backward) {
            const uint8_t skip[]={0xeb,2,0x40,0xc3};
            memcpy(ram+start,skip,sizeof skip);
            memset(ram+loop+1,0xff,4);
            ram[loop+1]=(uint8_t)(leaf-(loop+5u));
            ram[loop+7]=(uint8_t)(start-(loop+8u)); /* branch back over leaf */
        }
        memcpy(ram+other,distant,sizeof distant);
        warm(other); pm32_cache_end();
        assert(pm32_cache_has_entry(leaf));
        warm(start); pm32_cache_end();
        assert(pm32_cache_has_entry(loop+5));
        assert(enter(leaf,false)); pm32_cache_end();
    }
    /* A straight continuation has no back edge. The existing leaf stays
     * independent, so changing it cannot invalidate the caller. */
    pm32_cache_flush();
    memcpy(ram+caller,local,sizeof local);
    ram[caller+5]=0xc3;
    const uint32_t separate=warm(caller+8); pm32_cache_end();
    warm(caller); pm32_cache_end();
    assert(enter(caller+8,false)==separate); pm32_cache_end();
    ram[caller+8]=0x48;
    assert(enter(caller,false)); pm32_cache_end();
    assert(!enter(caller+8,false));
    assert(pm32_cache_release());
#if RUN_NATIVE
    munmap(storage,storage_size);
#else
    free(storage);
#endif
    storage=NULL;
    puts("PM32 admission, continuation, and external-writer boundary OK");
    return 0;
}
