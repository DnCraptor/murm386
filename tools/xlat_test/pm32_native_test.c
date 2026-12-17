/* Standalone native PM32 test. Host: emitter and helper tests; ARM/Linux:
 * also executes the generated Thumb-2 regions through the trampoline. */
#define _GNU_SOURCE
#include "pm32_native.h"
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
#define CAP 32768u
#define BASE 0x123450u
#define MEM_SIZE 0x180000u
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"PM32 native test line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static pm32_graph_t graph;
static pm32_native_workspace_t scratch;
static pm32_native_region_t region;
static _Alignas(4) uint8_t code[CAP+4];
static uint32_t seed=0x2350386u;
static uint32_t rng(void) { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed; }
static uint32_t parity_flag(uint32_t v)
{
    unsigned n=0; for(unsigned i=0;i<8;i++) n+=(v>>i)&1u;
    return (n&1u)?0:4u;
}
static uint32_t szp_ref(uint32_t v,unsigned w)
{
    return (!v?0x40u:0u)|(((v>>(w-1))&1u)<<7)|parity_flag(v);
}
/* Independent implementation of the existing lazy FLAGS contract. */
static uint32_t resolve(xlat_rt_t *rt)
{
    if(rt->lazy_op) {
        const unsigned shift=rt->lazy_op&31u, kind=rt->lazy_op>>5, w=32-shift;
        const uint32_t r=rt->lazy_result, a=rt->lazy_dst, b=rt->lazy_src;
        uint32_t f=szp_ref(r>>shift,w)|rt->lazy_cf|((((r^a)&(r^b))>>31)<<11);
        if(kind!=3) { uint32_t c=a^b^r; if(kind==2)c=~c; f|=(c>>shift)&16u; }
        rt->eflags=(rt->eflags&~0x8d5u)|f; rt->lazy_op=0;
    }
    return rt->eflags;
}

#if RUN_NATIVE
static uint32_t cond(xlat_rt_t *rt,uint32_t cc)
{
    const uint32_t f=resolve(rt);
    bool c=f&1u,z=f&64u,s=f&128u,o=f&2048u,p=f&4u;
    bool t[]={o,c,z,c||z,s,p,s!=o,z||s!=o};
    return t[cc>>1]!=(cc&1u);
}
#endif
/* Run on all hosts: scalar reference follows XRIP's one-step REP model.
 * Compare full registers, memory, flags, debit and restart reason. */
static uint32_t string_ref_read(const uint8_t *p,unsigned n)
{
    uint32_t v=0;
    for(unsigned j=0;j<n;j++) v|=(uint32_t)p[j]<<(8*j);
    return v;
}
static unsigned string_ref(pm32_runtime_t *rt,unsigned op,unsigned n,unsigned addr16,unsigned rep)
{
    uint32_t *g=rt->x.gpr, am=addr16?65535u:UINT32_MAX;
    uint32_t dm=(uint32_t)((UINT64_C(1)<<(n*8u))-1u);
    bool backwards=(rt->x.eflags&1024u)!=0;
    ++rt->x.budget;
    while(rt->x.budget>0 && !*rt->x.intr && (int32_t)(*rt->x.clock-rt->x.wall_deadline)<0) {
        unsigned s=g[6]&am,d=g[7]&am;
        if(rep&&!(g[1]&am)) { --rt->x.budget; return 0; }
        bool read_s=op==0xa4||op==0xa6||op==0xac;
        bool use_d=op!=0xac, wr=op==0xa4||op==0xaa;
        for(unsigned j=0;j<n;j++) {
            uint64_t a=(uint64_t)s+j,b=(uint64_t)d+j;
            if(read_s && !(a<rt->x.mem_size||(a>=PM32_EXT_BASE&&a<rt->ext_end))) return XLAT_EXIT_SIDE;
            if(use_d && !(b<rt->x.mem_size||(b>=PM32_EXT_BASE&&b<rt->ext_end))) return XLAT_EXIT_SIDE;
            /* A single access may not bridge two direct ranges. */
            if(read_s && s<rt->x.mem_size && a>=rt->x.mem_size) return XLAT_EXIT_SIDE;
            if(use_d && d<rt->x.mem_size && b>=rt->x.mem_size) return XLAT_EXIT_SIDE;
            if(wr&&rt->write_pages[b>>PM32_PAGE_SHIFT]) return XLAT_EXIT_SIDE;
        }
        uint32_t a=read_s?string_ref_read(rt->x.mem+s,n):g[0]&dm;
        bool stop=false;
        if(wr) for(unsigned j=0;j<n;j++) rt->x.mem[d+j]=(uint8_t)(a>>(8*j));
        else if(op==0xac) g[0]=(g[0]&~dm)|a;
        else {
            uint32_t b=string_ref_read(rt->x.mem+d,n),r=(a-b)&dm;
            uint32_t sign=(uint32_t)1<<(n*8-1);
            uint32_t f=szp_ref(r,n*8)|(a<b)|((a^b^r)&16u)|
                       (((a^b)&(a^r)&sign)?2048u:0u);
            rt->x.eflags=(rt->x.eflags&~0x8d5u)|f;
            rt->x.lazy_op=0;rt->x.lazy_cf=(uint8_t)(f&1u);
            stop=rep==0xf3?a!=b:rep==0xf2&&a==b;
        }
        if(read_s) g[6]=(g[6]&~am)|((backwards?s-n:s+n)&am);
        if(use_d) g[7]=(g[7]&~am)|((backwards?d-n:d+n)&am);
        --rt->x.budget;
        if(!rep) return 0;
        g[1]=(g[1]&~am)|((g[1]-1)&am);
        if(stop) return 0;
    }
    return XLAT_EXIT_BUDGET;
}
static unsigned port_calls,port_limit,port_stop;
static uint32_t port_ctls[8],port_values[8];
static uint32_t port_probe(void *runtime,uint32_t ctl,uint32_t value)
{
    pm32_runtime_t *rt=runtime;
    if(port_calls>=port_limit) return 0;
    CHECK(port_calls<8);
    port_ctls[port_calls]=ctl;port_values[port_calls]=value;
    rt->io_value=0x89abcdefu+port_calls++;
    if(ctl&PM32_IO_CLI) rt->x.eflags&=~0x200u;
    if(ctl&PM32_IO_STI) rt->x.eflags|=0x200u;
    return port_stop?2u:1u;
}
static void port_string_check(void)
{
    static uint8_t mem[MEM_SIZE],pages[MEM_SIZE>>PM32_PAGE_SHIFT];
    unsigned cases=0;
    for(unsigned bytes=1;bytes<=4;bytes*=2) for(unsigned a16=0;a16<2;a16++)
    for(unsigned df=0;df<2;df++) for(unsigned out=0;out<2;out++)
    for(unsigned repeat=0;repeat<3;repeat++) for(unsigned limit=0;limit<4;limit++) {
        const unsigned rep=repeat==1?0xf3u:repeat==2?0xf2u:0u;
        const unsigned count=rep?3u:1u, done=count<limit?count:limit;
        const uint32_t mask=a16?0xffffu:UINT32_MAX, data=bytes==1?255u:bytes==2?65535u:UINT32_MAX;
        const uint32_t base=a16?0x4100u:0x130100u;
        uint32_t g[8]={0},clk=0;uint8_t irq=0;
        g[1]=(a16?0xabcd0000u:0u)|3u;g[2]=0x123403c0u;
        g[6]=(a16?0x43210000u:0u)|base;g[7]=(a16?0x87650000u:0u)|base;
        const uint32_t si=g[6],di=g[7],cx=g[1];
        const uint32_t step=df?0u-bytes:bytes;
        pm32_runtime_t rt={.x={.mem=mem,.mem_size=0xa0000u,.gpr=g,.budget=9,
            .intr=&irq,.clock=&clk,.wall_deadline=100,.eflags=0x202u|(df?0x400u:0u)},
            PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=pages,.page_count=sizeof(pages),.io=port_probe};
        for(unsigned j=0;j<count;j++) {
            uint32_t v=0x12345678u+j;
            memcpy(mem+(base+step*j),&v,bytes);
        }
        port_calls=0;port_limit=limit;port_stop=0;
        const uint32_t ctl=(out?0x6eu:0x6cu)|(bytes<<8)|(a16?0x1000u:0u)|(rep<<16)|(PM32_DS<<24);
        CHECK(pm32_string_exec(&rt,ctl)==(done==count?0u:XLAT_EXIT_SIDE));
        CHECK(port_calls==done);
        CHECK(rt.x.budget==10-(int)done-(rep&&done==count?1:0));
        CHECK(g[6]==(out?((si&~mask)|((si+step*done)&mask)):si));
        CHECK(g[7]==(out?di:((di&~mask)|((di+step*done)&mask))));
        CHECK(g[1]==(rep?((cx&~mask)|((cx-done)&mask)):cx));
        for(unsigned j=0;j<done;j++) {
            CHECK(port_ctls[j]==(0x3c0u|(bytes<<16)|(out?PM32_IO_OUT:0u)));
            if(out) CHECK(port_values[j]==((0x12345678u+j)&data));
            else { uint32_t v=0;memcpy(&v,mem+(base+step*j),bytes);CHECK(v==((0x89abcdefu+j)&data)); }
        }
        ++cases;
    }
    /* A refused INS destination must not consume a device input. */
    uint32_t g[8]={0},clk=0;uint8_t irq=0;
    g[1]=2;g[7]=0x130fffu;g[2]=0x3c0;
    pm32_runtime_t rt={.x={.mem=mem,.mem_size=0xa0000u,.gpr=g,.budget=9,
        .intr=&irq,.clock=&clk,.wall_deadline=100,.eflags=0x202u},
        PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=pages,.page_count=sizeof(pages),.io=port_probe};
    pages[0x131]=1;port_calls=0;port_limit=8;
    CHECK(pm32_string_exec(&rt,0x6du|(4u<<8)|(0xf3u<<16)|(PM32_DS<<24))==XLAT_EXIT_SIDE);
    CHECK(!port_calls&&g[7]==0x130fffu&&g[1]==2&&rt.x.budget==10);
#if XLAT_LOG
    CHECK(rt.side_kind==PM32_SIDE_CODE&&rt.side_addr==0x130fffu);
#endif
    pages[0x131]=0;++cases;
    printf("PM32 port string helper: %u cases OK\n",cases);
}

/* The VGA probe is deliberately separate from guest RAM. A direct host
 * pointer in the aperture would not produce the expected values/events. */
static uint8_t vga_probe_mem[0x20000];
static unsigned vga_reads,vga_writes;
static uint32_t vga_probe_read(uint32_t addr,unsigned bytes)
{
    CHECK(addr>=0xa0000u&&addr<=0xc0000u-bytes);
    uint32_t v=0;
    memcpy(&v,vga_probe_mem+addr-0xa0000u,bytes);
    ++vga_reads; return v;
}
static void vga_probe_write(uint32_t addr,uint32_t value,unsigned bytes)
{
    CHECK(addr>=0xa0000u&&addr<=0xc0000u-bytes);
    memcpy(vga_probe_mem+addr-0xa0000u,&value,bytes); ++vga_writes;
}
/* Bulk REP MOVSD into VGA: RAM source, plain chain-4 destination. */
static const uint8_t *vga_copy_ram;
static unsigned vga_copies, vga_copy_refuse;
static uint32_t vga_probe_copy(uint32_t src,uint32_t dst,uint32_t len)
{
    CHECK(!(len&3u)&&len>=8u&&len<=2048u&&dst>=0xa0000u&&dst+len<=0xb0000u&&!((src|dst)&3u));
    if(vga_copy_refuse) return 0;
    memcpy(vga_probe_mem+dst-0xa0000u,vga_copy_ram+src,len); ++vga_copies;
    return len;
}
static unsigned vga_port_limit,vga_port_calls;
static uint32_t vga_port_value;
static uint32_t vga_port_probe(void *runtime,uint32_t ctl,uint32_t value)
{
    pm32_runtime_t *rt=runtime;
    CHECK((ctl&(PM32_IO_OUT|PM32_IO_VGA_SRC))==(PM32_IO_OUT|PM32_IO_VGA_SRC));
    if(vga_port_calls==vga_port_limit) return 0;
    ++vga_port_calls;
    vga_port_value=rt->vga_read(value,(ctl>>16)&15u);
    return 1;
}
static void vga_rmw_check(void)
{
    static uint8_t mem[MEM_SIZE],pages[MEM_SIZE>>PM32_PAGE_SHIFT];
    uint32_t g[8]={0},clk=0;uint8_t irq=0;
    pm32_runtime_t rt={.x={.mem=mem,.mem_size=0xa0000u,.gpr=g,.budget=9,
        .intr=&irq,.clock=&clk,.wall_deadline=100,.eflags=0x202u},
        PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=pages,.page_count=sizeof(pages),.resolve=resolve,
        .vga_read=vga_probe_read,.vga_write=vga_probe_write,.io=vga_port_probe};
    unsigned cases=0;
    for(unsigned width=16;width<=32;width*=2) for(unsigned op=0;op<4;op++)
    for(unsigned bit=0;bit<width;bit++) for(unsigned old=0;old<2;old++) {
        const uint32_t mask=1u<<bit,value=old?mask:0u;
        memcpy(vga_probe_mem+0x1000,&value,width/8u);
        rt.x.eflags=0x8d4u;rt.x.lazy_op=0;rt.x.lazy_cf=0;
        vga_reads=vga_writes=0;
        CHECK(pm32_bit_mem(&rt,0xa1000u,bit,width|(op<<8)|(PM32_DS<<12)));
        uint32_t result=0;memcpy(&result,vga_probe_mem+0x1000,width/8u);
        CHECK(result==(op==1?value|mask:op==2?value&~mask:op==3?value^mask:value));
        CHECK(vga_reads==1&&vga_writes==(op!=0)&&rt.x.eflags==(0x8d4u|old));
        ++cases;
    }
    vga_reads=vga_writes=0;rt.vga_write=NULL;
    CHECK(!pm32_bit_mem(&rt,0xa1000u,0,32|(1u<<8)|(PM32_DS<<12))&&!vga_reads);
    rt.vga_write=vga_probe_write;rt.vga_read=NULL;
    CHECK(!pm32_bit_mem(&rt,0xa1000u,0,32|(1u<<8)|(PM32_DS<<12))&&!vga_writes);
    rt.vga_read=vga_probe_read;
    CHECK(!pm32_bit_mem(&rt,0xbffffu,0,32|(1u<<8)|(PM32_DS<<12))&&!vga_reads&&!vga_writes);
    /* signed bit index and FS base: bit -1 is previous dword's bit 31. */
    rt.fs_gs_base[0]=0xa0000u;vga_probe_mem[0xfff]=0x80;
    CHECK(pm32_bit_mem(&rt,0x1000u,UINT32_MAX,32|0x400u|(PM32_FS<<12))&&rt.x.lazy_cf==1);
    cases+=4;
    for(unsigned bytes=1;bytes<=4;bytes*=2) for(unsigned df=0;df<2;df++)
    for(unsigned limit=0;limit<=3;limit++) {
        const uint32_t val=0x12345678u,mask=bytes==1?255u:bytes==2?65535u:UINT32_MAX;
        for(unsigned i=0;i<3;i++)memcpy(vga_probe_mem+0x1000+i*bytes,&val,bytes);
        g[6]=0xa1000u+(df?2u*bytes:0);const uint32_t start=g[6];g[1]=3;g[2]=0x3c0;
        rt.x.eflags=0x202u|(df?0x400u:0);rt.x.budget=9;vga_reads=0;vga_port_calls=0;vga_port_limit=limit;
        CHECK(pm32_string_exec(&rt,0x6eu|(bytes<<8)|(0xf3u<<16)|(PM32_DS<<24))==(limit==3?0:XLAT_EXIT_SIDE));
        CHECK(vga_reads==limit&&vga_port_calls==limit&&g[1]==3-limit);
        CHECK(g[6]==start+(df?0u-limit*bytes:limit*bytes));
        CHECK(rt.x.budget==10-(int32_t)limit-(limit==3));
        if(limit)CHECK(vga_port_value==(val&mask));
        ++cases;
    }
    printf("PM32 VGA bit/OUTS helper: %u cases OK\n",cases);
}

