/* Exercise actual gfx.c against both local VRAM and EXT RPC mocks. */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/compat/frank/frank_gfx.h"
#include "../../src/compat/frank/pmapp_gfx.h"
static _Alignas(4) uint8_t ram[256*1024], original[sizeof ram];
static unsigned pal[256], enters, leaves, allocs, frees, fail_at, attempts;
static int sw,sh,sbpp;
static bool stopped, stuck;
static uint32_t now;
volatile uint32_t frank_video_frame_count;
const uint8_t font_8x16[4096]={0};
const uint8_t *frank_unicode_rows(uint32_t cp){(void)cp;return font_8x16;}
uint32_t frank_text_next_utf8(const char **s){return (unsigned char)*(*s)++;}
uint32_t time_us_32(void){return now;}
uint32_t arm_elf_yield(void){now+=100;if(!stuck)frank_video_frame_count=now/16000;return now;}
bool terminate_requested(void){return stopped;}
void *frank_gfx_psram_alloc(size_t n){if(++attempts==fail_at)return NULL;void *p=malloc(n);assert(p);++allocs;return p;}
void *arm_native_app_malloc(size_t n){return frank_gfx_psram_alloc(n);}
void arm_native_app_free(void *p){assert(p);++frees;free(p);}
uint8_t *frank_bios_gfx_buffer(size_t *n){*n=sizeof ram;return ram;}
bool frank_bios_gfx_enter(FrankGfxVideo *s,int w,int h,int bpp){(void)s;++enters;sw=w;sh=h;sbpp=bpp;return true;}
void frank_bios_gfx_leave(const FrankGfxVideo *s){(void)s;++leaves;assert(!memcmp(ram,original,sizeof ram));}
void frank_bios_gfx_page(unsigned n){(void)n;}
void frank_bios_gfx_palette(unsigned i,unsigned c){assert(i<256);pal[i]=c;}
unsigned frank_bios_gfx_palette_get(unsigned i){return pal[i];}
#ifndef MURM_EXT_HOST
void frank_bios_gfx_set_bands(const uint8_t *p){(void)p;}
#else
bool frank_bios_gfx_remote_read(size_t off,void *p,size_t n){assert(off<=sizeof ram&&n<=sizeof ram-off);memcpy(p,ram+off,n);return true;}
bool frank_bios_gfx_remote_write(size_t off,const void *p,size_t n){assert(off<=sizeof ram&&n<=sizeof ram-off);memcpy(ram+off,p,n);return true;}
unsigned frank_bios_gfx_remote_status(void){return stuck?0u:now%16000<1400;}
#endif
static void restored(void){assert(!frank_gfx_active()&&enters==leaves&&allocs==frees&&!memcmp(ram,original,sizeof ram));}
static unsigned planar_pixel(unsigned x,unsigned y,unsigned w)
{
    const uint8_t *p=ram+(size_t)y*w/2+4*(x/8);unsigned c=0;
    for(unsigned i=0;i<4;++i)c|=((p[i]>>(7-(x&7)))&1u)<<i;
    return c;
}
static int run(void *unused)
{
    (void)unused;pmapp_video v;int w,h;
    frank_gfx_app_size(&w,&h);assert(w==640&&h==480);
    assert(frank_gfx_app_mode(0,1,&v)==-1&&frank_gfx_app_mode(1,4,&v)==-1);
    assert(frank_gfx_app_mode(1,1,NULL)==-1);
    for(int mode=1;mode<=5;++mode){
        static const int depths[]={0,1,4,4,16,8};int b=depths[mode];
        assert(frank_gfx_app_mode(mode,b,&v)==0&&v.fb&&v.copies==1&&v.bpp==(unsigned)b);
        assert(v.width==(unsigned)((mode==1||mode==3)?640:320)&&v.height==(v.width==640?480u:240u));
        assert(v.pitch==v.width*v.bpp/8&&sw==(int)v.width&&sh==(int)v.height&&sbpp==(mode==2?8:b));
        frank_gfx_app_size(&w,&h);assert(w==sw&&h==sh);
        size_t n=v.pitch*v.height;for(size_t i=0;i<n;++i)assert(v.fb[i]==0);
        if(b==1){assert(pal[0]==0&&pal[1]==0xffffff);v.fb[0]=1;v.fb[n-1]=128;}
        else if(b==4){assert(pal[1]==255&&pal[8]==0xff0000&&pal[15]==0xffffff);v.fb[0]=0x21;v.fb[n-1]=0xf3;}
        else if(b==16){v.fb[0]=0;v.fb[1]=0x7c;v.fb[2]=31;v.fb[3]=0;v.fb[n-2]=0xe0;v.fb[n-1]=3;}
        else {assert(pal[3]==255&&pal[224]==0xff0000&&pal[255]==0xffffff);v.fb[0]=17;v.fb[n-1]=231;}
        uint8_t rgb[]={1,2,3};assert(frank_gfx_app_palette(0,1,rgb)==(b==16?-1:0));
        if(b!=16){assert(pal[0]==0x010203);assert(frank_gfx_app_palette(1<<b,1,rgb)==-1);assert(frank_gfx_app_palette(INT_MAX,INT_MAX,rgb)==-1);assert(frank_gfx_app_palette(0,1,NULL)==-1);}
        frank_gfx_app_wait();
        if(mode==1){assert(planar_pixel(0,0,640)==1&&planar_pixel(7,0,640)==0&&planar_pixel(639,479,640)==1);}
        if(mode==2){assert(ram[0]==1&&ram[1]==2&&ram[76798]==3&&ram[76799]==15);}
        if(mode==3){assert(planar_pixel(0,0,640)==1&&planar_pixel(1,0,640)==2&&planar_pixel(638,479,640)==3&&planar_pixel(639,479,640)==15);}
        if(mode==4){
#ifdef MURM_EXT_HOST
            assert(ram[0]==0&&ram[1]==0xf8&&ram[2]==31&&ram[3]==0&&ram[153598]==0xe0&&ram[153599]==7);
#else
            assert(ram[0]==31&&ram[1]==0&&ram[2]==0&&ram[3]==0x7c&&ram[153598]==0xe0&&ram[153599]==3);
#endif
        }
        if(mode==5){assert(ram[0]==17&&ram[76799]==231);}
        /* Poll-driven updates must publish without video_wait(). */
        v.fb[0]=0;if(b==16)v.fb[1]=0;now+=17000;frank_gfx_service();assert(ram[0]==0);
    }
    return 42; /* close on scope exit, including mode changes above */
}
static int failure(void *unused)
{
    (void)unused;pmapp_video v;
    for(unsigned n=1;n<=3;++n){fail_at=attempts+n;assert(frank_gfx_app_mode(3,4,&v)==-4&&!v.fb);restored();}fail_at=0;
    stuck=true;assert(frank_gfx_app_mode(2,4,&v)==-4);stuck=false;restored();return 0;
}
static int legacy(void *unused)
{
    (void)unused;
    void *(*open)(int,int,int)=(void *)frank_gfx_lookup("fk_gfx_open");
    void (*wait)(void)=(void *)frank_gfx_lookup("fk_gfx_vsync");
    assert(!open(320,240,4));uint8_t *p=open(640,480,4);assert(p);
    p[0]=0x12;wait();assert(planar_pixel(0,0,640)==1&&planar_pixel(1,0,640)==2);return 0;
}
int main(void)
{
    for(size_t i=0;i<sizeof ram;++i)ram[i]=(uint8_t)(i*13u+i/256u);
    memcpy(original,ram,sizeof ram);
    assert(frank_gfx_run(run,NULL)==42);restored();
    assert(frank_gfx_run(failure,NULL)==0);restored();
    assert(frank_gfx_run(legacy,NULL)==0);restored();
    puts("PicoMite APP graphics: OK");return 0;
}
