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
void *xlat_pm32_alloc(size_t n)
{
    assert(!storage); storage_size=n;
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
#if RUN_NATIVE
    __builtin___clear_cache((char *)start,(char *)start+len);
#else
    (void)start; (void)len;
#endif
}
static uint32_t cond(xlat_rt_t *rt,uint32_t cc) { (void)rt; (void)cc; return 0; }
static uint32_t resolve(xlat_rt_t *rt) { return rt->eflags; }
static uint8_t ram[0x400000];
static uint32_t gpr[8],clock_word;
static uint8_t irq;
static pm32_runtime_t rt;
static uint32_t enter(uint32_t ip,bool allow)
{
    rt.x.ip=ip; rt.x.budget=4096; rt.x.wall_deadline=1000; clock_word=0;
    return pm32_cache_begin(&rt,&allow);
}
static uint32_t warm(uint32_t ip)
{
    uint32_t code=0;
    for(unsigned i=0;i<3 && !code;i++) code=enter(ip,true);
    assert(code && pm32_cache_entry());
    return code;
}
static void program(uint32_t ip,unsigned value)
{
    /* MOV EAX,imm32; RET -- direct code source, full EIP. */
    const uint8_t p[]={0xb8,(uint8_t)value,0,0,0,0xc3};
    memcpy(ram+ip,p,sizeof(p));
}
int main(void)
{
    rt.x.mem=ram; rt.x.mem_size=0xa0000; rt.ext_end=sizeof(ram);
    rt.x.gpr=gpr; rt.x.intr=&irq; rt.x.clock=&clock_word; rt.x.eflags=2;
    rt.condition=cond; rt.resolve=resolve;
    const uint32_t a=0x120100,b=0x223200,c=0x33affe;
    program(a,1); program(b,2); program(c,3);
    /* Both pages must be protected for a source crossing 4 KiB. */
    xlat_code_map[0x4000u>>9]=1;
    assert(!enter(a,true));
    uint32_t first=warm(a); assert(rt.write_pages[a>>12]&&rt.write_pages[4]);
    assert(rt.links[pm32_link_slot(a)].code==first);
    assert(!rt.link_miss(&rt,b)); pm32_cache_end();
    uint32_t second=warm(b); pm32_cache_end();
    uint32_t third=warm(c); assert(rt.write_pages[c>>12]&&rt.write_pages[(c+5)>>12]); pm32_cache_end();
    /* Each outer pass begins with no old native links. On first link miss
     * validate the target, then repeated lookups of the same region do not
     * compare source again. */
    assert(enter(a,false)==first); assert(rt.links[pm32_link_slot(b)].code==0);
    uint32_t checks=pm32_stats.checks;
    assert(rt.link_miss(&rt,b)==second); assert(pm32_stats.checks==checks+1);
    assert(rt.link_miss(&rt,b)==second); assert(pm32_stats.checks==checks+1);
    assert(rt.link_miss(&rt,c)==third); pm32_cache_end();
    /* Host/interpreter writes may bypass the PM32 map between passes. */
    ram[b+1]^=0x40;
    assert(enter(a,false)==first); assert(!rt.link_miss(&rt,b));
    assert(!rt.links[pm32_link_slot(b)].code); assert(pm32_stats.invalid==1); pm32_cache_end();
    assert(enter(b,true)); pm32_cache_end();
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
    for(unsigned i=0;i<200;i++) {
        uint32_t ip=0x140000+i*0x1000; program(ip,i);
        warm(ip); pm32_cache_end();
    }
    assert(pm32_stats.evicted>0); assert(!enter(a,false));
    pm32_cache_flush(); assert(!enter(b,false));
    warm(b); pm32_cache_end();
    rt.ext_end=0x300000; assert(!enter(b,false));
    warm(b); pm32_cache_end();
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
    return 0;
}