static void vga_string_check(void)
{
    static uint8_t mem[MEM_SIZE],pages[MEM_SIZE>>PM32_PAGE_SHIFT];
    const unsigned ops[]={0xa4,0xa6,0xaa,0xac,0xae};
    unsigned cases=0;
    for(unsigned i=0;i<5;i++) for(unsigned bytes=1;bytes<=4;bytes*=2)
    for(unsigned df=0;df<2;df++) for(unsigned repeat=0;repeat<3;repeat++)
    for(unsigned svid=0;svid<2;svid++) for(unsigned dvid=0;dvid<2;dvid++)
    for(unsigned unequal=0;unequal<2;unequal++) {
        const unsigned op=ops[i],rep=repeat==1?0xf3u:repeat==2?0xf2u:0;
        const bool src=op==0xa4||op==0xa6||op==0xac;
        const bool dst=op!=0xac, write=op==0xa4||op==0xaa, compare=op==0xa6||op==0xae;
        const uint32_t mask=bytes==1?255u:bytes==2?65535u:UINT32_MAX;
        const uint32_t value=0x89abcdefu&mask, other=(value^unequal)&mask;
        const uint32_t si=svid?0xa1000u:0x130000u,di=dvid?0xb1000u:0x140000u;
        const uint32_t step=df?0u-bytes:bytes;
        uint32_t g[8]={0},clk=0;uint8_t irq=0;
        g[0]=0x89abcdefu;g[1]=3;g[6]=si;g[7]=di;
        pm32_runtime_t rt={.x={.mem=mem,.mem_size=0xa0000u,.gpr=g,.budget=9,
            .intr=&irq,.clock=&clk,.wall_deadline=100,.eflags=0x202u|(df?0x400u:0u)},
            PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=pages,.page_count=sizeof(pages),
            .vga_read=vga_probe_read,.vga_write=vga_probe_write};
        for(unsigned j=0;j<3;j++) {
            uint32_t a=si+step*j,b=di+step*j;
            memcpy(svid?vga_probe_mem+a-0xa0000u:mem+a,&value,bytes);
            memcpy(dvid?vga_probe_mem+b-0xa0000u:mem+b,&other,bytes);
        }
        const unsigned done=rep&&!(compare&&(rep==0xf3u?unequal:!unequal))?3u:1u;
        vga_reads=vga_writes=0;
        CHECK(pm32_string_exec(&rt,op|(bytes<<8)|(rep<<16)|(PM32_DS<<24))==0);
        CHECK(vga_reads==done*((src&&svid)+(compare&&dvid)));
        CHECK(vga_writes==done*(write&&dvid));
        CHECK(g[6]==si+(src?step*done:0)&&g[7]==di+(dst?step*done:0));
        CHECK(g[1]==3u-(rep?done:0u));
        CHECK(rt.x.budget==10-(int)done-(rep&&done==3?1:0));
        if(compare) CHECK(((rt.x.eflags&0x40u)!=0)==!unequal);
        if(write) for(unsigned j=0;j<done;j++) {
            uint32_t v=0,b=di+step*j;
            memcpy(&v,dvid?vga_probe_mem+b-0xa0000u:mem+b,bytes);CHECK(v==value);
        }
        ++cases;
    }
    /* Preflight BOTH operands before reading VGA (which updates latches). */
    uint32_t g[8]={0},clk=0;uint8_t irq=0;
    g[1]=3;g[6]=0xa1000u;g[7]=0x130fffu;
    pm32_runtime_t rt={.x={.mem=mem,.mem_size=0xa0000u,.gpr=g,.budget=9,
        .intr=&irq,.clock=&clk,.wall_deadline=100,.eflags=0x202u},
        PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=pages,.page_count=sizeof(pages),
        .vga_read=vga_probe_read,.vga_write=vga_probe_write};
    pages[0x131]=1;vga_reads=vga_writes=0;
    const uint32_t movsd=0xa5u|(4u<<8)|(0xf3u<<16)|(PM32_DS<<24);
    CHECK(pm32_string_exec(&rt,movsd)==XLAT_EXIT_SIDE);
    CHECK(!vga_reads&&!vga_writes&&g[1]==3&&g[6]==0xa1000u&&g[7]==0x130fffu&&rt.x.budget==10);
    pages[0x131]=0;
    /* Crossing the end of VGA is still refused without a partial element. */
    g[7]=0xbffffu;rt.x.budget=9;
    CHECK(pm32_string_exec(&rt,movsd)==XLAT_EXIT_SIDE);
    CHECK(!vga_reads&&!vga_writes&&g[1]==3);
    /* Address16 + FS base, including preservation of the upper ESI/ECX. */
    rt.fs_gs_base[0]=0xa0000u;g[6]=0xabcd1000u;g[7]=0x12344000u;g[1]=0x98760003u;rt.x.budget=9;
    CHECK(pm32_string_exec(&rt,0xa4u|(1u<<8)|0x1000u|(0xf3u<<16)|(PM32_FS<<24))==0);
    CHECK(vga_reads==3&&g[6]==0xabcd1003u&&g[7]==0x12344003u&&g[1]==0x98760000u);
    /* OUTS must not read a VGA latch before a port refusal. */
    g[6]=0xa1000u;g[1]=3;rt.x.budget=9;vga_reads=0;
    CHECK(pm32_string_exec(&rt,0x6eu|(1u<<8)|(0xf3u<<16)|(PM32_DS<<24))==XLAT_EXIT_SIDE);
    CHECK(!vga_reads&&g[6]==0xa1000u&&g[1]==3);
    /* INS with an admitted port may write VGA using the normal callback. */
    g[7]=0xa1000u;g[2]=0x3c0;g[1]=3;rt.x.budget=9;rt.io=port_probe;
    port_calls=0;port_limit=8;port_stop=0;vga_writes=0;
    CHECK(pm32_string_exec(&rt,0x6cu|(1u<<8)|(0xf3u<<16)|(PM32_DS<<24))==0);
    CHECK(vga_writes==3&&port_calls==3&&g[7]==0xa1003u&&g[1]==0);
    /* REP MOVSD RAM -> VGA: chunks of at most 512 dwords through the bulk
     * callback, same registers and budget as the per-element path. */
    rt.io=NULL; rt.fs_gs_base[0]=0; rt.vga_copy=vga_probe_copy; vga_copy_ram=mem;
    for(unsigned i=0;i<4000;i++) mem[0x130000u+i]=(uint8_t)(i*7u+1u);
    g[6]=0x130000u;g[7]=0xa2000u;g[1]=1000;rt.x.budget=2000;vga_writes=vga_copies=0;
    CHECK(pm32_string_exec(&rt,movsd)==0);
    CHECK(vga_copies==2&&!vga_writes&&g[1]==0&&g[6]==0x130000u+4000u&&g[7]==0xa2000u+4000u);
    CHECK(rt.x.budget==1000&&!memcmp(vga_probe_mem+0x2000u,mem+0x130000u,4000));
    /* The budget bounds a chunk; the remainder continues later. */
    g[6]=0x130000u;g[7]=0xa3000u;g[1]=1000;rt.x.budget=100;vga_copies=0;
    CHECK(pm32_string_exec(&rt,movsd)==XLAT_EXIT_BUDGET);
    CHECK(vga_copies==1&&g[1]==899&&g[6]==0x130000u+404u&&rt.x.budget==0);
    /* Refused (e.g. not chain-4) or unaligned: per element. */
    vga_copy_refuse=1;g[6]=0x130000u;g[7]=0xa2000u;g[1]=3;rt.x.budget=9;vga_writes=0;
    CHECK(pm32_string_exec(&rt,movsd)==0&&vga_writes==3&&g[1]==0);
    vga_copy_refuse=0;g[6]=0x130001u;g[1]=3;rt.x.budget=9;vga_writes=vga_copies=0;
    CHECK(pm32_string_exec(&rt,movsd)==0&&vga_writes==3&&!vga_copies);
    rt.vga_copy=NULL;
    printf("PM32 VGA string helper: %u cases OK\n",cases+9u);
}

static void string_check(void)
{
    static uint8_t a[MEM_SIZE],b[MEM_SIZE],protected_pages[MEM_SIZE>>PM32_PAGE_SHIFT];
    static const unsigned ops[]={0xa4,0xa6,0xaa,0xac,0xae}, reps[]={0,0xf2,0xf3};
    unsigned cases=0;
    for(unsigned o=0;o<5;o++) for(unsigned n=1;n<=4;n*=2)
    for(unsigned a16=0;a16<2;a16++) for(unsigned r=0;r<3;r++)
    for(unsigned df=0;df<2;df++) for(unsigned variant=0;variant<12;variant++) {
        uint32_t g[8]={0},ref[8],clk=0;uint8_t irq=0;
        const uint32_t base=a16?0x4000u:0x130000u;
        for(unsigned j=0;j<8;j++) g[j]=rng();
        g[6]=base+16;g[7]=base+32;
        if(variant==1) g[7]=g[6]+1; /* forward/backward overlap */
        if(variant==2) g[7]=g[6]-1;
        if(variant==3) g[6]=a16?0xffffu:0x9ffffu;
        if(variant==4) g[7]=a16?0xffffu:MEM_SIZE-1u;
        if(variant==5) g[7]=base+0xffdu; /* crossing into protected page */
        if(variant==6) { g[7]=base+0x1000u; }
        if(variant==7) { g[6]=g[7]; } /* equal comparisons */
        if(variant==8) { g[7]=a16?1u:0x100001u; }
        if(variant==9) { irq=1; }
        if(variant==10) { clk=1000; }
        g[1]=variant==11?0:9;
        if(a16) { g[6]|=0x12340000u;g[7]|=0xabcd0000u;g[1]|=0x45670000u; }
        memcpy(ref,g,sizeof(g));
        memset(protected_pages,0,sizeof(protected_pages));
        protected_pages[(base+0x1000u)>>PM32_PAGE_SHIFT]=1;
        /* Use a repeating, nonuniform pattern, with equal operands in
         * variant 7. Reset all memory so side-exit writes are observable. */
        for(unsigned j=0;j<sizeof(a);j+=256u) {
            for(unsigned k=0;k<256u;k++) a[j+k]=(uint8_t)(k^(j>>8));
        }
        memcpy(b,a,sizeof(a));
        pm32_runtime_t rt={0};rt.x.mem=a;pm32_runtime_set_memory(&rt,0xa0000u,MEM_SIZE);
        rt.write_pages=protected_pages;rt.page_count=sizeof(protected_pages);
        rt.x.gpr=g;rt.x.intr=&irq;rt.x.clock=&clk;rt.x.wall_deadline=1000;
        rt.x.budget=variant==0?2:15;rt.x.eflags=0x203u|(df?0x400u:0u);
        rt.x.lazy_cf=1;rt.x.lazy_op=0;
        pm32_runtime_t rr=rt;rr.x.mem=b;rr.x.gpr=ref;
        uint32_t ctl=ops[o]|(n<<8)|(a16<<12)|(reps[r]<<16);
        unsigned expected=string_ref(&rr,ops[o],n,a16,reps[r]);
        CHECK(pm32_string_exec(&rt,ctl)==expected);
        CHECK(!memcmp(g,ref,sizeof(g))&&!memcmp(a,b,sizeof(a)));
        CHECK(rt.x.budget==rr.x.budget&&rt.x.eflags==rr.x.eflags&&rt.x.lazy_op==rr.x.lazy_op&&rt.x.lazy_cf==rr.x.lazy_cf);
        cases++;
    }
    /* RAM REP MOVSD/STOSB: 4 KiB chunks (the differential cases above
     * cover protected pages, overlap and bounds); large count, budget. */
    {
        uint32_t g[8]={0},clk=0;uint8_t irq=0;
        for(unsigned j=0;j<sizeof(a);j++) a[j]=(uint8_t)(j*13u+5u);
        memset(protected_pages,0,sizeof(protected_pages));
        pm32_runtime_t rt={0};rt.x.mem=a;pm32_runtime_set_memory(&rt,0xa0000u,MEM_SIZE);
        rt.write_pages=protected_pages;rt.page_count=sizeof(protected_pages);
        rt.x.gpr=g;rt.x.intr=&irq;rt.x.clock=&clk;rt.x.wall_deadline=1000;rt.x.eflags=0x202u;
        memcpy(b,a+0x120000u,12000);
        g[6]=0x120000u;g[7]=0x140003u;g[1]=3000;rt.x.budget=5000;
        CHECK(pm32_string_exec(&rt,0xa5u|(4u<<8)|(0xf3u<<16)|(PM32_DS<<24))==0);
        CHECK(g[1]==0&&g[6]==0x120000u+12000u&&g[7]==0x140003u+12000u&&rt.x.budget==2000);
        CHECK(!memcmp(a+0x140003u,b,12000));
        g[7]=0x150000u;g[1]=10000;g[0]=0x5a;rt.x.budget=5000;
        CHECK(pm32_string_exec(&rt,0xaau|(1u<<8)|(0xf3u<<16)|(PM32_DS<<24))==XLAT_EXIT_BUDGET);
        /* The helper refunds the block's debit: 5001 elements. */
        CHECK(g[1]==4999&&g[7]==0x150000u+5001u&&rt.x.budget==0&&a[0x150000u+5000u]==0x5a&&
              a[0x150000u+5001u]!=0x5a);
        cases+=2;
    }
    printf("PM32 string helper differential: %u cases OK\n",cases);
}
static void arithmetic_check(void)
{
    pm32_runtime_t rt={.resolve=resolve};
    uint32_t g[8]={0}; rt.x.gpr=g;
    unsigned cases=0, faults=0;
    /* Exhaust all byte operand pairs and both incoming carry bits;
     * sample word pairs with the same signed range reference. */
    for(unsigned w=8;w<=16;w*=2) for(unsigned j=0;j<65536;j++) {
        const uint32_t mask=(1u<<w)-1u,sign=1u<<(w-1u);
        const uint32_t a=w==8?j>>8:rng()&mask,b=w==8?j&255u:rng()&mask;
        const int32_t sa=w==8?(int8_t)a:(int16_t)a,sb=w==8?(int8_t)b:(int16_t)b;
        for(unsigned sub=0;sub<2;sub++) for(unsigned c=0;c<2;c++) {
            const uint32_t f=(rng()&0x8d4u)|0x602u|c;
            const int32_t x=sub?(int32_t)a-b-c:(int32_t)a+b+c;
            const int32_t sx=sub?sa-sb-(int32_t)c:sa+sb+(int32_t)c;
            const uint32_t r=(uint32_t)x&mask;
            const uint32_t af=sub?(a&15u)<(b&15u)+c:(a&15u)+(b&15u)+c>15u;
            const uint32_t cf=x<0||(uint32_t)x>mask,of=sx<-(int32_t)sign||sx>=(int32_t)sign;
            rt.x.eflags=f;rt.x.lazy_op=0;rt.x.lazy_cf=(uint8_t)c;
            CHECK(pm32_carry_value(&rt,a,b,w|(sub<<8))==r);
            CHECK(rt.x.eflags==((f&~0x8d5u)|szp_ref(r,w)|cf|(of<<11)|(af<<4)));
            CHECK(!rt.x.lazy_op&&rt.x.lazy_cf==cf); ++cases;
        }
    }
    /* Independent bit-by-bit shifts for every byte value, sampled words,
     * every masked count, and both initial carries. */
    for(unsigned w=8;w<=16;w*=2) for(unsigned j=0;j<(w==8?256u:2048u);j++) {
        const uint32_t mask=(1u<<w)-1u, sign=1u<<(w-1u), a=w==8?j:rng()&mask;
        for(unsigned n=0;n<32;n++) for(unsigned op=0;op<8;op++) for(unsigned carry=0;carry<2;carry++) {
            const uint32_t f=(rng()&0x8d4u)|0x602u|carry;
            uint32_t r=a,c=carry,o=(f>>11)&1u;
            rt.x.eflags=f;rt.x.lazy_op=0;rt.x.lazy_cf=(uint8_t)c;
            for(unsigned k=0;k<n;k++) {
                const uint32_t hi=(r&sign)!=0,lo=r&1u;
                switch(op) {
                case 0:r=((r<<1)|hi)&mask;c=hi;break;
                case 1:r=(r>>1)|(lo*sign);c=lo;break;
                case 2:r=((r<<1)|c)&mask;c=hi;break;
                case 3:r=(r>>1)|(c*sign);c=lo;break;
                case 4:case 6:r=(r<<1)&mask;c=hi;break;
                case 5:r>>=1;c=lo;break;
                case 7:r=(r>>1)|(r&sign);c=lo;break;
                default:abort();
                }
            }
            uint32_t expected=f;
            if(n) {
                if(op==0||op==2||op==4||op==6)o=(r>>(w-1u))^c;
                else if(op==1||op==3)o=((r>>(w-1u))^(r>>(w-2u)))&1u;
                else if(op==5)o=n==1&&(a&sign);
                else o=0;
                expected=(f&~(op>=4?0x8c5u:0x801u))|c|(o<<11)|(op>=4?szp_ref(r,w):0u);
            }
            CHECK(pm32_shift_value(&rt,a,0,n|(op<<8)|(w==8?0x2000u:0x1000u))==r);
            CHECK(rt.x.eflags==expected&&rt.x.lazy_cf==(expected&1u)); ++cases;
        }
    }
    /* Wide accumulator group. Compare against signed/unsigned arithmetic
     * with independent range checks; include alias operands, upper-half
     * preservation and all fault paths. */
    for(unsigned w=8;w<=32;w*=2) for(unsigned op=4;op<=7;op++) for(unsigned j=0;j<20000;j++) {
        const uint32_t mask=w==32?UINT32_MAX:(1u<<w)-1u;
        const uint32_t olda=rng(),oldd=rng();
        uint32_t operand=rng();
        g[0]=olda;g[2]=oldd;
        /* Mix arbitrary dividends with sign/zero extended dividends. */
        if(op>=6&&(j&3u)==1) {
            if(w==8)g[0]=(g[0]&0xffff0000u)|(g[0]&255u);
            else g[2]&=~mask;
        } else if(op>=6&&(j&3u)==2) {
            uint32_t high=(g[0]>>(w-1u))&1u?mask:0;
            if(w==8)g[0]=(g[0]&0xffff00ffu)|(high<<8);
            else g[2]=(g[2]&~mask)|high;
        }
        if(op>=6&&j%31u==0)operand=0;
        if(op==7&&j%31u==1) {
            operand=mask;
            if(w==8)g[0]=(g[0]&0xffff0000u)|0x8000u;
            else {g[0]&=~mask;g[2]=(g[2]&~mask)|(1u<<(w-1u));}
        }
        const uint32_t a0=g[0],d0=g[2],a=a0&mask,b=operand&mask;
        const uint32_t f=(rng()&0x8d5u)|0x602u;
        rt.x.eflags=f;rt.x.lazy_op=0;rt.x.lazy_cf=f&1u;
        uint32_t lo=0,hi=0,expected=f; bool ok=true;
        if(op==4||op==5) {
            const int64_t sa=w==8?(int8_t)a:w==16?(int16_t)a:(int32_t)a;
            const int64_t sb=w==8?(int8_t)b:w==16?(int16_t)b:(int32_t)b;
            const uint64_t p=op==4?(uint64_t)a*b:(uint64_t)(sa*sb);
            lo=(uint32_t)p&mask;hi=(uint32_t)(p>>w)&mask;
            const int64_t limit=INT64_C(1)<<(w-1u);
            bool ov=op==4?hi!=0:sa*sb< -limit||sa*sb>=limit;
            if(op==4&&w!=32)expected=(expected&~0xc4u)|szp_ref(lo,w);
            expected=(expected&~0x801u)|(ov?0x801u:0u);
#ifdef XRIP_CLEAR_ZF_ON_MUL
            if(w!=32)expected&=~0x40u;
#endif
        } else {
            uint64_t u=w==8?(uint16_t)a0:((uint64_t)(d0&mask)<<w)|a;
            if(op==6) {
                ok=b&&u/b<=mask;
                if(ok){lo=(uint32_t)(u/b);hi=(uint32_t)(u%b);}
            } else {
                const int64_t d=w==8?(int16_t)u:w==16?(int32_t)u:(int64_t)u;
                const int64_t s=w==8?(int8_t)b:w==16?(int16_t)b:(int32_t)b;
                const int64_t limit=INT64_C(1)<<(w-1u);
                ok=s&&!(d==INT64_MIN&&s==-1);
                if(ok){const int64_t q=d/s;ok=q>=-limit&&q<limit;if(ok){lo=(uint32_t)q&mask;hi=(uint32_t)(d%s)&mask;}}
            }
        }
        CHECK(pm32_muldiv_exec(&rt,operand,w|(op<<8))==ok);
        if(!ok){CHECK(g[0]==a0&&g[2]==d0&&rt.x.eflags==f);++faults;}
        else if(w==8)CHECK(g[0]==((a0&0xffff0000u)|(hi<<8)|lo)&&g[2]==d0);
        else CHECK(g[0]==((a0&~mask)|lo)&&g[2]==((d0&~mask)|hi));
        CHECK(rt.x.eflags==expected&&!rt.x.lazy_op&&rt.x.lazy_cf==(expected&1u));
        ++cases;
    }
    /* A divide fault must not even resolve a pending arithmetic result. */
    rt.x.lazy_op=32;rt.x.lazy_dst=1;rt.x.lazy_src=2;rt.x.lazy_result=3;rt.x.lazy_cf=0;
    g[0]=4;g[2]=0; CHECK(!pm32_muldiv_exec(&rt,0,32u|(6u<<8)));
    CHECK(rt.x.lazy_op==32&&rt.x.lazy_result==3&&g[0]==4&&g[2]==0);
    CHECK(pm32_muldiv_exec(&rt,2,32u|(6u<<8))&&rt.x.lazy_op==32&&g[0]==2&&g[2]==0);
    printf("PM32 arithmetic helper differential: %u cases (%u divide faults) OK\n",cases,faults);
}
/* Independent scalar stack reference: use byte-wise loads/stores and
 * execute the architectural push/pop sequence, including overlap. */
