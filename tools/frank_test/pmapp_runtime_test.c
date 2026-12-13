/* Host test of the runtime and service lifecycle. The ARM stack switch is
 * assembled separately; this test never executes untrusted Thumb bytes. */
#include "../../src/compat/frank/pmapp_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <setjmp.h>

static uint8_t file[128];
static size_t length;
static _Alignas(65536) uint8_t pool[256*1024];
static size_t cursor;
static void *blocks[128];
static unsigned live, calls, fail_at, entered, stopped, looked;
static int fail_sram, fail_double, use_leave;
static jmp_buf recovery;
static int leave_status;
static pmapp_host host;
static char *args[]={"HELLO.APP","test",NULL};

static int rd(void *ctx,uint32_t off,void *dst,size_t n)
{
    (void)ctx;
    if (off>length || n>length-off) return -1;
    memcpy(dst,file+off,n);return 0;
}
static void *a(void *ctx,enum pmapp_memory mem,size_t n)
{
    (void)ctx;
    if (++calls==fail_at || (fail_sram && mem==PMAPP_SRAM)) return NULL;
    if (n>sizeof(pool)-cursor) return NULL;
    void *p=pool+cursor;cursor=(cursor+n+7)&~(size_t)7;
    assert(live<128);blocks[live++]=p;return p;
}
static void f(void *ctx,void *p)
{
    (void)ctx;
    unsigned i=0;while(i<live && blocks[i]!=p) ++i;
    assert(i<live);blocks[i]=blocks[--live];
}
static uintptr_t lookup(void *ctx,const char *name)
{
    (void)ctx;
    if (looked==0) assert(!strcmp(name,"__aeabi_dadd"));
    if (looked==2) assert(!strcmp(name,"__aeabi_drsub"));
    if (looked==42) assert(!strcmp(name,"sincos"));
    ++looked;
    return fail_double && looked==3 ? 0 : (uintptr_t)1;
}
static void putc_(int c){(void)c;}
static void puts_(const char *s){(void)s;}
static int getc_(void){return -1;}
static uint64_t micros_(void){return 123;}
static void delay_(uint32_t n){(void)n;}
static void date_(int t[6]){memset(t,0,6*sizeof(int));}
static int poll_(void){return 0;}
static uint32_t hz_(void){return 504000000u;}
static uint32_t ps_(void){return 8u<<20;}
static void stop_(void){++stopped;}
_Noreturn void pmapp_leave(int code){leave_status=code;longjmp(recovery,1);}
int pmapp_enter(int (*entry)(pmapp_start *),pmapp_start *s,void *top,void *limit)
{
    ++entered;
    assert(((uintptr_t)entry&1u)==1u);
    assert(((uintptr_t)top&7u)==0 && (uintptr_t)top>(uintptr_t)limit);
    assert(s->argc==2 && s->argv==args && s->heap_size>=32 && !s->heap2 && !s->basic);
    assert(s->svc->version==1 && s->svc->size==sizeof(*s->svc));
    assert(s->svc->micros()==123 && s->svc->cpu_hz()==504000000u);
    assert(s->svc->doubles[42] && s->svc->net_poll()==0 && s->svc->file_open("x",1)<0);
    uint8_t *p=s->svc->alloc(16);assert(p);
    for(unsigned i=0;i<16;++i)assert(!p[i]);
    s->svc->release(p);s->svc->release(p);
    assert(s->svc->alloc(16)); /* intentionally leaked: runtime frees it */
    int nested_code=0;
    assert(pmapp_run(&host,rd,NULL,(uint32_t)length,256,2,args,&nested_code)==PMAPP_UNSUPPORTED);
    if (setjmp(recovery)) return leave_status;
    if(use_leave)s->svc->leave(42);
    return 3;
}
static void build(int version)
{
    memset(file,0,sizeof file);memcpy(file,"PICOIMG",8);
    pmapp_w16(file+8,version);pmapp_w16(file+10,1);file[12]=1;file[13]=1;
    pmapp_w16(file+14,0x2350);pmapp_w32(file+16,0x11000000u);
    pmapp_w32(file+20,16);pmapp_w32(file+24,16);pmapp_w32(file+28,1);
    pmapp_w32(file+36,32);pmapp_w32(file+40,version==2?2:1);file[63]=3;
    unsigned image=64;
    if(version==2){
        pmapp_w32(file+64,0x20000000);pmapp_w32(file+68,8);pmapp_w32(file+72,4);
        pmapp_w32(file+76,4);file[80]=2;image+=20;
        pmapp_w32(file+image+4,0x20000000);pmapp_w32(file+image+8,0x11000000);
        pmapp_w32(file+image+16,4);pmapp_w32(file+image+20,8);length=image+24;
    }else{
        pmapp_w32(file+image+4,0x11000000);pmapp_w32(file+image+16,4);length=image+20;
    }
    pmapp_w32(file+44,pmapp_crc(0,file+image,length-image));
}
static void reset(void){assert(!live);cursor=calls=fail_at=entered=stopped=looked=0;fail_sram=fail_double=use_leave=0;}
static pmapp_result run(int *code){return pmapp_run(&host,rd,NULL,(uint32_t)length,256,2,args,code);}
int main(void)
{
    host=(pmapp_host){.alloc=a,.free=f,.lookup_double=lookup,.services={
        .con_putc=putc_,.con_puts=puts_,.con_getc=getc_,.micros=micros_,.delay_us=delay_,
        .datetime=date_,.poll=poll_,.cpu_hz=hz_,.break_take=poll_,.psram_size=ps_,.audio_stop=stop_}};
    int code=-99;
    build(1);reset();assert(run(&code)==PMAPP_OK && code==3 && entered==1 && stopped==1 && !live && looked==43);
    reset();use_leave=1;assert(run(&code)==PMAPP_OK && code==42 && !live);
    reset();fail_sram=1;assert(run(&code)==PMAPP_OK && !live);
    reset();fail_at=2;assert(run(&code)==PMAPP_MEMORY && !entered && !live);
    reset();fail_double=1;assert(run(&code)==PMAPP_UNSUPPORTED && !calls && !entered);
    reset();file[64]^=1;assert(run(&code)==PMAPP_CRC && !entered && !live);file[64]^=1;
    build(2);reset();assert(run(&code)==PMAPP_OK && !live && entered==1);
    reset();fail_sram=1;assert(run(&code)==PMAPP_MEMORY && !live && !entered);
    reset();fail_at=3;assert(run(&code)==PMAPP_MEMORY && !live && !entered);
    puts("APP runtime: OK");return 0;
}
