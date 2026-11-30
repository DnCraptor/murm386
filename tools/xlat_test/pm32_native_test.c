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
    CHECK(region.count==3&&region.entries[0].eip==BASE&&region.entries[0].offset==0);
    CHECK(!pm32_emit_region(code,4,&graph,&scratch,&region)&&!region.count&&!region.size);
    /* NOPs generate no body code but break stack groups. Both versions
     * have the same four stack operations and the same number of blocks. */
    static const uint8_t grouped[]={0x50,0x51,0x52,0x53,0xcc};
    static const uint8_t scalar[]={0x50,0x90,0x51,0x90,0x52,0x90,0x53,0xcc};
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
static uint8_t mem[MEM_SIZE], pages[MEM_SIZE>>PM32_PAGE_SHIFT];
static uint32_t regs[8];
static pm32_link_t links[PM32_LINK_SLOTS];
static pm32_runtime_t rt;
static uint8_t intr;
static uint32_t clock_value;
static uint8_t *arena;
static pm32_trampoline_t tramp;
static unsigned next;
#if XLAT_PM32_PAGED
#define PAGER_SIZE (1u << PM32_PAGER_SHIFT)
static uint8_t resident[MEM_SIZE / PAGER_SIZE], dirty[8];
#endif
static uint8_t *guest_byte(uint32_t a)
{
#if XLAT_PM32_PAGED
    const uint32_t slot = resident[a >> PM32_PAGER_SHIFT];
    CHECK(slot && slot <= sizeof(dirty));
    return mem + (slot - 1u) * PAGER_SIZE + (a & (PAGER_SIZE - 1u));
#else
    return mem + a;
#endif
}
static void wr32(uint32_t a,uint32_t v)
{
    for(unsigned i=0;i<4;i++) *guest_byte(a+i)=(uint8_t)(v>>(8*i));
}
static uint32_t rd32(uint32_t a)
{
    uint32_t v=0;
    for(unsigned i=0;i<4;i++) v|=(uint32_t)*guest_byte(a+i)<<(8*i);
    return v;
}
static void reset(void)
{
    memset(&rt,0,sizeof(rt)); memset(regs,0,sizeof(regs)); memset(pages,0,sizeof(pages));memset(links,0,sizeof(links));
    rt.x.mem=mem;rt.x.mem_size=0xa0000;rt.ext_end=MEM_SIZE;rt.write_pages=pages;rt.page_count=sizeof(pages);
#if XLAT_PM32_PAGED
    memset(resident,0,sizeof(resident));
    memset(dirty,0,sizeof(dirty));
    resident[0x120000u >> PM32_PAGER_SHIFT]=4;
    resident[0x12f800u >> PM32_PAGER_SHIFT]=1;
    resident[0x130000u >> PM32_PAGER_SHIFT]=6;
    resident[0x13f800u >> PM32_PAGER_SHIFT]=2;
    resident[0x140000u >> PM32_PAGER_SHIFT]=5;
    rt.resident_slots=resident;
    rt.dirty_slots=dirty;
#endif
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
    CHECK(pm32_discover(mem+ip,n,ip,ip,&graph));
    CHECK(next<CAP*4u&&pm32_emit_region(arena+next,CAP*4u-next,&graph,&scratch,&region));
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
static void native_check(void)
{
    arena=mmap(NULL,CAP*4u,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); CHECK(arena!=MAP_FAILED);
    CHECK(pm32_emit_trampoline(arena,CAP,&tramp));
    static const uint8_t loop[]={0xb9,5,0,0,0,0x31,0xc0,0x01,0xc8,0x49,0x75,0xfb,
        0x89,0x44,0xb3,0x10,0x8a,0x54,0xb3,0x10,0xb4,0x7f,0x0f,0xb6,0xfc,0xc3};
    reset(); uint32_t entry=compile(loop,sizeof(loop),BASE);regs[3]=0x120000;regs[6]=3;regs[4]=0x140000;wr32(regs[4],0xabcdef01);
    run(BASE,entry);
    CHECK(regs[0]==0x7f0fu&&regs[1]==0&&(regs[2]&255u)==15&&regs[7]==127&&regs[4]==0x140004);
    CHECK(rd32(0x12001c)==15&&rt.x.ip==0xabcdef01&&rt.x.budget==78&&rt.x.exit_kind==XLAT_EXIT_BRANCH);
    CHECK((resolve(&rt.x)&0x8d5u)==0x44u);
    /* CALL -> independently compiled B -> independently compiled return
     * continuation -> indirect miss. One native frame for the whole chain. */
    const uint32_t a=0x110000,b=0x112000; uint32_t rel=b-(a+5);
    uint8_t call[]={0xe8,(uint8_t)rel,(uint8_t)(rel>>8),(uint8_t)(rel>>16),(uint8_t)(rel>>24)};
    const uint8_t callee[]={0xb8,41,0,0,0,0xc3},cont[]={0x83,0xc0,1,0xff,0xe1};
    reset();entry=compile(call,sizeof(call),a);compile(callee,sizeof(callee),b);compile(cont,sizeof(cont),a+5);
    regs[1]=0xe0123456u;regs[4]=0x140000;run(a,entry);
    CHECK(regs[0]==42&&regs[4]==0x140000&&rd32(0x13fffc)==a+5&&rt.x.ip==regs[1]&&rt.x.budget==95);
    /* Grouped stack operations preserve order, flags, unaligned ESP and
     * instruction debit. A failed combined guard changes no guest state. */
    const uint8_t grouped[]={0x50,0x51,0x6a,0xff,0x5a,0x5b,0x5e,0xcc};
    reset();entry=compile(grouped,sizeof(grouped),BASE);
    const uint32_t stack_top=XLAT_PM32_PAGED?0x140013u:0x140003u;
    regs[0]=0x12345678;regs[1]=0x98765432;regs[4]=stack_top;
    rt.x.eflags=0x203;rt.x.lazy_cf=1;
    run(BASE,entry);
    CHECK(regs[2]==UINT32_MAX&&regs[3]==0x98765432&&regs[6]==0x12345678);
    CHECK(regs[4]==stack_top&&rt.x.ip==BASE+7&&rt.x.budget==94&&rt.x.eflags==0x203);
    const uint8_t push_pair[]={0x50,0x51,0xcc};
    reset();entry=compile(push_pair,sizeof(push_pair),BASE);
    regs[4]=0x130004;regs[0]=1;regs[1]=2;pages[0x12f000>>12]=1;
    wr32(0x130000,0xdeadbeef);wr32(0x12fffc,0xdeadbeef);run(BASE,entry);
    CHECK(regs[4]==0x130004&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    CHECK(rd32(0x130000)==0xdeadbeef&&rd32(0x12fffc)==0xdeadbeef);
    pages[0x12f000>>12]=0;run(BASE,entry);
#if XLAT_PM32_PAGED
    /* Both pages are resident in different slots. Resume on the first PUSH. */
    CHECK(regs[4]==0x130004&&rt.x.ip==BASE&&rt.x.budget==100&&rt.x.exit_kind==XLAT_EXIT_SIDE);
    CHECK(rd32(0x130000)==0xdeadbeef&&rd32(0x12fffc)==0xdeadbeef&&!dirty[0]&&!dirty[5]);
#else
    CHECK(regs[4]==0x12fffc&&rd32(0x130000)==1&&rd32(0x12fffc)==2&&rt.x.budget==98);
#endif
    /* A failed store refunds the remaining block, preserves previous
     * successful work and stops at the full EIP before the write. */
    const uint8_t write[]={0xb8,0x78,0x56,0x34,0x12,0x89,0x03,0x41,0xcc};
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
#if XLAT_PM32_PAGED
    CHECK(dirty[5] && !dirty[3]);
    const uint8_t read[]={0x8b,0x03,0xcc}; /* MOV EAX,[EBX] */
    reset();
    entry=compile(read,sizeof(read),BASE);
    regs[3]=0x130001u;
    wr32(regs[3],0x12345678u);
    run(BASE,entry);
    CHECK(regs[0]==0x12345678u && rt.x.ip==BASE+2 && !dirty[5]);

    uint8_t *mapping=&resident[regs[3] >> PM32_PAGER_SHIFT];
    rt.x.budget=100;
    *mapping=0;
    run(BASE,entry);
    CHECK(regs[0]==0x12345678u && rt.x.ip==BASE && rt.x.budget==100 &&
          rt.x.exit_kind==XLAT_EXIT_SIDE);
    *mapping=8;
    wr32(regs[3],0x78563412u);
    run(BASE,entry);
    CHECK(regs[0]==0x78563412u && rt.x.ip==BASE+2 && !dirty[7]);
#endif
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
        if(w!=32&&(op==2||op==3))continue;
        uint8_t p[4];unsigned n=0;if(w==16)p[n++]=0x66;
        p[n++]=op==8?(w==8?0x84:0x85):(uint8_t)(op*8+(w!=8));
        p[n++]=w==8?0xd4:0xd0; /* AH or EAX/AX, source DL or EDX/DX */
        p[n++]=0xcc;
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
    helper_check();compiler_check();
#if RUN_NATIVE
    native_check();
#else
    puts("PM32 ARM execution not run on this host");
#endif
    return 0;
}