static uint32_t stack_ref_read(const uint8_t *p,unsigned n)
{
    uint32_t v=0;
    for(unsigned i=0;i<n;i++) v|=(uint32_t)p[i]<<(8*i);
    return v;
}
static void stack_ref_push(uint8_t *m,uint32_t *sp,unsigned n,uint32_t v)
{
    *sp-=n;
    for(unsigned i=0;i<n;i++) m[*sp+i]=(uint8_t)(v>>(8*i));
}
static uint32_t stack_ref_pop(const uint8_t *m,uint32_t *sp,unsigned n)
{
    uint32_t v=stack_ref_read(m+*sp,n); *sp+=n; return v;
}
static void stack_check(void)
{
    static uint8_t m[0x20000], ref[0x20000], p[0x20000>>PM32_PAGE_SHIFT];
    uint32_t g[8], r[8];
    pm32_runtime_t rt={.x={.mem=m,.mem_size=sizeof m,.gpr=g},
        PM32_MEM_INIT(sizeof m,PM32_EXT_BASE),.write_pages=p,.page_count=sizeof p,.resolve=resolve};
    unsigned cases=0;
    for(unsigned n=2;n<=4;n*=2) for(unsigned level=0;level<32;level++)
    for(unsigned mode=0;mode<4;mode++) for(unsigned trial=0;trial<32;trial++) {
        uint32_t mask=n==2?0xffffu:UINT32_MAX;
        /* Both independent source frames and frames overlapping pushes,
         * with unaligned SP/BP and 16-bit allocation wrap. */
        unsigned op=mode==0?0x60:mode==1?0x61:0xc8;
        uint32_t sp=0x9000+(rng()&255u), frame_size=rng()&0xffffu;
        for(unsigned i=0;i<8;i++) g[i]=rng();
        g[5]=(mode==3?sp:0x7000)+(rng()&15u);
        if(n==2) g[5]|=rng()&0xffff0000u;
        memcpy(r,g,sizeof g);
        for(unsigned i=0;i<512;i++) m[0x6f00+i]=(uint8_t)rng();
        for(unsigned i=0;i<768;i++) m[0x8f00+i]=(uint8_t)rng();
        memcpy(ref,m,sizeof m);
        rt.x.sp=sp;
        if(op==0x60) {
            uint32_t old=sp;
            for(unsigned i=0;i<8;i++) stack_ref_push(ref,&sp,n,i==4?old:r[i]);
        } else if(op==0x61) {
            for(int i=7;i>=0;i--) {
                uint32_t v=stack_ref_pop(ref,&sp,n);
                if(i!=4) r[i]=(r[i]&~mask)|(v&mask);
            }
        } else {
            stack_ref_push(ref,&sp,n,r[5]);
            uint32_t frame=sp;
            if(level) {
                for(unsigned i=1;i<level;i++) {
                    r[5]=(r[5]&~mask)|((r[5]-n)&mask);
                    stack_ref_push(ref,&sp,n,stack_ref_read(ref+(r[5]&mask),n));
                }
                stack_ref_push(ref,&sp,n,frame);
            }
            r[5]=(r[5]&~mask)|(frame&mask);
            sp=(sp&~mask)|((sp-frame_size)&mask);
        }
        CHECK(pm32_stack_exec(&rt,op|(n<<8)|(level<<16),frame_size));
        CHECK(rt.x.sp==sp&&!memcmp(g,r,sizeof g)&&!memcmp(m,ref,sizeof m));
        ++cases;
    }
    /* A rejected multi-access operation must leave even the first write
     * undone. Also exercise the second destination page and a bad frame. */
    for(unsigned n=2;n<=4;n*=2) for(unsigned op=0x60;op<=0x61;op++) {
        rt.x.sp=op==0x60?0x9004:sizeof(m)-n;
        for(unsigned i=0;i<8;i++) g[i]=rng();
        memcpy(r,g,sizeof g); memcpy(ref,m,sizeof m);
        p[8]=1;
        uint32_t sp=rt.x.sp;
        CHECK(!pm32_stack_exec(&rt,op|(n<<8),0));
        CHECK(rt.x.sp==sp&&!memcmp(g,r,sizeof g)&&!memcmp(m,ref,sizeof m));
        p[8]=0; ++cases;
    }
    rt.x.sp=0x9000;g[5]=0x20004;memcpy(r,g,sizeof g);memcpy(ref,m,sizeof m);
    CHECK(!pm32_stack_exec(&rt,0xc8|(4u<<8)|(2u<<16),0));
    CHECK(rt.x.sp==0x9000&&!memcmp(g,r,sizeof g)&&!memcmp(m,ref,sizeof m)); ++cases;
    /* POPF admission is per CPL/IOPL, not an unconditional ring-0 write.
     * On refusal preserve the unresolved flags as well as the image. */
    for(unsigned cpl=0;cpl<4;cpl++) for(unsigned iopl=0;iopl<4;iopl++)
    for(unsigned j=0;j<4096;j++) {
        uint32_t f=(rng()&0x4ed5u)|2u|(iopl<<12), v=rng();
        rt.x.cs=(uint16_t)(8u|cpl);rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        uint32_t mask=0x7fd5u;
        if(cpl) mask&=~0x3000u;
        if(cpl>iopl) mask&=~0x200u;
        uint32_t expected=(f&~mask)|(v&mask);
        bool ok=((f^expected)&0x300u)==0;
        CHECK(pm32_popf_value(&rt,v)==ok);
        CHECK(rt.x.eflags==(ok?expected:f)&&rt.x.lazy_cf==(rt.x.eflags&1u));
        ++cases;
    }
    for(unsigned j=0;j<4096;j++) {
        uint32_t f=rng(), v=rng();rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        CHECK(pm32_flags_value(&rt,0x9c,0)==(2u|(f&0x7fd5u)));
        CHECK(pm32_flags_value(&rt,0x9f,0)==(2u|(f&0xd5u)));
        CHECK(rt.x.eflags==f);
        pm32_flags_value(&rt,0x9e,v); f=(f&~0xd5u)|(v&0xd5u);
        CHECK(rt.x.eflags==f&&rt.x.lazy_cf==(f&1u));
        pm32_flags_value(&rt,0xf5,0); f^=1u; CHECK(rt.x.eflags==f&&rt.x.lazy_cf==(f&1u));
        pm32_flags_value(&rt,0xf8,0); f&=~1u; CHECK(rt.x.eflags==f&&!rt.x.lazy_cf);
        pm32_flags_value(&rt,0xf9,0); f|=1u; CHECK(rt.x.eflags==f&&rt.x.lazy_cf);
        cases+=6;
    }
    rt.x.eflags=0x202;rt.x.lazy_op=(1u<<5);rt.x.lazy_dst=1;rt.x.lazy_src=1;rt.x.lazy_result=2;rt.x.lazy_cf=0;
    CHECK(!pm32_popf_value(&rt,0x302));
    CHECK(rt.x.lazy_op==(1u<<5)&&rt.x.eflags==0x202);
    CHECK(pm32_flags_value(&rt,0x9f,0)==2u);
    CHECK(!rt.x.lazy_op); ++cases;
    printf("PM32 stack/flags helper differential: %u cases OK\n",cases);
}

static void segment_check(void)
{
    static uint8_t data[MEM_SIZE], page_map[MEM_SIZE>>PM32_PAGE_SHIFT];
    uint32_t g[8]={0}, clock=0;
    uint8_t irq=0;
    pm32_runtime_t t={.resolve=resolve,PM32_MEM_INIT(0xa0000u,MEM_SIZE),.write_pages=page_map,.page_count=sizeof(page_map)};
    t.x.mem=data; t.x.mem_size=0xa0000; t.x.gpr=g; t.x.intr=&irq; t.x.clock=&clock; t.x.wall_deadline=1000;
    unsigned cases=0;
    for(unsigned i=0;i<65536;i++) for(unsigned rpl=0;rpl<4;rpl++) {
        const uint32_t f=(rng()&0x8d5u)|0x202u, source=(rng()&0xfffcu)|rpl;
        t.x.eflags=f; t.x.lazy_cf=f&1u; t.x.lazy_op=0;
        const bool raise=(i%4)<rpl;
        CHECK(pm32_arpl_value(&t,i,source)==(raise?(i&~3u)|rpl:i));
        CHECK(t.x.eflags==((f&~0x40u)|(raise?0x40u:0u))&&t.x.lazy_cf==(f&1u)&&!t.x.lazy_op);
        ++cases;
    }
    for(unsigned seg=PM32_FS;seg<=PM32_GS;seg++) {
        for(unsigned width=16;width<=32;width*=2) for(unsigned address16=0;address16<2;address16++)
        for(unsigned j=0;j<2048;j++) {
            const uint32_t base=0x110000u+(rng()&0x1fffu),off=rng()&0x7fffu;
            const int32_t bit=(int32_t)(rng()&511u)-256;
            const unsigned bytes=width/8,op=1u+(rng()%3u);
            /* Signed floor division, independent of the helper's right shift. */
            int32_t words=bit/(int32_t)width;
            if(bit<0 && bit%(int32_t)width) --words;
            uint32_t addr=off+(uint32_t)(words*(int32_t)bytes);
            if(address16)addr&=0xffffu;
            addr+=base;
            if(addr<PM32_EXT_BASE||addr>MEM_SIZE-bytes) continue;
            const uint32_t mask=1u<<((uint32_t)bit&(width-1u));
            uint32_t before=rng()&(width==16?0xffffu:UINT32_MAX),expected=op==1?before|mask:op==2?before&~mask:before^mask;
            const uint32_t f=(rng()&0x8d5u)|0x202u;
            t.fs_gs_base[seg-PM32_FS]=base;
            t.x.eflags=f; t.x.lazy_cf=f&1u; t.x.lazy_op=0;
            for(unsigned k=0;k<bytes;k++) data[addr+k]=(uint8_t)(before>>(8*k));
            const uint32_t ctl=width|(op<<8)|0x400u|(address16?0x800u:0u)|(seg<<12);
            page_map[(addr+bytes-1)>>PM32_PAGE_SHIFT]=1;
            CHECK(!pm32_bit_mem(&t,off,(uint32_t)bit,ctl)&&t.x.eflags==f);
            for(unsigned k=0;k<bytes;k++)CHECK(data[addr+k]==(uint8_t)(before>>(8*k)));
            page_map[(addr+bytes-1)>>PM32_PAGE_SHIFT]=0;
            CHECK(pm32_bit_mem(&t,off,(uint32_t)bit,ctl));
            CHECK(t.x.eflags==((f&~1u)|((before&mask)!=0)));
            for(unsigned k=0;k<bytes;k++)CHECK(data[addr+k]==(uint8_t)(expected>>(8*k)));
            ++cases;
        }
        /* 16-bit SI wraps within its segment, not after adding FS/GS.
         * ES destination stays flat; a source override does not affect STOS. */
        t.fs_gs_base[seg-PM32_FS]=0x110000;
        data[0x11ffff]=0x61; data[0x110000]=0x62;
        g[6]=0xaaaaFFFF;g[7]=0x200;g[1]=2;t.x.eflags=0x202;t.x.lazy_cf=0;t.x.lazy_op=0;t.x.budget=7;
        CHECK(!pm32_string_exec(&t,0xa4u|0x1100u|(0xf3u<<16)|(seg<<24)));
        CHECK(g[6]==0xaaaa0001&&g[7]==0x202&&g[1]==0&&data[0x200]==0x61&&data[0x201]==0x62&&t.x.budget==5);
        g[0]=0x123456cdu;g[7]=0x201;t.x.budget=7;
        CHECK(!pm32_string_exec(&t,0xaau|0x100u|(seg<<24))&&data[0x201]==0xcd&&g[7]==0x202&&t.x.budget==7);
        /* Refuse the first non-direct source without committing the element. */
        t.fs_gs_base[seg-PM32_FS]=0xa0000;g[6]=0;g[7]=0x201;g[1]=1;t.x.budget=7;
        CHECK(pm32_string_exec(&t,0xa4u|0x100u|(0xf3u<<16)|(seg<<24))==XLAT_EXIT_SIDE);
        CHECK(g[6]==0&&g[7]==0x201&&g[1]==1&&data[0x201]==0xcd&&t.x.budget==8);
        cases+=3;
    }
    printf("PM32 segment/ARPL helper checks: %u cases OK\n",cases);
}

static void bit_check(void)
{
    pm32_runtime_t rt={.resolve=resolve};
    unsigned cases=0;
    for(unsigned w=16;w<=32;w*=2) for(unsigned op=0;op<4;op++)
    for(unsigned j=0;j<4096;j++) {
        const uint32_t mask=w==16?0xffffu:UINT32_MAX;
        uint32_t value=rng()&mask,bit=rng(),f=(rng()&0x8d5u)|0x202u;
        const unsigned k=bit%w;
        unsigned b=(value>>k)&1u;
        uint32_t expected=value;
        if(op==1&&!b) expected+=1u<<k;
        if(op==2&&b) expected-=1u<<k;
        if(op==3) expected=b?value-(1u<<k):value+(1u<<k);
        rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        CHECK(pm32_bit_value(&rt,value,bit,w|(op<<8))==expected);
        CHECK(rt.x.eflags==((f&~1u)|b)&&rt.x.lazy_cf==b&&!rt.x.lazy_op);
        cases++;
    }
    for(unsigned w=16;w<=32;w*=2) for(unsigned rev=0;rev<2;rev++)
    for(unsigned j=0;j<4096;j++) {
        uint32_t value=j%17? (rng()&(w==16?0xffffu:UINT32_MAX)):0;
        uint32_t old=rng(),f=(rng()&0x8d5u)|0x202u,expected=old;
        if(value) for(unsigned k=0;k<w;k++) {
            const unsigned b=rev?w-1-k:k;
            if(value&(1u<<b)) { expected=b; break; }
        }
        rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        CHECK(pm32_scan_value(&rt,old,value,rev)==expected);
        CHECK(rt.x.eflags==((f&~0x40u)|(value?0u:0x40u))&&rt.x.lazy_cf==(f&1u));
        cases++;
    }
    /* Use a small direct window, exercise negative register bit indexes,
     * immediate masking, 16-bit address wrap and protected cross-page stores. */
    static uint8_t mem[0x10000],pages[16];
    rt.x.mem=mem;pm32_runtime_set_memory(&rt,sizeof(mem),PM32_EXT_BASE);
    rt.write_pages=pages;rt.page_count=sizeof(pages);
    for(unsigned w=16;w<=32;w*=2) for(unsigned op=0;op<4;op++)
    for(unsigned reg=0;reg<2;reg++) for(int off=-128;off<=127;off++) {
        unsigned bytes=w/8u;
        uint32_t idx=(uint32_t)off,ctl=w|(op<<8)|(reg?0x400u:0)|0x800u;
        int word=off/(int)w;
        if(off<0 && off%(int)w) --word;
        unsigned base=(uint16_t)(reg?word*(int)bytes:0);
        if(base>sizeof(mem)-bytes) continue;
        const uint32_t old=rng()&(w==16?0xffffu:UINT32_MAX);
        for(unsigned i=0;i<bytes;i++)mem[base+i]=(uint8_t)(old>>(8*i));
        uint32_t bit=1u<<(idx&(w-1u)),f=(rng()&0x8d5u)|0x202u;
        uint32_t expect=op==1?old|bit:op==2?old&~bit:op==3?old^bit:old;
        rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        CHECK(pm32_bit_mem(&rt,0,idx,ctl));
        uint32_t got=0;for(unsigned i=0;i<bytes;i++)got|=(uint32_t)mem[base+i]<<(8*i);
        CHECK(got==expect&&rt.x.eflags==((f&~1u)|((old&bit)!=0)));
        cases++;
    }
    pages[1]=1;mem[0xfff]=0xaa;mem[0x1000]=0x55;
    rt.x.eflags=0x203;rt.x.lazy_cf=1;rt.x.lazy_op=0;
    CHECK(!pm32_bit_mem(&rt,0xfff,0,16|(1u<<8)));
    CHECK(mem[0xfff]==0xaa&&mem[0x1000]==0x55&&rt.x.eflags==0x203&&rt.x.lazy_cf==1);
    CHECK(pm32_bit_mem(&rt,0xfff,0,16)&&rt.x.eflags==0x202);
    CHECK(!pm32_bit_mem(&rt,0xffff,0,16)&&!pm32_bit_mem(&rt,0,UINT32_MAX,32|0x400u));
    cases+=4;
    /* XRIP's DAA/DAS/AAA/AAS policy, all AL/AF/CF combinations. */
    const unsigned adjust[]={0x27,0x2f,0x37,0x3f};
    for(unsigned k=0;k<4;k++)for(unsigned al=0;al<256;al++)for(unsigned af=0;af<2;af++)for(unsigned cf=0;cf<2;cf++) {
        uint16_t ax=(uint16_t)((rng()&0xff00u)|al),r=ax;
        uint32_t f=(rng()&0x8c4u)|0x202u|(af<<4)|cf,expect=f;
        unsigned a=af,c=cf;uint8_t b=(uint8_t)al;
        switch(adjust[k]) {
        case 0x27: a=((b&15u)>9u)||a;if(a)b+=6;c=al>0x99||c;if(c)b+=0x60;break;
        case 0x2f: c=0;if((b&15u)>9u||a){c=cf||b<6;b-=6;a=1;}else a=0;if(al>0x99||cf){b-=0x60;c=1;}break;
        case 0x37: if((b&15u)>9u||a){r+=0x106;a=c=1;}else a=c=0;r&=0xff0f;break;
        case 0x3f: if((b&15u)>9u||a){r-=6;r=(uint16_t)(r-0x100);a=c=1;}else a=c=0;r&=0xff0f;break;
        }
        if(k<2){r=(uint16_t)((ax&0xff00u)|b);expect=(expect&~0xc4u)|szp_ref(b,8);}
        expect=(expect&~17u)|(a<<4)|c;
        rt.x.eflags=f;rt.x.lazy_cf=cf;rt.x.lazy_op=0;
        CHECK(pm32_adjust_value(&rt,ax,adjust[k],0)==r&&rt.x.eflags==expect&&rt.x.lazy_cf==c);
        cases++;
    }
    for(unsigned base=0;base<256;base++)for(unsigned al=0;al<256;al++) {
        uint32_t ax=(rng()&0xff00u)|al,f=(rng()&0x8d5u)|0x202u;
        for(unsigned op=0xd4;op<=0xd5;op++) {
            uint32_t result=op==0xd4?(base?((al/base)<<8)|(al%base):ax):((ax>>8)*base+al)&255u;
            uint32_t flags=op==0xd4&&!base?f:(f&~0xc4u)|szp_ref(result&255u,8);
            rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
            CHECK(pm32_adjust_value(&rt,ax,op,base)==result&&rt.x.eflags==flags&&rt.x.lazy_cf==(flags&1u));cases++;
        }
    }
    printf("PM32 bit/adjust helper differential: %u cases OK\n",cases);
}

