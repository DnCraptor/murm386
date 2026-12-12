/* Mock the raw VRAM RPC, including the order of writes and page switches. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "../../src/compat/frank/gfx.c"
static uint8_t remote[2*FRANK_GFX_BYTES], original[sizeof remote];
static unsigned allocs,frees,attempt,fail_at,writes,bytes,page,enters,leaves;
static uint32_t now;
static bool stopped,stuck,allow_enter=true;
volatile uint32_t frank_video_frame_count;
const uint8_t font_8x16[4096]={0};
uint32_t time_us_32(void){return now;}
uint32_t arm_elf_yield(void){now+=100;frank_video_frame_count=now/16000;frank_gfx_service();return now;}
bool terminate_requested(void){return stopped;}
void *frank_gfx_psram_alloc(size_t n){if(++attempt==fail_at)return NULL;++allocs;return malloc(n);}
void arm_native_app_free(void *p){++frees;free(p);}
uint8_t *frank_bios_gfx_buffer(size_t *n){*n=256*1024;return NULL;}
bool frank_bios_gfx_enter(FrankGfxVideo *s,int w,int h,int bpp){(void)s;(void)w;(void)h;(void)bpp;if(!allow_enter)return false;++enters;page=0;return true;}
void frank_bios_gfx_leave(const FrankGfxVideo *s){(void)s;++leaves;assert(!memcmp(remote,original,sizeof remote));}
void frank_bios_gfx_page(unsigned n){assert(n<=1);assert(!memcmp(remote+n*FRANK_GFX_BYTES,active->stage[n],FRANK_GFX_BYTES));page=n;}
void frank_bios_gfx_palette(unsigned i,unsigned c){(void)i;(void)c;}
unsigned frank_bios_gfx_palette_get(unsigned i){(void)i;return 0;}
bool frank_bios_gfx_remote_read(unsigned i,void *dst){assert(i<2);memcpy(dst,remote+i*FRANK_GFX_BYTES,FRANK_GFX_BYTES);return true;}
bool frank_bios_gfx_remote_write(unsigned i,size_t off,const void *p,size_t n){assert(i<2 && off+n<=FRANK_GFX_BYTES);memcpy(remote+i*FRANK_GFX_BYTES+off,p,n);++writes;bytes+=(unsigned)n;return true;}
unsigned frank_bios_gfx_remote_status(void){return stuck?0u:(now%16000<1400);}
uint32_t frank_text_next_utf8(const char **s){return (unsigned char)*(*s)++;}
uint8_t frank_text_glyph(unsigned c,unsigned cp){(void)cp;return (uint8_t)c;}
static void service(void){now+=17000;frank_gfx_service();}
static int nested(void *unused){(void)unused;assert(!fk_gfx_open(320,240,8));service();return 1;}
static int body(void *unused){
    (void)unused;FrankGfxInfo i;
    for(unsigned j=1;j<=3;++j){fail_at=attempt+j;assert(!fk_gfx_open(320,240,8));assert(allocs==frees && !memcmp(remote,original,sizeof remote));}fail_at=0;
    allow_enter=false;assert(!fk_gfx_open(320,240,8));allow_enter=true;assert(allocs==frees);
    uint8_t *a=fk_gfx_open(320,240,8);assert(a && fk_gfx_info(&i) && i.psram && !i.doubled && i.fb==a);
    unsigned w=writes,b=bytes;service();assert(w==writes);
    a[321]=42;a[640]=8;a[FRANK_GFX_BYTES-1]=11;
    service();assert(writes==w+2 && bytes==b+3*320 && remote[321]==42 && remote[640]==8 && remote[FRANK_GFX_BYTES-1]==11);
    w=writes;service();assert(writes==w);
    a[42]=33;fk_gfx_vsync();assert(remote[42]==33);
    a[43]=99;w=writes;assert(frank_gfx_run(nested,NULL)==1 && writes==w);service();assert(remote[43]==99);
    for(unsigned j=1;j<=3;++j){fail_at=attempt+j;assert(!fk_gfx_double() && fk_gfx_buffer()==a);assert(allocs-frees==3);}fail_at=0;
    uint8_t *h=fk_gfx_double();assert(h && h!=a && !memcmp(a,h,FRANK_GFX_BYTES) && page==0 && fk_gfx_info(&i) && i.doubled);
    fk_gfx_clear(22);w=writes;service();fk_gfx_vsync();assert(writes==w && page==0);
    assert(fk_gfx_flip()==a && page==1 && remote[FRANK_GFX_BYTES]==22);
    a[100]=7;assert(fk_gfx_flip()==h && page==0 && remote[100]==7);
    w=writes;assert(fk_gfx_flip()==a && page==1 && writes==w);
    return 42;
}
static int timeout_body(void *unused){(void)unused;stuck=true;assert(!fk_gfx_open(320,240,8));stuck=false;return 0;}
int main(void){
    for(size_t j=0;j<sizeof remote;++j)remote[j]=(uint8_t)(j*11u+j/256);
    memcpy(original,remote,sizeof remote);
    assert(frank_gfx_run(body,NULL)==42 && !frank_gfx_active() && allocs==frees && enters==leaves);
    assert(frank_gfx_run(timeout_body,NULL)==0 && allocs==frees && enters==leaves);
    assert(!memcmp(remote,original,sizeof remote));puts("Frank EXT gfx mock OK");
}