static void helper_check(void)
{
    pm32_runtime_t rt={.resolve=resolve};
    unsigned cases=0;
    for(unsigned j=0;j<4096;j++) for(unsigned n=0;n<32;n++) for(unsigned op=0;op<10;op++) {
        if(op==6) continue;
        uint32_t a=rng(),b=rng(),f=(rng()&0x8d5u)|0x202u, r=a,c=f&1u,o=(f>>11)&1u;
        rt.x.eflags=f; rt.x.lazy_cf=(uint8_t)c; rt.x.lazy_op=0;
        uint32_t v=pm32_shift_value(&rt,a,b,n|(op<<8));
        if(n) {
            bool sz=op>=4;
            for(unsigned k=0;k<n;k++) {
                unsigned hi=r>>31,lo=r&1u,in;
                switch(op) {
                case 0: r=(r<<1)|hi; c=hi; break;
                case 1: r=(r>>1)|(lo<<31); c=lo; break;
                case 2: r=(r<<1)|c; c=hi; break;
                case 3: r=(r>>1)|(c<<31); c=lo; break;
                case 4: r<<=1; c=hi; break;
                case 5: r>>=1; c=lo; break;
                case 7: r=(r>>1)|(r&0x80000000u); c=lo; break;
                case 8: in=b>>31; b<<=1; r=(r<<1)|in; c=hi; break;
                case 9: in=b&1u; b>>=1; r=(r>>1)|(in<<31); c=lo; break;
                default: abort();
                }
            }
            if(op==0||op==2||op==4)o=(r>>31)^c;
            else if(op==1||op==3)o=((r>>31)^(r>>30))&1u;
            else if(op==5)o=n==1?(a>>31):0;
            else if(op==7)o=0;
            else o=(r^a)>>31;
            f=(f&~(sz?0x8c5u:0x801u))|c|(o<<11)|(sz?szp_ref(r,32):0);
        }
        CHECK(v==r&&rt.x.eflags==f&&rt.x.lazy_cf==(f&1u)); cases++;
    }
    /* Every 16-bit double shift count, including XRIP's repeated-source
     * behavior for 17..31. Compare against bit-by-bit shift of its window. */
    for(unsigned j=0;j<1024;j++) for(unsigned n=0;n<32;n++) for(unsigned op=8;op<=9;op++) {
        uint32_t a=rng()&0xffffu,b=rng()&0xffffu,f=(rng()&0x8d5u)|0x202u;
        rt.x.eflags=f; rt.x.lazy_cf=f&1u; rt.x.lazy_op=0;
        uint32_t v=pm32_shift_value(&rt,a,b,n|(op<<8)|0x1000u),r=a;
        if(n) {
            uint64_t win=op==8?((uint64_t)a<<32)|((uint64_t)b<<16)|b:((uint64_t)b<<32)|((uint64_t)b<<16)|a;
            uint32_t c=0;
            for(unsigned k=0;k<n;k++) {
                c=op==8?(uint32_t)(win>>47)&1u:(uint32_t)win&1u;
                if(op==8)win<<=1;else win>>=1;
            }
            r=(uint32_t)(op==8?win>>32:win)&0xffffu;
            f=(f&~0x8c5u)|c|((((r^a)>>15)&1u)<<11)|szp_ref(r,16);
        }
        CHECK(v==r&&rt.x.eflags==f&&rt.x.lazy_cf==(f&1u)); cases++;
    }
    for(unsigned j=0;j<100000;j++) {
        uint32_t a=rng(),b=rng(),w=j&1u?32u:16u,f=(rng()&0x8d5u)|0x202u;
        int64_t p=w==32?(int64_t)(int32_t)a*(int32_t)b:(int64_t)(int16_t)a*(int16_t)b;
        int64_t min=w==32?INT32_MIN:INT16_MIN,max=w==32?INT32_MAX:INT16_MAX;
        bool ov=p<min||p>max;
        rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;
        CHECK(pm32_imul_value(&rt,a,b,w)==(uint32_t)p);
        CHECK(rt.x.eflags==((f&~0x801u)|(ov?0x801u:0))&&rt.x.lazy_cf==(uint8_t)ov);cases++;
    }
    printf("PM32 shift/IMUL helper differential: %u cases OK\n",cases);
}
static void compiler_check(void)
{
    pm32_trampoline_t t;
    CHECK(pm32_emit_trampoline(code,CAP,&t)&&t.entry==0&&t.leave<t.dispatch&&t.dispatch<t.size);
    CHECK(!pm32_emit_trampoline(code,4,&t)&&!t.size);
    static const uint8_t program[]={0xb9,5,0,0,0,0x31,0xc0,0x01,0xc8,0x49,0x75,0xfb,
        0x89,0x44,0xb3,0x10,0x8a,0x54,0xb3,0x10,0xb4,0x7f,0x0f,0xb6,0xfc,0xc3};
    CHECK(pm32_discover(program,sizeof(program),BASE,BASE,&graph));
    CHECK(pm32_emit_region(code,CAP,&graph,&scratch,&region));
    /* Root, loop head (two predecessors), and the block after JNZ: its
     * only predecessor is the branch, so it has a light head and its
     * exported entry is a cold stub with the full checks. */
    CHECK(region.count==3&&region.entries[0].eip==BASE&&region.entries[0].offset==0);
    CHECK(!pm32_emit_region(code,4,&graph,&scratch,&region)&&!region.count&&!region.size);
#if !defined(PM32_LIGHT_HEADS) || PM32_LIGHT_HEADS
    /* The local CALL reaches a separate register-only copy. External
     * entry still has a checked RET before the caller's continuation. */
    static const uint8_t short_call[]={0xe8,3,0,0,0,0x40,0xff,0xe1,0x83,0xc0,2,0xc3};
    CHECK(pm32_discover_fill(short_call,sizeof short_call,BASE,BASE,&graph,NULL,NULL,NULL,NULL));
    CHECK(pm32_emit_region(code,CAP,&graph,&scratch,&region));
    CHECK(region.count==3&&graph.nodes[0].taken<graph.count&&graph.nodes[0].fall<graph.count);
    CHECK(region.entries[1].eip==BASE+8&&region.entries[1].offset>scratch.label[graph.nodes[0].taken]);
    CHECK(region.entries[1].offset<region.entries[2].offset);
    CHECK(region.entries[2].eip==BASE+5&&region.entries[2].offset==scratch.label[graph.nodes[0].fall]);
#endif
    /* NOPs generate no body code but break stack groups. Both versions
     * have the same four stack operations and the same number of blocks. */
    static const uint8_t grouped[]={0x50,0x51,0x52,0x53,0xf1};
    static const uint8_t scalar[]={0x50,0x90,0x51,0x90,0x52,0x90,0x53,0xf1};
    CHECK(pm32_discover(grouped,sizeof(grouped),BASE,BASE,&graph));
    CHECK(pm32_emit_region(code,CAP,&graph,&scratch,&region));
    const uint32_t grouped_size=region.size;
    CHECK(pm32_discover(scalar,sizeof(scalar),BASE,BASE,&graph));
    CHECK(pm32_emit_region(code,CAP,&graph,&scratch,&region));
    CHECK(grouped_size<region.size);
    printf("PM32 four PUSHes: grouped %u / scalar %u bytes\n",grouped_size,region.size);
    unsigned built=0;
    for(unsigned j=0;j<200000;j++) {
        uint8_t bytes[64]; for(unsigned i=0;i<sizeof(bytes);i++)bytes[i]=(uint8_t)rng();
        if(!pm32_discover(bytes,sizeof(bytes),BASE,BASE,&graph))continue;
        memset(code+CAP,0x5a,4);
        if(!pm32_emit_region(code,CAP,&graph,&scratch,&region)) { CHECK(!region.count&&!region.size); continue; }
        CHECK(region.count&&region.size<=CAP&&!(region.size&1u));
        for(unsigned i=0;i<region.count;i++) {
            CHECK(region.entries[i].offset<region.size&&!(region.entries[i].offset&1u));
            CHECK(region.entries[i].eip>=BASE&&region.entries[i].eip<BASE+sizeof(bytes));
        }
        CHECK(!memcmp(code+CAP,"ZZZZ",4));
        if(j%17==0) {
            uint32_t n=region.size;
            CHECK(!pm32_emit_region(code,n-1,&graph,&scratch,&region)&&!region.count&&!region.size);
        }
        built++;
    }
    printf("PM32 generator fuzz: %u emitted graphs / 200000 inputs OK\n",built);
}
#if RUN_NATIVE
static _Alignas(4) uint8_t mem[MEM_SIZE], pages[MEM_SIZE>>PM32_PAGE_SHIFT];
static uint32_t regs[8];
static pm32_link_t links[PM32_LINK_SLOTS];
static pm32_runtime_t rt;
static uint8_t intr;
static uint32_t clock_value;
static uint8_t *arena;
static pm32_trampoline_t tramp;
static unsigned next;
static void wr32(uint32_t a,uint32_t v) { for(unsigned i=0;i<4;i++)mem[a+i]=(uint8_t)(v>>(8*i)); }
static uint32_t rd32(uint32_t a) { return (uint32_t)mem[a]|(uint32_t)mem[a+1]<<8|(uint32_t)mem[a+2]<<16|(uint32_t)mem[a+3]<<24; }
static void reset(void)
{
    memset(&rt,0,sizeof(rt)); memset(regs,0,sizeof(regs)); memset(pages,0,sizeof(pages));memset(links,0,sizeof(links));
    rt.x.mem=mem;pm32_runtime_set_memory(&rt,0xa0000u,MEM_SIZE);rt.write_pages=pages;rt.page_count=sizeof(pages);
    rt.links=links;rt.x.gpr=regs;rt.x.intr=&intr;rt.x.clock=&clock_value;rt.x.wall_deadline=1000;rt.x.budget=100;
    rt.x.eflags=0x202;rt.x.lazy_cf=0;rt.condition=cond;rt.resolve=resolve;intr=0;clock_value=0;
    rt.dispatch=(uint32_t)(uintptr_t)(arena+tramp.dispatch)|1u;rt.leave=(uint32_t)(uintptr_t)(arena+tramp.leave)|1u;
    next=(tramp.size+3)&~3u;
    CHECK(pm32_runtime_ready(&rt));
}
static uint32_t compile(const uint8_t *p,unsigned n,uint32_t ip)
{
    CHECK(ip<MEM_SIZE&&n<=MEM_SIZE-ip); memcpy(mem+ip,p,n);
    for(unsigned i=ip>>PM32_PAGE_SHIFT;i<=(ip+n-1)>>PM32_PAGE_SHIFT;i++)pages[i]=1;
    CHECK(pm32_discover_fill(mem+ip,n,ip,ip,&graph,NULL,NULL,NULL,NULL));
    /* The cache emits into MAX_CODE (24 KiB); cold stubs need a 16-bit
     * buffer. Keep regions out of line, as on the device. */
    const uint32_t cap=CAP*4u-next<CAP?CAP*4u-next:CAP;
    CHECK(next<CAP*4u&&pm32_emit_region_mode(arena+next,cap,&graph,&scratch,&region,pm32_nonflat(&rt)));
    uint32_t root=(uint32_t)(uintptr_t)(arena+next+region.entries[0].offset)|1u;
    for(unsigned i=0;i<region.count;i++) {
        pm32_native_entry_t ent=region.entries[i];
        links[pm32_link_slot(ent.eip)]=(pm32_link_t){ent.eip,(uint32_t)(uintptr_t)(arena+next+ent.offset)|1u};
    }
    next=(next+region.size+3)&~3u;
    __builtin___clear_cache((char *)arena,(char *)arena+next);
    return root;
}
static void run(uint32_t ip,uint32_t native)
{
    rt.x.ip=ip;
    ((void (*)(pm32_runtime_t *,uint32_t))((uintptr_t)(arena+tramp.entry)|1u))(&rt,native);
}
/* Test the emitted callback ABI separately from the FPU arithmetic. */
static unsigned fpu_calls;
static bool fpu_allow;
static uint32_t fpu_ctl[8],fpu_addr[8];
static uint32_t fpu_probe(xlat_rt_t *x,uint32_t ctl,uint32_t addr)
{
    CHECK(fpu_calls<8);
    fpu_ctl[fpu_calls]=ctl;fpu_addr[fpu_calls++]=addr;
    if(!fpu_allow) return 0;
    if(ctl==(7u|(4u<<3))) x->gpr[0]=(x->gpr[0]&0xffff0000u)|0x1234u;
    return 1;
}
static unsigned system_calls;
static uint32_t system_last_ctl,system_last_value;
static bool system_allow;
static uint32_t system_probe(void *runtime,uint32_t ctl,uint32_t value)
{
    pm32_runtime_t *p=runtime;
    ++system_calls;system_last_ctl=ctl;system_last_value=value;
    if(!system_allow) return 0;
    const unsigned op=ctl&255u;
    if(op<=PM32_GS) {
        p->segment_selectors[op]=(uint16_t)value;
        if(op==PM32_FS||op==PM32_GS) p->fs_gs_base[op-PM32_FS]=0x100000u;
        return (ctl&PM32_SYS_SHADOW)?2u:1u;
    }
    if(op==PM32_SYS_LAR||op==PM32_SYS_LSL) {
        uint32_t f=resolve(&p->x);
        p->x.eflags=(f&~0x40u)|(value?0x40u:0u);
        p->x.lazy_cf=f&1u;p->x.lazy_op=0;
        p->io_value=0x00cf9300u;
    } else if(op==PM32_SYS_STR) p->io_value=0x0038u;
    else if(op==PM32_SYS_CR_READ) p->io_value=0x12345678u;
    else if(op==PM32_SYS_CR_WRITE&&((ctl>>PM32_SYS_REG_SHIFT)&7u)==0) {
        p->io_value=value; return 3;
    } else if(op>=PM32_SYS_INT&&op<=PM32_SYS_HLT) {
        if(op==PM32_SYS_INTO&&!(resolve(&p->x)&0x800u)) return 1;
        return 0;
    } else if(op==PM32_SYS_FAR_JMP) {
        p->x.cs=p->segment_selectors[PM32_CS]=(uint16_t)(ctl>>16);
        p->x.ip=value;
    }
    return 1;
}
/* CMOS index/data and PIC mask ports for the RTC programming sequence. */
static uint8_t cmos_index, cmos[16], pic_mask[2];
static unsigned cmos_stop;
static uint32_t cmos_probe(void *runtime,uint32_t ctl,uint32_t value)
{
    pm32_runtime_t *rt=runtime;
    const unsigned port=ctl&0xffffu;
    if(ctl&PM32_IO_OUT) {
        if(port==0x70) cmos_index=(uint8_t)(value&15u);
        else if(port==0x71) cmos[cmos_index]=(uint8_t)value;
        else if(port==0x21||port==0xa1) pic_mask[port==0xa1]=(uint8_t)value;
    } else {
        rt->io_value=port==0x71?cmos[cmos_index]:port==0x21||port==0xa1?pic_mask[port==0xa1]:0xffu;
    }
    return cmos_stop?2u:1u;
}
static void native_check(void)
{
    arena=mmap(NULL,CAP*4u,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); CHECK(arena!=MAP_FAILED);
    CHECK(pm32_emit_trampoline(arena,CAP,&tramp));
    {
        /* DS load, ES store, SS default, LEA, grouped PUSH/POP and REP MOVSB. */
        const uint8_t seq[]={0x8b,0x03,0x26,0x89,0x07,0x8b,0x55,4,0x8d,0x6d,4,
            0x50,0x52,0x59,0x58,0xf3,0xa4,0xf1};
        reset();
        rt.x.seg_base[PM32_DS]=0x110000u;
        rt.x.seg_base[PM32_ES]=0x120000u;
        rt.x.seg_base[PM32_SS]=0x130000u;
        regs[3]=0x100;regs[7]=0x200;regs[5]=0x300;regs[4]=0x800;
        regs[6]=0x400;regs[1]=3;
        wr32(0x110100,0x11223344);wr32(0x130304,3);
        mem[0x110400]=0xa1;mem[0x110401]=0xb2;mem[0x110402]=0xc3;
        uint32_t entry=compile(seq,sizeof(seq),BASE);run(BASE,entry);
        CHECK(regs[0]==0x11223344&&regs[1]==0&&regs[2]==3&&regs[5]==0x304);
        CHECK(regs[4]==0x800&&regs[6]==0x403&&regs[7]==0x203);
        CHECK(rd32(0x1307fc)==0x11223344&&rd32(0x1307f8)==3);
        CHECK(mem[0x120200]==0xa1&&mem[0x120201]==0xb2&&mem[0x120202]==0xc3);
        CHECK(rt.x.ip==BASE+sizeof(seq)-1);
    }
    {
        /* POP [ESP] uses the post-pop offset, with SS applied exactly once. */
        const uint8_t seq[]={0x8f,0x04,0x24,0xf1};
        reset();rt.x.seg_base[PM32_SS]=0x130000;regs[4]=0x800;
        wr32(0x130800,0x12345678);wr32(0x130804,0);
        uint32_t entry=compile(seq,sizeof(seq),BASE);run(BASE,entry);
        CHECK(regs[4]==0x804&&rd32(0x130804)==0x12345678);
    }
    {
        /* Code and data in conventional memory: the cold low path of
         * every guard (shared BL sequence), a protected data page, and a
         * loop with a conditional exit, as in DOS-extender programs. */
        const uint32_t low=0x8000u;
        const uint8_t seq[]={0xc7,0x43,0x10,1,0,0,0, 0x8b,0x43,0x10, 0x03,0x43,0x14,
            0xa3,0x00,0x60,0,0, 0x83,0x7b,0x10,1, 0x75,0x01, 0x41, 0xf1};
        reset();regs[3]=0x5000;wr32(0x5014,7);
        uint32_t e=compile(seq,sizeof(seq),low);run(low,e);
        CHECK(rd32(0x5010)==1&&regs[0]==8&&rd32(0x6000)==8&&regs[1]==1);
        CHECK(rt.x.ip==low+sizeof(seq)-1);
        reset();regs[3]=0x5000;pages[5]=1;wr32(0x5010,0);
        e=compile(seq,sizeof(seq),low);run(low,e);
        CHECK(rd32(0x5010)==0&&rt.x.ip==low&&rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.budget==100);
        const uint8_t wait[]={0x83,0x7b,0x20,3, 0x73,0x05, 0xff,0x43,0x20, 0xeb,0xf5, 0xf1};
        reset();regs[3]=0x5000;rt.x.budget=1000;wr32(0x5020,0);
        e=compile(wait,sizeof(wait),low);run(low,e);
        CHECK(rd32(0x5020)==3&&rt.x.ip==low+sizeof(wait)-1);
        /* A pending IRQ leaves the loop at a block entry. */
        reset();regs[3]=0x5000;rt.x.budget=1000;intr=1;wr32(0x5020,0);
        e=compile(wait,sizeof(wait),low);run(low,e);
        CHECK(rd32(0x5020)==0&&rt.x.ip==low&&rt.x.exit_kind==XLAT_EXIT_BUDGET&&rt.x.budget==1000);
        /* INC/JMP (low+6) has one predecessor: a light head, entered from
         * outside through its stub, which checks like a full head. */
        const pm32_link_t in=links[pm32_link_slot(low+6u)];
        CHECK(in.eip==low+6u&&in.code);
        reset();regs[3]=0x5000;rt.x.budget=1000;intr=1;wr32(0x5020,0);
        (void)compile(wait,sizeof(wait),low);run(low+6u,links[pm32_link_slot(low+6u)].code);
        CHECK(rd32(0x5020)==0&&rt.x.ip==low+6u&&rt.x.exit_kind==XLAT_EXIT_BUDGET&&rt.x.budget==1000);
        reset();regs[3]=0x5000;rt.x.budget=0;wr32(0x5020,0);
        (void)compile(wait,sizeof(wait),low);run(low+6u,links[pm32_link_slot(low+6u)].code);
        CHECK(rd32(0x5020)==0&&rt.x.ip==low+6u&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
        reset();regs[3]=0x5000;rt.x.budget=1000;wr32(0x5020,0);
        (void)compile(wait,sizeof(wait),low);run(low+6u,links[pm32_link_slot(low+6u)].code);
        CHECK(rd32(0x5020)==3&&rt.x.ip==low+sizeof(wait)-1);
    }
    for(cmos_stop=0;cmos_stop<2;cmos_stop++) {
        /* MODEBENCH rtc_start (without PUSHFD/CLI/POPFD), AL = rate 3:
         * AH/AL partial registers around port I/O. With cmos_stop every
         * completed I/O leaves the block; continue at the next IP. */
        static const uint8_t rtc[]={0x88,0xc4,0xb0,0x0a,0xe6,0x70,0xe4,0x71,0x24,0xf0,0x08,0xc4,
            0xb0,0x0a,0xe6,0x70,0x88,0xe0,0xe6,0x71,0xb0,0x0b,0xe6,0x70,0xe4,0x71,0x0c,0x40,
            0x88,0xc4,0xb0,0x0b,0xe6,0x70,0x88,0xe0,0xe6,0x71,0xb0,0x0c,0xe6,0x70,0xe4,0x71,
            0xe4,0xa1,0x24,0xfe,0xe6,0xa1,0xe4,0x21,0x24,0xfb,0xe6,0x21,0xf1};
        const uint32_t low=0x9000u;
        reset();rt.io=cmos_probe;rt.x.budget=1000;regs[0]=0x12345603u;
        memset(cmos,0,sizeof(cmos));cmos[10]=0x26;cmos[11]=0x02;pic_mask[0]=0xb8;pic_mask[1]=0x8f;
        uint32_t ip=low;
        for(unsigned guard_n=0;guard_n<64&&ip!=low+sizeof(rtc)-1;guard_n++) {
            const unsigned off=ip-low;
            uint32_t e=compile(rtc+off,sizeof(rtc)-off,ip);run(ip,e);
            CHECK(rt.x.ip>ip||rt.x.exit_kind!=XLAT_EXIT_SIDE);
            ip=rt.x.ip;
        }
        CHECK(ip==low+sizeof(rtc)-1);
        CHECK(cmos[10]==0x23&&cmos[11]==0x42&&pic_mask[1]==0x8e&&pic_mask[0]==0xb8);
        CHECK((regs[0]&0xffff0000u)==0x12340000u);
    }
    cmos_stop=0;
    static const uint8_t loop[]={0xb9,5,0,0,0,0x31,0xc0,0x01,0xc8,0x49,0x75,0xfb,
        0x89,0x44,0xb3,0x10,0x8a,0x54,0xb3,0x10,0xb4,0x7f,0x0f,0xb6,0xfc,0xc3};
    reset(); uint32_t entry=compile(loop,sizeof(loop),BASE);regs[3]=0x120000;regs[6]=3;regs[4]=0x140000;wr32(regs[4],0xabcdef01);
    run(BASE,entry);
    CHECK(regs[0]==0x7f0fu&&regs[1]==0&&(regs[2]&255u)==15&&regs[7]==127&&regs[4]==0x140004);
    CHECK(rd32(0x12001c)==15&&rt.x.ip==0xabcdef01&&rt.x.budget==78&&rt.x.exit_kind==XLAT_EXIT_BRANCH);
    CHECK((resolve(&rt.x)&0x8d5u)==0x44u);
    {
        const uint8_t ints[]={0x40,0xcd,0x21,0x41};
        reset();entry=compile(ints,sizeof(ints),BASE);rt.system=system_probe;
        system_calls=0;system_allow=true;regs[4]=0x140000;run(BASE,entry);
        CHECK(system_calls==1&&system_last_ctl==PM32_SYS_INT&&system_last_value==0x21);
        CHECK(regs[0]==1&&!regs[1]&&regs[4]==0x140000&&rt.x.budget==98&&rt.x.ip==BASE+1);
        CHECK(rt.x.exit_kind==PM32_EXIT_TRANSFER&&rt.io_value==0x21);
        CHECK(rt.transfer_ctl==(PM32_SYS_INT|(2u<<PM32_TRANSFER_LEN_SHIFT)));
        const uint8_t iretd[]={0x66,0xcf};
        reset();entry=compile(iretd,sizeof(iretd),BASE);rt.system=system_probe;run(BASE,entry);
        CHECK(rt.x.exit_kind==PM32_EXIT_TRANSFER&&rt.x.budget==99&&rt.x.ip==BASE);
        CHECK(rt.transfer_ctl==(PM32_SYS_IRET|PM32_SYS_OP16|(2u<<PM32_TRANSFER_LEN_SHIFT)));
        const uint8_t into[]={0xce};
        reset();entry=compile(into,sizeof(into),BASE);rt.system=system_probe;run(BASE,entry);
        CHECK(rt.x.exit_kind==XLAT_EXIT_BRANCH&&rt.x.ip==BASE+1&&rt.x.budget==99);
        const uint8_t halt[]={0xf4,0x40};
        reset();entry=compile(halt,sizeof(halt),BASE);rt.system=system_probe;run(BASE,entry);
        CHECK(rt.x.exit_kind==PM32_EXIT_TRANSFER&&rt.x.ip==BASE&&rt.x.budget==99&&!regs[0]);
        const uint8_t farcall[]={0x9a,0x78,0x56,0x34,0x12,0x08,0};
        reset();entry=compile(farcall,sizeof(farcall),BASE);rt.system=system_probe;system_allow=false;run(BASE,entry);
        CHECK(rt.x.exit_kind==PM32_EXIT_TRANSFER&&rt.x.budget==99&&rt.x.ip==BASE);
        CHECK(rt.io_value==0x12345678&&rt.transfer_ctl==(PM32_SYS_FAR_CALL|(7u<<PM32_TRANSFER_LEN_SHIFT)|(8u<<16)));
        system_allow=true;
    }
    {
        /* MOV EDX,CR3; MOV CR0,EDX; INC EAX (must not run). */
        const uint8_t seq[]={0x0f,0x20,0xda,0x0f,0x22,0xc2,0x40,0xf1};
        reset();entry=compile(seq,sizeof(seq),BASE);rt.system=system_probe;
        system_calls=0;system_allow=true;run(BASE,entry);
        CHECK(system_calls==2&&system_last_ctl==PM32_SYS_CR_WRITE&&system_last_value==0x12345678u);
        CHECK(!regs[0]&&regs[2]==0x12345678u&&rt.io_value==0x12345678u);
        CHECK(rt.x.budget==98&&rt.x.ip==BASE+6&&rt.x.exit_kind==PM32_EXIT_CR0);
        /* Refused CR access is not charged and does not change registers. */
        reset();entry=compile(seq,sizeof(seq),BASE);rt.system=system_probe;
        system_calls=0;system_allow=false;run(BASE,entry);
        CHECK(system_calls==1&&!regs[2]&&rt.x.budget==100&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        /* Far immediate dispatch: target and selector must survive the ABI. */
        const uint8_t farjmp[]={0xea,0x78,0x56,0x34,0x12,0x08,0};
        reset();entry=compile(farjmp,sizeof(farjmp),BASE);rt.system=system_probe;
        system_calls=0;system_allow=true;run(BASE,entry);
        CHECK(system_calls==1&&system_last_ctl==(PM32_SYS_FAR_JMP|(8u<<16))&&system_last_value==0x12345678u);
        CHECK(rt.x.cs==8&&rt.segment_selectors[PM32_CS]==8&&rt.x.ip==0x12345678u&&rt.x.budget==99&&rt.x.exit_kind==XLAT_EXIT_BRANCH);
#ifndef XRIP_NO_SALC
        /* STC; SALC; LOCK ADD [EBX],EAX; CLC; SALC. */
        const uint8_t locked[]={0xf9,0xd6,0xf0,0x01,0x03,0xf8,0xd6,0xf1};
        reset();entry=compile(locked,sizeof(locked),BASE);regs[0]=0xabcd1200;regs[3]=0x130000;
        wr32(regs[3],1);run(BASE,entry);
        CHECK(regs[0]==0xabcd1200&&rd32(regs[3])==0xabcd1300&&!(resolve(&rt.x)&1u));
        CHECK(rt.x.budget==95&&rt.x.ip==BASE+7);
#endif
    }
    {
        /* MOV FS,AX; MOV EDX,FS:[EBX]; POP GS; LFS ECX,[ESI]; INT3. */
        const uint8_t seq[]={0x8e,0xe0,0x64,0x8b,0x13,0x0f,0xa9,0x0f,0xb4,0x0e,0xf1};
        reset();entry=compile(seq,sizeof(seq),BASE);rt.system=system_probe;
        system_calls=0;system_allow=true;regs[0]=0x23;regs[3]=0x30000;regs[4]=0x140000;regs[6]=0x130010;
        wr32(0x130000,0x12345678);wr32(0x140000,0x33);wr32(0x130010,0x89abcdef);wr32(0x130014,0x43);
        run(BASE,entry);
        CHECK(system_calls==3&&system_last_ctl==PM32_FS&&system_last_value==0x43);
        CHECK(regs[2]==0x12345678&&regs[1]==0x89abcdef&&regs[4]==0x140004);
        CHECK(rt.segment_selectors[PM32_GS]==0x33&&rt.segment_selectors[PM32_FS]==0x43&&rt.x.budget==96&&rt.x.ip==BASE+10);
        /* A rejected POP must not advance ESP. */
        const uint8_t popgs[]={0x0f,0xa9,0x40,0xf1};
        reset();entry=compile(popgs,sizeof(popgs),BASE);rt.system=system_probe;
        regs[4]=0x140000;system_calls=0;system_allow=false;run(BASE,entry);
        CHECK(system_calls==1&&regs[4]==0x140000&&!regs[0]&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        /* SS loads complete, then stop before their successor. */
        const uint8_t movss[]={0x8e,0xd0,0x40,0xf1};
        reset();entry=compile(movss,sizeof(movss),BASE);rt.system=system_probe;
        regs[0]=0x28;system_allow=true;system_calls=0;run(BASE,entry);
        CHECK(system_calls==1&&system_last_ctl==(PM32_SS|PM32_SYS_SHADOW));
        CHECK(regs[0]==0x28&&rt.x.budget==99&&rt.x.ip==BASE+2&&rt.x.exit_kind==XLAT_EXIT_STOP);
        const uint8_t lss[]={0x0f,0xb2,0x23,0x40,0xf1};
        reset();entry=compile(lss,sizeof(lss),BASE);rt.system=system_probe;regs[3]=0x130010;
        wr32(0x130010,0x140000);wr32(0x130014,0x28);run(BASE,entry);
        CHECK(regs[4]==0x140000&&!regs[0]&&rt.x.budget==99&&rt.x.ip==BASE+3&&rt.x.exit_kind==XLAT_EXIT_STOP);
        /* LAR leaves destination unchanged on ZF=0; STR writes a word. */
        const uint8_t query[]={0x0f,0x02,0xc1,0x0f,0x00,0x0b,0xf1};
        reset();entry=compile(query,sizeof(query),BASE);rt.system=system_probe;
        regs[0]=0xdeadbeef;regs[1]=0;regs[3]=0x130000;wr32(regs[3],0xabcdef01);
        run(BASE,entry);
        CHECK(regs[0]==0xdeadbeef&&!(resolve(&rt.x)&0x40u)&&rd32(regs[3])==0xabcd0038u);
        regs[1]=0x23;rt.x.budget=100;run(BASE,entry);
        CHECK(regs[0]==0x00cf9300u&&(resolve(&rt.x)&0x40u)&&rt.x.budget==98);
        const uint8_t sgdt[]={0x0f,0x01,0x03,0xf1};
        reset();entry=compile(sgdt,sizeof(sgdt),BASE);rt.system=system_probe;
        regs[3]=0x130ffdu;pages[0x131]=1;system_calls=0;run(BASE,entry);
        CHECK(!system_calls&&rt.x.budget==100&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    }
    {
        /* PUSH [EBX]; POP [EBX+4]; MUL [EBX]; DIV [EBX]; INT3. */
        const uint8_t seq[]={0xff,0x33,0x8f,0x43,4,0xf7,0x23,0xf7,0x33,0xf1};
        reset();entry=compile(seq,sizeof(seq),BASE);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[3]=0xa1000u;regs[4]=0x140000;regs[0]=7;
        uint32_t v=3;memcpy(vga_probe_mem+0x1000,&v,4);
        vga_reads=vga_writes=0;run(BASE,entry);
        memcpy(&v,vga_probe_mem+0x1004,4);
        CHECK(v==3&&regs[0]==7&&!regs[2]&&regs[4]==0x140000);
        CHECK(vga_reads==3&&vga_writes==1&&rt.x.ip==BASE+9&&rt.x.budget==96);
        /* Stack protection must refuse before the first source latch read. */
        reset();entry=compile(seq,sizeof(seq),BASE);rt.vga_read=vga_probe_read;
        regs[3]=0xa1000u;regs[4]=0x140000;pages[0x13f]=1;vga_reads=0;
        run(BASE,entry);
        CHECK(!vga_reads&&regs[4]==0x140000&&rt.x.budget==100&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        /* Near CALL/JMP through a VGA operand; RET from direct RAM. */
        const uint8_t call[]={0xff,0x13,0xf1};
        const uint8_t ret[]={0xc3};
        reset();entry=compile(call,sizeof(call),BASE);compile(ret,sizeof(ret),BASE+0x1000);
        rt.vga_read=vga_probe_read;regs[3]=0xa1000u;regs[4]=0x140000;
        v=BASE+0x1000;memcpy(vga_probe_mem+0x1000,&v,4);vga_reads=0;
        run(BASE,entry);
        CHECK(vga_reads==1&&regs[4]==0x140000&&rd32(0x13fffc)==BASE+2&&rt.x.ip==BASE+2&&rt.x.budget==98);
        const uint8_t jump[]={0xff,0x23};
        reset();entry=compile(jump,sizeof(jump),BASE);rt.vga_read=vga_probe_read;
        regs[3]=0xa1000u;vga_reads=0;run(BASE,entry);
        CHECK(vga_reads==1&&rt.x.ip==BASE+0x1000&&rt.x.budget==99&&rt.x.exit_kind==XLAT_EXIT_BRANCH);
        /* A faulting divisor is read once; no later INC is executed. */
        const uint8_t div[]={0xf7,0x33,0x41,0xf1};
        reset();entry=compile(div,sizeof(div),BASE);rt.vga_read=vga_probe_read;
        regs[3]=0xa1000u;regs[0]=9;v=0;memcpy(vga_probe_mem+0x1000,&v,4);vga_reads=0;
        run(BASE,entry);
        CHECK(vga_reads==1&&regs[0]==9&&!regs[2]&&!regs[1]&&rt.x.budget==99&&rt.x.ip==BASE&&rt.x.exit_kind==PM32_EXIT_DE);
        /* BOUND must not read the second bound when the first fails. */
        const uint8_t bound[]={0x62,0x03,0x41,0xf1};
        reset();entry=compile(bound,sizeof(bound),BASE);rt.vga_read=vga_probe_read;
        regs[3]=0xa1000u;regs[0]=1;v=2;memcpy(vga_probe_mem+0x1000,&v,4);
        v=4;memcpy(vga_probe_mem+0x1004,&v,4);vga_reads=0;run(BASE,entry);
        CHECK(vga_reads==1&&!regs[1]&&rt.x.budget==99&&rt.x.ip==BASE&&rt.x.exit_kind==PM32_EXIT_BR);
        regs[0]=3;rt.x.budget=100;vga_reads=0;run(BASE,entry);
        CHECK(vga_reads==2&&regs[1]==1&&rt.x.budget==98&&rt.x.ip==BASE+3);
        /* Full 108-byte FNSAVE extent, same physical address for fpu.c. */
        const uint8_t save[]={0xdd,0x33,0xf1};
        reset();entry=compile(save,sizeof(save),BASE);rt.fpu=fpu_probe;
        rt.vga_write=vga_probe_write;fpu_calls=0;fpu_allow=true;regs[3]=0xc0000u-108u;
        run(BASE,entry);
        CHECK(fpu_calls==1&&fpu_addr[0]==0xc0000u-108u&&rt.x.budget==99&&rt.x.ip==BASE+2);
        regs[3]++;rt.x.budget=100;run(BASE,entry);
        CHECK(fpu_calls==1&&rt.x.budget==100&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    }
    {
        /* ADD byte [EBX],1; XCHG AL,[EBX]; CMP byte [EBX],7;
         * SETE [EBX+1]; NOT byte [EBX]; INT3. */
        const uint8_t rmw[]={0x80,0x03,1,0x86,0x03,0x80,0x3b,7,0x0f,0x94,0x43,1,0xf6,0x13,0xf1};
        reset();entry=compile(rmw,sizeof(rmw),BASE);regs[3]=0xa1000u;regs[0]=7;
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        vga_probe_mem[0x1000]=0x7f;vga_probe_mem[0x1001]=0;vga_reads=vga_writes=0;
        run(BASE,entry);
        CHECK((regs[0]&255u)==0x80u&&vga_probe_mem[0x1000]==0xf8u&&vga_probe_mem[0x1001]==1u);
        CHECK(vga_reads==4&&vga_writes==4&&rt.x.ip==BASE+14&&rt.x.budget==95);
        reset();entry=compile(rmw,sizeof(rmw),BASE);regs[3]=0xa1000u;rt.vga_read=vga_probe_read;
        vga_reads=vga_writes=0;run(BASE,entry);
        CHECK(!vga_reads&&!vga_writes&&rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE&&rt.x.budget==100);
        /* Zero ordinary shift reads/writes; zero SHLD reads only. */
        const uint8_t shifts[]={0xc0,0x23,0,0x0f,0xa5,0x03,0xf1};
        reset();entry=compile(shifts,sizeof(shifts),BASE);regs[3]=0xa1000u;regs[1]=0;
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        vga_probe_mem[0x1000]=0x12;vga_reads=vga_writes=0;run(BASE,entry);
        CHECK(vga_probe_mem[0x1000]==0x12&&vga_reads==2&&vga_writes==1&&rt.x.ip==BASE+6);
    }
    {
        /* MOV AH,[EBX]; MOV [EBX+4],AX; MOVZX ECX,[EBX+1];
         * MOVSX EDX,[EBX+2]; MOV [EBX+8],ES; XLAT; INT3. */
        const uint8_t seq[]={0x8a,0x23,0x66,0x89,0x43,0x04,0x0f,0xb6,0x4b,0x01,
            0x0f,0xbe,0x53,0x02,0x8c,0x43,0x08,0xd7,0xf1};
        reset();entry=compile(seq,sizeof(seq),BASE);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[0]=0x12340003u;regs[3]=0xa1000u;rt.segment_selectors[PM32_ES]=0x1234u;
        for(unsigned i=0;i<4;i++) vga_probe_mem[0x1000+i]=(uint8_t)(0x81u+i);
        vga_reads=vga_writes=0;
        run(BASE,entry);
        CHECK(regs[0]==0x12348184u&&regs[1]==0x82u&&regs[2]==0xffffff83u);
        CHECK(vga_probe_mem[0x1004]==3&&vga_probe_mem[0x1005]==0x81);
        CHECK(vga_probe_mem[0x1008]==0x34&&vga_probe_mem[0x1009]==0x12);
        CHECK(vga_reads==4&&vga_writes==2&&rt.x.ip==BASE+18&&rt.x.budget==94);
        /* Reuse the same compiled sequence on direct RAM. */
        regs[0]=0x12340003u;regs[3]=0x130000u;rt.x.budget=100;
        for(unsigned i=0;i<4;i++) mem[0x130000+i]=(uint8_t)(0x81u+i);
        run(BASE,entry);
        CHECK(regs[0]==0x12348184u&&regs[1]==0x82u&&regs[2]==0xffffff83u);
        CHECK(mem[0x130004]==3&&mem[0x130005]==0x81&&vga_reads==4&&vga_writes==2);
        /* A protected direct write may never fall through to VGA. */
        const uint8_t storeseq[]={0x89,0x03,0x40,0xf1};
        reset();entry=compile(storeseq,sizeof(storeseq),BASE);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[0]=0x89abcdefu;regs[3]=0x130000u;pages[0x130]=1;
        run(BASE,entry);
        CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE&&rt.x.budget==100&&vga_writes==2);
        /* No callback or a width crossing the VGA end is a side exit. */
        reset();entry=compile(storeseq,sizeof(storeseq),BASE);regs[3]=0xa1000u;
        run(BASE,entry);CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE&&rt.x.budget==100);
        rt.vga_write=vga_probe_write;regs[3]=0xbffffu;rt.x.budget=100;
        run(BASE,entry);CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE&&vga_writes==2);
    }
    {
        const uint8_t ioseq[]={0xe4,0x61,0x66,0xe7,0x80,0xed,0xef,0xf1};
        reset();entry=compile(ioseq,sizeof(ioseq),BASE);rt.io=port_probe;
        regs[0]=0xabcd1234u;regs[2]=0x456789abu;port_calls=0;port_limit=8;port_stop=0;
        run(BASE,entry);
        CHECK(port_calls==4&&regs[0]==0x89abcdf1u&&rt.x.ip==BASE+7&&rt.x.budget==96);
        CHECK(port_ctls[0]==(0x61u|(1u<<16))&&port_ctls[1]==(0x80u|(2u<<16)|PM32_IO_OUT));
        CHECK(port_values[1]==0x12efu&&port_values[3]==0x89abcdf1u);
        CHECK(port_ctls[2]==(0x89abu|(4u<<16))&&port_ctls[3]==(0x89abu|(4u<<16)|PM32_IO_OUT));
        const uint8_t ifseq[]={0xfb,0x40,0xf1};
        reset();entry=compile(ifseq,sizeof(ifseq),BASE);rt.io=port_probe;
        rt.x.eflags=2;port_calls=0;port_limit=8;port_stop=1;
        run(BASE,entry);
        CHECK(port_calls==1&&regs[0]==0&&rt.x.ip==BASE+1&&rt.x.budget==99&&rt.x.exit_kind==XLAT_EXIT_STOP);
        CHECK((rt.x.eflags&0x200u)!=0);
        port_stop=0;
    }
    {
        /* FLD1; FSTP m64 via FS; FNSTSW AX; FWAIT; unsupported INT3. */
        const uint8_t fpseq[]={0xd9,0xe8,0x64,0xdd,0x1b,0xdf,0xe0,0x9b,0xf1};
        reset();entry=compile(fpseq,sizeof(fpseq),BASE);
        rt.fpu=fpu_probe;fpu_calls=0;fpu_allow=true;
        rt.fs_gs_base[0]=0x100000u;regs[3]=0x30000u;regs[0]=0xabcd5678u;
        run(BASE,entry);
        CHECK(fpu_calls==4&&fpu_ctl[0]==(1u|(5u<<3)));
        CHECK(fpu_ctl[1]==(5u|(3u<<3)|PM32_FPU_CTL_MEM)&&fpu_addr[1]==0x130000u);
        CHECK(fpu_ctl[2]==(7u|(4u<<3))&&fpu_ctl[3]==PM32_FPU_CTL_WAIT);
        CHECK(regs[0]==0xabcd1234u&&regs[3]==0x30000u&&rt.x.budget==96&&rt.x.ip==BASE+8);
        /* FNSAVE must guard all 108 (or 94) bytes before the first write. */
        const uint8_t save[]={0xdd,0x33,0xf1},save16[]={0x66,0xdd,0x33,0xf1};
        for(unsigned wide=0;wide<2;wide++) {
            const uint8_t *prog=wide?save:save16;
            reset();entry=compile(prog,wide?sizeof(save):sizeof(save16),BASE);
            rt.fpu=fpu_probe;fpu_calls=0;regs[3]=0x130fc0u;pages[0x131]=1;
            run(BASE,entry);
            CHECK(!fpu_calls&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
            pages[0x131]=0;rt.x.budget=100;run(BASE,entry);
            CHECK(fpu_calls==1&&fpu_addr[0]==0x130fc0u);
            CHECK(fpu_ctl[0]==(5u|(6u<<3)|PM32_FPU_CTL_MEM|(wide?0:PM32_FPU_CTL_OP16)));
        }
        /* #NM/WAIT refusal or missing callback must refund the instruction. */
        const uint8_t fpone[]={0xd9,0xe8,0xf1};
        reset();entry=compile(fpone,sizeof(fpone),BASE);
        fpu_calls=0;fpu_allow=false;rt.fpu=fpu_probe;run(BASE,entry);
        CHECK(fpu_calls==1&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        rt.fpu=NULL;run(BASE,entry);
        CHECK(fpu_calls==1&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    }
    {
        /* One region, two different FS/GS contexts. LEA ignores overrides,
         * selector reads are dynamic, memory MOV Sreg remains a word store. */
        const uint8_t segs[]={0x64,0x8b,0x03,0x65,0x8d,0x13,0x8c,0xe1,
            0x65,0x8c,0x23,0x0f,0xa8,0x5e,0xf1};
        reset();entry=compile(segs,sizeof(segs),BASE);
        for(unsigned pass=0;pass<2;pass++) {
            rt.fs_gs_base[0]=0x110000+pass*0x1000u;rt.fs_gs_base[1]=0x130000+pass*0x1000u;
            rt.segment_selectors[PM32_FS]=(uint16_t)(0x23+pass*8);rt.segment_selectors[PM32_GS]=0x3b;
            regs[3]=0x21;regs[4]=0x140000;rt.x.budget=100;
            wr32(rt.fs_gs_base[0]+0x21,0x76543210u+pass);wr32(rt.fs_gs_base[1]+0x21,0xaabbccdd);
            run(BASE,entry);
            CHECK(regs[0]==0x76543210u+pass&&regs[2]==0x21&&regs[1]==rt.segment_selectors[PM32_FS]&&regs[6]==0x3b);
            CHECK(rd32(rt.fs_gs_base[1]+0x21)==(0xaabb0000u|rt.segment_selectors[PM32_FS]));
            CHECK(regs[4]==0x140000&&rt.x.budget==94&&rt.x.ip==BASE+sizeof(segs)-1);
        }
        /* Post-pop ESP offset plus FS, including the protected destination. */
        const uint8_t popfs[]={0x64,0x8f,0x04,0x24,0xf1};
        reset();entry=compile(popfs,sizeof(popfs),BASE);regs[4]=0x130000;rt.fs_gs_base[0]=0x10000;
        wr32(0x130000,0xdeadbeef);wr32(0x140004,0xaabbccdd);pages[0x140000>>12]=1;run(BASE,entry);
        CHECK(regs[4]==0x130000&&rd32(0x140004)==0xaabbccdd&&rt.x.budget==100&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        pages[0x140000>>12]=0;run(BASE,entry);
        CHECK(regs[4]==0x130004&&rd32(0x140004)==0xdeadbeef&&rt.x.budget==99);
        /* FS XLAT and GS REP MOVSB: only the offset is truncated. */
        const uint8_t segstr[]={0x64,0x67,0xd7,0x65,0x67,0xf3,0xa4,0xf1};
        reset();entry=compile(segstr,sizeof(segstr),BASE);rt.fs_gs_base[0]=0x110000;rt.fs_gs_base[1]=0x130000;
        regs[0]=2;regs[3]=0x1234ffff;regs[6]=0xffff;regs[7]=0x200;regs[1]=2;
        mem[0x110001]=0x7a;mem[0x13ffff]=0x12;mem[0x130000]=0x34;run(BASE,entry);
        CHECK(regs[0]==0x7a&&regs[6]==1&&regs[7]==0x202&&regs[1]==0&&mem[0x200]==0x12&&mem[0x201]==0x34);
        CHECK(rt.x.budget==96&&rt.x.ip==BASE+sizeof(segstr)-1);
        const uint8_t arpl[]={0x65,0x63,0x0b,0x63,0xc1,0xf1};
        reset();entry=compile(arpl,sizeof(arpl),BASE);rt.fs_gs_base[1]=0x130000;regs[3]=1;regs[0]=0x12340003;regs[1]=0x56780000;
        wr32(0x130001,0xaabb0010);run(BASE,entry);
        CHECK(rd32(0x130001)==0xaabb0010&&regs[1]==0x56780003&&(resolve(&rt.x)&0x40u)&&rt.x.budget==98);
    }
    {
        /* Signed bit-string index, immediate masking, BSF/BSR and CF/ZF. */
        const uint8_t bits[]={0x0f,0xab,0x0b,0x0f,0xba,0x33,0x21,0x0f,0xbc,0xc0,0x0f,0xbd,0xd0,0xf1};
        reset();entry=compile(bits,sizeof(bits),BASE);
        regs[0]=0x1004;regs[1]=UINT32_MAX;regs[3]=0x130004;
        wr32(0x130000,0);wr32(0x130004,2);run(BASE,entry);
        CHECK(rd32(0x130000)==0x80000000u&&rd32(0x130004)==0&&regs[0]==2&&regs[2]==1);
        CHECK(rt.x.ip==BASE+13&&rt.x.budget==96&&(resolve(&rt.x)&0x41u)==1);
        reset();entry=compile(bits,sizeof(bits),BASE);
        regs[0]=0x1004;regs[1]=UINT32_MAX;regs[3]=0x130004;pages[0x130000>>12]=1;
        wr32(0x130000,0);run(BASE,entry);
        CHECK(rd32(0x130000)==0&&regs[0]==0x1004&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        const uint8_t scans[]={0x66,0x0f,0xbd,0xc3,0xf1};
        reset();entry=compile(scans,sizeof(scans),BASE);regs[0]=0x76543210;regs[3]=0x12340000;
        run(BASE,entry);CHECK(regs[0]==0x76543210&&(resolve(&rt.x)&0x40u)&&rt.x.budget==99);
        const uint8_t table[]={0xd7,0x67,0xd7,0xf1};
        reset();entry=compile(table,sizeof(table),BASE);regs[0]=0x12340001;regs[3]=0x12ffff;
        mem[0x130000]=2;mem[1]=0x77;run(BASE,entry);
        CHECK(regs[0]==0x12340077&&rt.x.ip==BASE+3&&rt.x.budget==98);
        const uint8_t exchange[]={0x87,0x1b,0xf1}; /* XCHG [EBX], EBX */
        reset();entry=compile(exchange,sizeof(exchange),BASE);regs[3]=0x130000;
        wr32(0x130000,0x55667788);run(BASE,entry);
        CHECK(regs[3]==0x55667788&&rd32(0x130000)==0x130000&&rt.x.budget==99&&rt.x.eflags==0x202);
        reset();entry=compile(exchange,sizeof(exchange),BASE);regs[3]=0x130000;pages[0x130000>>12]=1;
        wr32(0x130000,0x55667788);run(BASE,entry);
        CHECK(regs[3]==0x130000&&rd32(0x130000)==0x55667788&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        const uint8_t bound[]={0x62,0x03,0x41,0xf1};
        reset();entry=compile(bound,sizeof(bound),BASE);regs[0]=(uint32_t)-2;regs[3]=0x130000;
        wr32(0x130000,(uint32_t)-5);wr32(0x130004,4);run(BASE,entry);
        CHECK(regs[0]==(uint32_t)-2&&regs[1]==1&&rt.x.budget==98&&rt.x.ip==BASE+3);
        reset();entry=compile(bound,sizeof(bound),BASE);regs[0]=5;regs[3]=0x130000;
        run(BASE,entry);CHECK(regs[0]==5&&!regs[1]&&rt.x.budget==99&&rt.x.ip==BASE&&rt.x.exit_kind==PM32_EXIT_BR);
        const uint8_t decimal[]={0xd4,10,0xd5,10,0xf1};
        reset();entry=compile(decimal,sizeof(decimal),BASE);regs[0]=0x12340063;
        run(BASE,entry);CHECK(regs[0]==0x12340063&&rt.x.budget==98&&rt.x.ip==BASE+4);
        /* AAM 0 is charged once, with original EIP and no AX/flag change. */
        const uint8_t aam0[]={0xd4,0,0x41,0xf1};
        reset();entry=compile(aam0,sizeof(aam0),BASE);regs[0]=0x12345678;
        rt.x.eflags=0x203;rt.x.lazy_cf=1;run(BASE,entry);
        CHECK(regs[0]==0x12345678&&!regs[1]&&rt.x.budget==99&&rt.x.ip==BASE&&
              rt.x.exit_kind==PM32_EXIT_DE&&resolve(&rt.x)==0x203);
    }
    /* Grouped stack/flags helper ABI, ordinary continuation, and refusal
     * of a write after a successful stack read without changing ESP. */
    const uint8_t allregs[]={0x60,0xb8,0,0,0,0,0x61,0xf1};
    reset();entry=compile(allregs,sizeof(allregs),BASE);
    uint32_t before_regs[8];
    for(unsigned i=0;i<8;i++) regs[i]=0x12345678u+i;
    regs[4]=0x140003;memcpy(before_regs,regs,sizeof regs);
    run(BASE,entry);
    CHECK(!memcmp(before_regs,regs,sizeof regs)&&rt.x.budget==97&&rt.x.ip==BASE+7);
    CHECK(rd32(0x140003-5*4)==0x140003);
    const uint8_t frame_ops[]={0xc8,0x10,0,0,0xc9,0xf1};
    reset();entry=compile(frame_ops,sizeof(frame_ops),BASE);
    regs[4]=0x140000;regs[5]=0x130003;run(BASE,entry);
    CHECK(regs[4]==0x140000&&regs[5]==0x130003&&rt.x.ip==BASE+5&&rt.x.budget==98);
    const uint8_t popmem[]={0x8f,0x04,0x24,0xf1}; /* POP [ESP] */
    reset();entry=compile(popmem,sizeof(popmem),BASE);regs[4]=0x12fffc;
    wr32(regs[4],0xaabbccddu);wr32(0x130000,0x99887766u);pages[0x130000>>12]=1;
    run(BASE,entry);
    CHECK(regs[4]==0x12fffc&&rd32(0x130000)==0x99887766u&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    pages[0x130000>>12]=0;run(BASE,entry);
    CHECK(regs[4]==0x130000&&rd32(0x130000)==0xaabbccddu&&rt.x.ip==BASE+3&&rt.x.budget==99);
    const uint8_t flag_ops[]={0x9c,0xf8,0x9d,0x9f,0xf5,0x9e,0xf1};
    reset();entry=compile(flag_ops,sizeof(flag_ops),BASE);
    regs[0]=0x12345678;regs[4]=0x140000;rt.x.eflags=0x203;rt.x.lazy_cf=1;
    run(BASE,entry);
    CHECK(regs[0]==0x12340378&&regs[4]==0x140000&&rt.x.eflags==0x203&&rt.x.lazy_cf==1&&rt.x.ip==BASE+6&&rt.x.budget==94);
    const uint8_t popflags[]={0x9d,0xf1};
    reset();entry=compile(popflags,sizeof(popflags),BASE);regs[4]=0x140000;
    wr32(regs[4],0x302);run(BASE,entry);
    CHECK(regs[4]==0x140000&&rt.x.eflags==0x202&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    /* Implicit accumulator pair, source aliases and memory operands. */
    const uint8_t muldiv[]={0xf7,0xe1,0xf7,0xf1,0x40,0xf1}; /* MUL ECX; DIV ECX; INC EAX */
    reset();entry=compile(muldiv,sizeof(muldiv),BASE);
    regs[0]=0xf0000000u;regs[1]=3;regs[3]=0x76543210;regs[4]=0x140000;
    run(BASE,entry);
    CHECK(regs[0]==0xf0000001u&&regs[2]==0&&regs[1]==3&&regs[3]==0x76543210&&regs[4]==0x140000);
    CHECK(rt.x.budget==97&&rt.x.ip==BASE+5);
    const uint8_t divide[]={0x40,0xf7,0x33,0x41,0xf1}; /* INC EAX; DIV [EBX]; INC ECX */
    reset();entry=compile(divide,sizeof(divide),BASE);
    regs[0]=9;regs[2]=0;regs[3]=0x130001;wr32(regs[3],0);
    run(BASE,entry);
    CHECK(regs[0]==10&&regs[2]==0&&regs[1]==0&&rt.x.budget==98&&rt.x.ip==BASE+1&&rt.x.exit_kind==PM32_EXIT_DE);
    wr32(regs[3],3);reset();entry=compile(divide,sizeof(divide),BASE);
    regs[0]=9;regs[3]=0x130001;run(BASE,entry);
    CHECK(regs[0]==3&&regs[2]==1&&regs[1]==1&&rt.x.budget==97&&rt.x.ip==BASE+4);
    const uint8_t alias[]={0xf6,0xe4,0xf1}; /* MUL AH, AL=7 AH=3 */
    reset();entry=compile(alias,sizeof(alias),BASE);regs[0]=0xdead0307;regs[2]=0xabcd1234;run(BASE,entry);
    CHECK(regs[0]==0xdead0015&&regs[2]==0xabcd1234&&rt.x.budget==99&&rt.x.ip==BASE+2);
    const uint8_t narrow[]={0x10,0x13,0x66,0xd1,0x2b,0xf1}; /* ADC [EBX],DL; SHR word [EBX],1 */
    reset();entry=compile(narrow,sizeof(narrow),BASE);regs[3]=0x130001;regs[2]=1;
    mem[regs[3]]=0xfe;mem[regs[3]+1]=0x12;rt.x.eflags=0x203;rt.x.lazy_cf=1;
    run(BASE,entry);
    CHECK(mem[regs[3]]==0&&mem[regs[3]+1]==9&&regs[2]==1&&rt.x.budget==98&&rt.x.ip==BASE+5);
    /* A REP block can run adjacent to ordinary native code in one frame.
     * Verify actual emitted helper ABI and partial progress/restart. */
    const uint8_t strings[]={0xb9,3,0,0,0,0xf3,0xa5,0x40,0xf1};
    reset(); entry=compile(strings,sizeof(strings),BASE);
    regs[0]=7;regs[2]=0x12345678;regs[3]=0x23456789;regs[4]=0x140000;
    regs[5]=0x34567890;regs[6]=0x130001;regs[7]=0x140001;
    for(unsigned j=0;j<12;j++) mem[regs[6]+j]=(uint8_t)(0x20+j);
    run(BASE,entry);
    CHECK(regs[0]==8&&regs[1]==0&&regs[6]==0x13000d&&regs[7]==0x14000d);
    CHECK(regs[2]==0x12345678&&regs[3]==0x23456789&&regs[4]==0x140000&&regs[5]==0x34567890);
    CHECK(!memcmp(mem+0x130001,mem+0x140001,12)&&rt.x.ip==BASE+8&&rt.x.budget==94);
    const uint8_t repmov[]={0xf3,0xa4,0xf1};
    reset();entry=compile(repmov,sizeof(repmov),BASE);regs[1]=4;regs[6]=0x130000;regs[7]=0x140000;
    rt.x.budget=2;run(BASE,entry);
    CHECK(regs[1]==2&&regs[6]==0x130002&&regs[7]==0x140002&&rt.x.ip==BASE&&rt.x.budget==0&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
    rt.x.budget=10;run(BASE,entry);
    CHECK(regs[1]==0&&rt.x.ip==BASE+2&&rt.x.budget==7);
    reset();entry=compile(repmov,sizeof(repmov),BASE);regs[1]=3;regs[6]=0x130000;regs[7]=0x13ffff;
    pages[0x140000>>PM32_PAGE_SHIFT]=1;run(BASE,entry);
    CHECK(regs[1]==2&&regs[6]==0x130001&&regs[7]==0x140000&&rt.x.ip==BASE&&rt.x.budget==99&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    /* CALL -> independently compiled B -> independently compiled return
     * continuation -> indirect miss. One native frame for the whole chain. */
    const uint32_t a=0x110000,b=0x112000; uint32_t rel=b-(a+5);
    uint8_t call[]={0xe8,(uint8_t)rel,(uint8_t)(rel>>8),(uint8_t)(rel>>16),(uint8_t)(rel>>24)};
    const uint8_t callee[]={0xb8,41,0,0,0,0xc3},cont[]={0x83,0xc0,1,0xff,0xe1};
    reset();entry=compile(call,sizeof(call),a);compile(callee,sizeof(callee),b);compile(cont,sizeof(cont),a+5);
    regs[1]=0xe0123456u;regs[4]=0x140000;run(a,entry);
    CHECK(regs[0]==42&&regs[4]==0x140000&&rd32(0x13fffc)==a+5&&rt.x.ip==regs[1]&&rt.x.budget==95);
    /* With no external links, the local CALL and predicted RET must
     * still complete. A different caller must return to its own EIP. */
    const uint8_t local[]={0xe8,3,0,0,0,0x40,0xff,0xe1,0x83,0xc0,2,0xc3};
    reset();entry=compile(local,sizeof local,a);
    const uint32_t leaf=links[pm32_link_slot(a+8)].code;
    CHECK(leaf);
    memset(links,0,sizeof(links));
    regs[1]=0x12345678;regs[4]=0x140000;run(a,entry);
    CHECK(regs[0]==3&&regs[4]==0x140000&&rd32(0x13fffc)==a+5);
    CHECK(rt.x.ip==regs[1]&&rt.x.budget==95&&rt.x.exit_kind==XLAT_EXIT_BRANCH);
    wr32(0x140000,0x87654321u);run(a+8,leaf);
    CHECK(regs[0]==5&&regs[4]==0x140004&&rt.x.ip==0x87654321u&&rt.x.budget==93);
    /* Enter the exported leaf directly. No debit, ADD or pop is allowed
     * on pending IRQ, expired deadline or exhausted budget. */
    for(unsigned stop=0;stop<3;stop++) {
        intr=stop==0;clock_value=stop==1?rt.x.wall_deadline:0;
        rt.x.budget=stop==2?0:100;
        run(a+8,leaf);
        CHECK(rt.x.ip==a+8&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
        CHECK(regs[0]==5&&regs[4]==0x140004&&rt.x.budget==(stop==2?0:100));
    }
    /* One instruction short. Commit only the CALL, then resume the leaf
     * through its public entry with the same insufficient budget. */
    rt.x.budget=2;run(a,entry);
    CHECK(rt.x.ip==a+8&&rt.x.budget==1&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
    CHECK(regs[0]==5&&regs[4]==0x140000&&rd32(0x140000)==a+5);
    run(a+8,leaf);
    CHECK(rt.x.ip==a+8&&rt.x.budget==1&&regs[0]==5&&regs[4]==0x140000);
    rt.x.budget=2;run(a+8,leaf);
    CHECK(rt.x.ip==a+5&&rt.x.budget==0&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
    CHECK(regs[0]==7&&regs[4]==0x140004);
    /* Exactly enough for CALL, ADD and RET. Stop before the INC. */
    intr=0;clock_value=0;rt.x.budget=3;run(a,entry);
    CHECK(rt.x.ip==a+5&&rt.x.budget==0&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
    CHECK(regs[0]==9&&regs[4]==0x140004&&rd32(0x140000)==a+5);
    /* A paired CALL still writes the return slot. Use a segmented,
     * unaligned push across a page boundary. Budget refusal commits the
     * offset ESP, whereas refusal on either page commits nothing. */
    {
        const uint32_t top=0x13f002, slot=0x13fffe;
        reset();rt.x.seg_base[PM32_SS]=0x1000;
        entry=compile(local,sizeof local,a);
        for(unsigned j=0;j<2;j++) {
            const unsigned page=(slot>>PM32_PAGE_SHIFT)+j;
            pages[page]=1;
            regs[4]=top;rt.x.budget=100;wr32(slot,0x11223344);
            run(a,entry);
            CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==a&&rt.x.budget==100);
            CHECK(regs[4]==top&&!regs[0]&&rd32(slot)==0x11223344);
            pages[page]=0;
        }
        rt.x.budget=1;run(a,entry);
        CHECK(rt.x.ip==a+8&&rt.x.exit_kind==XLAT_EXIT_BUDGET&&rt.x.budget==0);
        CHECK(regs[4]==top-4u&&!regs[0]&&rd32(slot)==a+5);
        wr32(slot,0x87654321);rt.x.budget=100;
        run(a+8,links[pm32_link_slot(a+8)].code);
        CHECK(rt.x.ip==0x87654321&&regs[0]==2&&regs[4]==top);
        regs[1]=0x12345678;rt.x.budget=100;run(a,entry);
        CHECK(rt.x.ip==regs[1]&&regs[4]==top&&regs[0]==5&&rd32(slot)==a+5);
        CHECK(rt.x.budget==95);
    }
#if !defined(PM32_LIGHT_HEADS) || PM32_LIGHT_HEADS
    /* CALL leaf / DEC ECX / JNZ caller / INC EAX / RET. Exercise the
     * internal back edge and the independently exported return site. */
    {
        const uint8_t loop[]={0xe8,3,0,0,0,0x49,0x75,0xf8,0x40,0xc3};
#if XLAT_PM32_POLL_AB
        const uint8_t modes[]={PM32_AB_FULL,PM32_AB_OLD_POLL,PM32_AB_OLD_SP,PM32_AB_RETURN,PM32_AB_DEFAULT};
        for(unsigned variant=0;variant<sizeof modes;variant++) {
            pm32_ab_mode=modes[variant];
            const bool defer_irq=pm32_ab_mode==PM32_AB_RETURN;
            const bool defer_time=defer_irq||pm32_ab_mode==PM32_AB_DEFAULT;
#else
        {
            const bool defer_irq=false, defer_time=true;
#endif
            reset();entry=compile(loop,sizeof loop,a);
            const uint32_t tail=links[pm32_link_slot(a+5)].code;
            CHECK(tail);
            for(int left=3;left<=5;left++) {
                regs[0]=0;regs[1]=2;regs[4]=0x140000;
                rt.x.budget=left;run(a,entry);
                CHECK(regs[0]==1&&regs[1]==(left<5?2u:1u)&&regs[4]==0x140000);
                CHECK(rt.x.ip==(left<5?a+5:a)&&rt.x.budget==(left<5?left-3:0));
                CHECK(rt.x.exit_kind==XLAT_EXIT_BUDGET);
            }
            for(unsigned stop=0;stop<3;stop++) {
                intr=stop==0;clock_value=stop==1?rt.x.wall_deadline:0;
                const int left=stop==2?1:10;
                rt.x.budget=left;regs[1]=2;run(a+5,tail);
                CHECK(rt.x.ip==a+5&&rt.x.budget==left&&regs[1]==2);
                CHECK(rt.x.exit_kind==XLAT_EXIT_BUDGET);
            }
            /* CALL writes a+5 after the initial poll. Use its low byte
             * as an IRQ flag, then the aligned word as an expired clock. */
            for(unsigned timer=0;timer<2;timer++) {
                const uint32_t slot=0x13fffc;
                wr32(slot,0);intr=0;clock_value=0;
                rt.x.intr=timer?&intr:mem+slot;
                rt.x.clock=timer?(const volatile uint32_t *)(const void *)(mem+slot):&clock_value;
                regs[0]=0;regs[1]=2;regs[4]=slot+4;rt.x.budget=100;run(a,entry);
                CHECK(rd32(slot)==a+5&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
                if(rt.x.ip==a+8) {
                    /* A full cold table forces an inline poll before INC. */
                    CHECK(PM32_COLD_STUBS<8&&!regs[0]&&regs[1]==2);
                    CHECK(regs[4]==slot&&rt.x.budget==99);
                } else {
                    CHECK(regs[0]==1&&regs[4]==slot+4);
                    const bool defer=timer?defer_time:defer_irq;
                    const bool delayed=rt.x.ip==a;
                    CHECK(delayed==defer||(!delayed&&PM32_COLD_STUBS<8));
                    CHECK(rt.x.ip==(delayed?a:a+5)&&regs[1]==(delayed?1u:2u));
                    CHECK(rt.x.budget==(delayed?95:97));
                }
            }
        }
        /* DEC CX has a 16-bit operand. This otherwise identical loop
         * must observe the new deadline before touching CX. */
        const uint8_t narrow[]={0xe8,4,0,0,0,0x66,0x49,0x75,0xf7,0x40,0xc3};
        reset();entry=compile(narrow,sizeof narrow,a);
        wr32(0x13fffc,0);
        rt.x.clock=(const volatile uint32_t *)(const void *)(mem+0x13fffc);
        regs[1]=2;regs[4]=0x140000;run(a,entry);
        CHECK(rt.x.exit_kind==XLAT_EXIT_BUDGET&&regs[1]==2);
        CHECK((rt.x.ip==a+5&&rt.x.budget==97&&regs[4]==0x140000)||
              (PM32_COLD_STUBS<8&&rt.x.ip==a+9&&rt.x.budget==99&&regs[4]==0x13fffc));
    }
#endif
    /* Reuse the same full head and exported branch target after changing
     * both polling pointers. Neither refusal may consume guest budget. */
    {
        const uint8_t branch[]={0x74,2,0x40,0xf1,0x42,0xf1};
        reset();entry=compile(branch,sizeof branch,a);
        const uint32_t target=links[pm32_link_slot(a+4)].code;
        CHECK(target);
        uint8_t pending=1;
        uint32_t now=UINT32_MAX;
        rt.x.intr=&pending; rt.x.clock=&now; rt.x.wall_deadline=1;
        for(unsigned stop=0;stop<3;stop++) {
            pending=stop==0; now=stop==1?1u:UINT32_MAX;
            const int32_t budget=stop==2?0:1;
            rt.x.budget=budget;
            run(a,entry);
            CHECK(rt.x.ip==a&&rt.x.budget==budget&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
            run(a+4,target);
            CHECK(rt.x.ip==a+4&&rt.x.budget==budget&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
            CHECK(!regs[0]&&!regs[2]);
        }
        rt.x.budget=1; run(a+4,target);
        CHECK(regs[2]==1&&rt.x.ip==a+5&&rt.x.budget==0);
        reset();
    }
    /* Register leaf reads ESP after the CALL. A suspended call must resume
     * via the public entry and observe a changed return address. */
    {
        const uint8_t read_sp[]={0xe8,3,0,0,0,0x40,0xff,0xe1,0x89,0xe0,0xc3};
        reset();rt.x.seg_base[PM32_SS]=0x1000;entry=compile(read_sp,sizeof read_sp,a);
        regs[1]=0x12345678;regs[4]=0x140001;run(a,entry);
        CHECK(regs[0]==0x13fffe&&regs[4]==0x140001&&rd32(0x140ffd)==a+5);
        CHECK(rt.x.ip==regs[1]&&rt.x.budget==95);
        rt.x.budget=1;run(a,entry);
        CHECK(rt.x.ip==a+8&&rt.x.budget==0&&regs[4]==0x13fffd);
        wr32(0x140ffd,0x87654321u);rt.x.budget=100;
        run(a+8,links[pm32_link_slot(a+8)].code);
        CHECK(rt.x.ip==0x87654321u&&regs[0]==0x13fffd&&regs[4]==0x140001);
        /* These two leaves must pop the actual target, even on local entry. */
        const uint8_t replace[]={0xe8,3,0,0,0,0x40,0xff,0xe1,0x89,0x04,0x24,0xc3};
        reset();entry=compile(replace,sizeof replace,a);
        regs[0]=0x76543210;regs[4]=0x140000;run(a,entry);
        CHECK(rt.x.ip==0x76543210&&regs[4]==0x140000&&rt.x.budget==97);
        const uint8_t adjust[]={0xe8,3,0,0,0,0x40,0xff,0xe1,0x83,0xc4,4,0xc3};
        reset();entry=compile(adjust,sizeof adjust,a);
        regs[4]=0x140000;wr32(0x140000,0x76543210);run(a,entry);
        CHECK(rt.x.ip==0x76543210&&regs[4]==0x140004&&rt.x.budget==97);
    }
    /* ROL EAX,3 / ADD [EBX],EAX. Direct RAM, code-page refusal and VGA
     * must each execute the rotate once, including its CF/OF on refusal. */
    {
        const uint8_t pair[]={0xc1,0xc0,3,0x01,0x03,0xf1};
        reset();entry=compile(pair,sizeof(pair),BASE);
        regs[0]=0x20000000;regs[3]=0x5ffe;wr32(regs[3],0xffffffff);run(BASE,entry);
        CHECK(regs[0]==1&&rd32(regs[3])==0&&rt.x.ip==BASE+5&&rt.x.budget==98);
        CHECK((resolve(&rt.x)&0x8d5u)==0x55u);
        pages[6]=1;regs[0]=0x20000000;rt.x.budget=100;run(BASE,entry);
        CHECK(regs[0]==1&&!rd32(regs[3])&&rt.x.ip==BASE+3&&rt.x.budget==99);
        CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&(resolve(&rt.x)&0x8d5u)==0x855u);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[3]=0xa1000;regs[0]=0x20000000;rt.x.budget=100;
        vga_reads=vga_writes=0;memset(vga_probe_mem+0x1000,0,4);run(BASE,entry);
        CHECK(vga_reads==1&&vga_writes==1&&vga_probe_mem[0x1000]==1);
        CHECK(regs[0]==1&&rt.x.ip==BASE+5&&rt.x.budget==98);
        /* ROR EDX,33 / XOR EAX,[EBX] exercises a masked count and a load. */
        const uint8_t read_pair[]={0xc1,0xca,33,0x33,0x03,0xf1};
        reset();entry=compile(read_pair,sizeof(read_pair),BASE);
        regs[2]=3;regs[0]=7;regs[3]=0x4800;wr32(regs[3],2);run(BASE,entry);
        CHECK(regs[2]==0x80000001&&regs[0]==5&&rt.x.budget==98);
        /* The address must see the new EAX. ADC must consume the new CF. */
        const uint8_t alias[]={0xd1,0xc0,0x01,0x08,0xd1,0xca,0x11,0xcb,0xf1};
        reset();entry=compile(alias,sizeof(alias),BASE);
        regs[0]=0x3000;regs[1]=4;regs[2]=1;wr32(0x3000,3);wr32(0x6000,10);
        run(BASE,entry);
        CHECK(rd32(0x3000)==3&&rd32(0x6000)==14&&regs[3]==5&&rt.x.budget==96);
    }
    /* Reload after a RAM update, with and without an adjacent rotate.
     * VGA reads are observable and cannot be replaced by the store value. */
    {
        const uint8_t reload[]={0xc1,0xc0,3,0x01,0x03,0x8b,0x13,0xf1};
        reset();entry=compile(reload,sizeof(reload),BASE);
        regs[0]=0x20000000;regs[3]=0x5ffe;wr32(regs[3],0xffffffff);regs[2]=7;
        run(BASE,entry);
        CHECK(!regs[2]&&!rd32(regs[3])&&rt.x.ip==BASE+7&&rt.x.budget==97);
        CHECK((resolve(&rt.x)&0x8d5u)==0x55u);
        pages[6]=1;regs[0]=0x20000000;regs[2]=7;rt.x.budget=100;run(BASE,entry);
        CHECK(regs[0]==1&&regs[2]==7&&!rd32(regs[3])&&rt.x.budget==99);
        CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE+3);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[3]=0xa1000;regs[0]=0x20000000;rt.x.budget=100;
        vga_reads=vga_writes=0;memset(vga_probe_mem+0x1000,0,4);run(BASE,entry);
        CHECK(vga_reads==2&&vga_writes==1&&regs[2]==1&&rt.x.budget==97);
        /* ADD [EBX],EAX / MOV EBX,[EBX] / ADC ECX,0. Keep the carry
         * and use the old address even though MOV replaces its base. */
        const uint8_t carry[]={0x01,0x03,0x8b,0x1b,0x83,0xd1,0,0xf1};
        reset();entry=compile(carry,sizeof(carry),BASE);
        regs[3]=0x4500;regs[0]=6;wr32(regs[3],0xffffffffu);run(BASE,entry);
        CHECK(regs[3]==5&&rd32(0x4500)==5&&regs[1]==1&&rt.x.budget==97);
        /* Same displacement, different segment. Same address, wider load. */
        const uint8_t other[]={0x01,0x03,0x64,0x8b,0x13,0x00,0x03,0x8b,0x0b,0xf1};
        reset();rt.fs_gs_base[0]=0x100000;entry=compile(other,sizeof(other),BASE);
        regs[3]=0x4500;regs[0]=1;wr32(0x4500,0x12340000);wr32(0x104500,42);
        run(BASE,entry);
        CHECK(regs[2]==42&&regs[1]==0x12340002&&rt.x.budget==96);
    }
    /* XOR / ROL / ADD / MOV. On refusal the XOR and rotate must run
     * exactly once, leaving XOR's ZF/PF and the rotate's CF/OF. */
    {
        const uint8_t seq[]={0x31,0xc8,0xc1,0xc0,3,0x01,0x03,0x8b,0x13,0xf1};
        reset();entry=compile(seq,sizeof(seq),BASE);
        regs[3]=0x5ffe;regs[0]=0x20000001;regs[1]=1;wr32(regs[3],41);
        run(BASE,entry);
        CHECK(regs[0]==1&&regs[2]==42&&rd32(regs[3])==42&&rt.x.budget==96);
        pages[6]=1;regs[0]=1;rt.x.budget=100;run(BASE,entry);
        CHECK(!regs[0]&&regs[2]==42&&rd32(regs[3])==42&&rt.x.budget==98);
        CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.ip==BASE+5);
        CHECK((resolve(&rt.x)&0x8d5u)==0x44u);
        regs[0]=0x20000001;rt.x.budget=100;run(BASE,entry);
        CHECK(regs[0]==1&&rt.x.ip==BASE+5&&(resolve(&rt.x)&0x8d5u)==0x805u);
        rt.vga_read=vga_probe_read;rt.vga_write=vga_probe_write;
        regs[3]=0xa1000;regs[0]=0x20000001;rt.x.budget=100;
        vga_reads=vga_writes=0;memset(vga_probe_mem+0x1000,0,4);run(BASE,entry);
        CHECK(vga_reads==2&&vga_writes==1&&regs[0]==1&&regs[2]==1&&rt.x.budget==96);
        /* ADD EBX,ECX changes the address. The old page is writable,
         * the new one is protected. The guard cannot precede the ADD. */
        const uint8_t alias[]={0x01,0xcb,0xd1,0xc8,0x01,0x03,0xf1};
        reset();entry=compile(alias,sizeof(alias),BASE);
        regs[3]=0x3000;regs[1]=0x1000;regs[0]=4;pages[4]=1;wr32(0x3000,7);
        run(BASE,entry);
        CHECK(regs[3]==0x4000&&regs[0]==2&&rd32(0x3000)==7&&rt.x.ip==BASE+4);
        CHECK(rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.budget==98);
    }
    /* Both Jcc successors immediately replace the flags. Exercise the
     * immediate TEST and register CMP paths with both outcomes. */
    {
        const uint8_t test[]={0xf7,0xc3,4,0,0,0,0x74,4,0x29,0xd0,0xff,0xe7,0x01,0xd0,0xff,0xe7};
        const uint8_t cmp[]={0x39,0xd8,0x72,4,0x29,0xd0,0xff,0xe7,0x01,0xd0,0xff,0xe7};
        for(unsigned k=0;k<2;k++) for(unsigned take=0;take<2;take++) {
            reset();entry=k?compile(cmp,sizeof(cmp),BASE):compile(test,sizeof(test),BASE);
            regs[0]=1;regs[2]=2;regs[3]=k?(take?2:1):(take?0:4);regs[7]=0x87654321u;
            run(BASE,entry);
            CHECK(rt.x.ip==regs[7]&&rt.x.budget==96);
            CHECK(regs[0]==(take?3u:0xffffffffu));
            CHECK((resolve(&rt.x)&0x8d5u)==(take?4u:0x95u));
        }
        /* CMP EAX,EBX / JB with ADC on the taken edge needs the borrow.
         * A shared target can also exit for budget before replacing it. */
        const uint8_t carry[]={0x39,0xd8,0x72,4,0x29,0xd0,0xff,0xe7,0x11,0xd0,0xff,0xe7};
        reset();entry=compile(carry,sizeof(carry),BASE);
        regs[3]=1;regs[7]=0x87654321u;run(BASE,entry);
        CHECK(regs[0]==1&&rt.x.ip==regs[7]);
        const uint8_t shared[]={0x39,0xd8,0x72,2,0x29,0xd0,0x01,0xd0,0xff,0xe7};
        reset();entry=compile(shared,sizeof(shared),BASE);
        regs[3]=1;regs[2]=7;rt.x.budget=2;run(BASE,entry);
        CHECK(rt.x.ip==BASE+6&&rt.x.exit_kind==XLAT_EXIT_BUDGET&&regs[0]==0);
        CHECK((resolve(&rt.x)&0x8d5u)==0x95u);
    }
    /* Grouped stack operations preserve order, flags, unaligned ESP and
     * instruction debit. A failed combined guard changes no guest state. */
    const uint8_t grouped[]={0x50,0x51,0x6a,0xff,0x5a,0x5b,0x5e,0xf1};
    reset();entry=compile(grouped,sizeof(grouped),BASE);
    regs[0]=0x12345678;regs[1]=0x98765432;regs[4]=0x140003;
    rt.x.eflags=0x203;rt.x.lazy_cf=1;
    run(BASE,entry);
    CHECK(regs[2]==UINT32_MAX&&regs[3]==0x98765432&&regs[6]==0x12345678);
    CHECK(regs[4]==0x140003&&rt.x.ip==BASE+7&&rt.x.budget==94&&rt.x.eflags==0x203);
    const uint8_t push_pair[]={0x50,0x51,0xf1};
    reset();entry=compile(push_pair,sizeof(push_pair),BASE);
    regs[4]=0x130004;regs[0]=1;regs[1]=2;pages[0x12f000>>12]=1;
    wr32(0x130000,0xdeadbeef);wr32(0x12fffc,0xdeadbeef);run(BASE,entry);
    CHECK(regs[4]==0x130004&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    CHECK(rd32(0x130000)==0xdeadbeef&&rd32(0x12fffc)==0xdeadbeef);
    pages[0x12f000>>12]=0;run(BASE,entry);
    CHECK(regs[4]==0x12fffc&&rd32(0x130000)==1&&rd32(0x12fffc)==2&&rt.x.budget==98);
    /* A stack group never spans a basic-block chunk: PM32_BLOCK_INSNS + 6
     * PUSH imm8 form two groups. Fail the second group's guard on its own
     * page: the first group's stores, ESP and debit remain; the second
     * group stores nothing and exits at its first PUSH. */
    {
        enum { NPUSH=PM32_BLOCK_INSNS+6u };
        uint8_t pushes[2u*NPUSH+1u];
        for(unsigned i=0;i<NPUSH;i++) { pushes[2u*i]=0x6a; pushes[2u*i+1u]=(uint8_t)(i+1u); }
        pushes[2u*NPUSH]=0xf1;
        const uint32_t top=0x140000u+4u*PM32_BLOCK_INSNS; /* 2nd group below 0x140000 */
        reset();entry=compile(pushes,sizeof(pushes),BASE);
        regs[4]=top;pages[0x13f000>>12]=1;wr32(0x13fffc,0xdeadbeef);
        run(BASE,entry);
        CHECK(regs[4]==0x140000u&&rt.x.ip==BASE+2u*PM32_BLOCK_INSNS&&
              rt.x.exit_kind==XLAT_EXIT_SIDE&&rt.x.budget==100-(int32_t)PM32_BLOCK_INSNS);
        for(unsigned i=0;i<PM32_BLOCK_INSNS;i++) CHECK(rd32(top-4u*(i+1u))==i+1u);
        CHECK(rd32(0x13fffc)==0xdeadbeef);
        reset();entry=compile(pushes,sizeof(pushes),BASE);
        regs[4]=top;run(BASE,entry);
        CHECK(regs[4]==top-4u*NPUSH&&rt.x.ip==BASE+2u*NPUSH&&rt.x.budget==100-(int32_t)NPUSH);
        for(unsigned i=0;i<NPUSH;i++) CHECK(rd32(top-4u*(i+1u))==i+1u);
    }
    /* A failed store refunds the remaining block, preserves previous
     * successful work and stops at the full EIP before the write. */
    const uint8_t write[]={0xb8,0x78,0x56,0x34,0x12,0x89,0x03,0x41,0xf1};
    const uint32_t bad[]={0x120000,0x12fffe,0x9fffe,0xa0000,0xffffe,MEM_SIZE-3,0xfffffffe};
    for(unsigned j=0;j<sizeof(bad)/sizeof(bad[0]);j++) {
        reset();entry=compile(write,sizeof(write),BASE);regs[3]=bad[j];pages[0x120000>>12]=1;pages[0x130000>>12]=1;
        if(j<2)wr32(bad[j],0xfeedface);
        run(BASE,entry);
        CHECK(regs[0]==0x12345678&&regs[1]==0&&rt.x.ip==BASE+5&&rt.x.budget==99&&rt.x.exit_kind==XLAT_EXIT_SIDE);
        if(j<2)CHECK(rd32(bad[j])==0xfeedface);
    }
    reset();entry=compile(write,sizeof(write),BASE);regs[3]=0x130000;run(BASE,entry);
    CHECK(rd32(regs[3])==0x12345678&&regs[1]==1&&rt.x.budget==97&&rt.x.ip==BASE+8);
    for(unsigned j=0;j<3;j++) {
        reset();entry=compile(write,sizeof(write),BASE);regs[3]=0x130000;regs[0]=123;
        if(j==0)rt.x.budget=2;
        if(j==1)intr=1;
        if(j==2)clock_value=rt.x.wall_deadline;
        int32_t old=rt.x.budget;run(BASE,entry);CHECK(regs[0]==123&&rt.x.budget==old&&rt.x.ip==BASE&&rt.x.exit_kind==XLAT_EXIT_BUDGET);
    }
    /* Differential register ALU, including high-byte operands and 32-bit
     * ADC/SBB. All arithmetic flag bits and untouched register halves. */
    unsigned cases=0;
    for(unsigned w=8;w<=32;w*=2)for(unsigned op=0;op<9;op++) {
        uint8_t p[4];unsigned n=0;if(w==16)p[n++]=0x66;
        p[n++]=op==8?(w==8?0x84:0x85):(uint8_t)(op*8+(w!=8));
        p[n++]=w==8?0xd4:0xd0; /* AH or EAX/AX, source DL or EDX/DX */
        p[n++]=0xf1;
        reset();entry=compile(p,n,BASE);
        const uint32_t mask=w==32?UINT32_MAX:(1u<<w)-1u,sign=1u<<(w-1u);
        for(unsigned j=0;j<2048;j++) {
            uint32_t old=rng(),b0=rng(),f=(rng()&0x8d5u)|0x202u;
            regs[0]=old;regs[2]=b0;rt.x.eflags=f;rt.x.lazy_cf=f&1u;rt.x.lazy_op=0;rt.x.budget=5;
            uint32_t x=(w==8?old>>8:old)&mask,y=b0&mask,r=0,carry=0,overflow=0,aux=0;
            uint64_t wide;
            switch(op) {
            case 0:case 2:wide=(uint64_t)x+y+(op==2?(f&1u):0);r=(uint32_t)wide&mask;carry=(wide>>w)&1u;overflow=((~(x^y)&(x^r)&sign)!=0);aux=(x^y^r)&16u;break;
            case 3:case 5:case 7:wide=(uint64_t)y+(op==3?(f&1u):0);r=(x-(uint32_t)wide)&mask;carry=x<wide;overflow=(((x^y)&(x^r)&sign)!=0);aux=(x^y^r)&16u;break;
            case 1:r=x|y;break;case 4:case 8:r=x&y;break;case 6:r=x^y;break;default:abort();
            }
            uint32_t expected=old;if(op!=7&&op!=8)expected=w==8?(old&~0xff00u)|(r<<8):(old&~mask)|r;
            uint32_t flags=(f&~0x8d5u)|szp_ref(r,w)|carry|(overflow<<11)|aux;
            run(BASE,entry);CHECK(regs[0]==expected&&regs[2]==b0&&resolve(&rt.x)==flags&&rt.x.budget==4&&rt.x.ip==BASE+n-1);
            cases++;
        }
    }
    munmap(arena,CAP*4u);printf("PM32 executed native loops/links/guards + %u ALU cases OK\n",cases);
}
#endif
int main(void)
{
    vga_rmw_check();vga_string_check();port_string_check();segment_check();bit_check();stack_check();arithmetic_check();string_check();helper_check();compiler_check();
#if RUN_NATIVE
    native_check();
#else
    puts("PM32 ARM execution not run on this host");
#endif
    return 0;
}
