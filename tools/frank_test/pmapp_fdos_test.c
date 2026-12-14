/* Host regression of the real FDOS binding + portable APP runtime. DOS
 * operations and the ARM entry are mocked; no Thumb bytes execute here. */
#include "../../src/compat/frank/pmapp_fdos.h"
#include "../../src/compat/frank/pmapp_runtime.h"
#include "../../src/compat/frank/frank_stdio.h"
#include "../../src/compat/frank/frank_input.h"
#include "../../src/compat/frank/pmapp_gfx.h"
#include "../../src/compat/frank/pmapp_audio.h"
#include "../../src/compat/frank/frank_gfx.h"
#include <limits.h>
#include "../../src/misc.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <math.h>

static uint8_t image[84], data[10000], pattern[8193], received[8193];
static size_t data_size, live, scratch_live;
static bool exists, renamed, directory, bad_crc, missing_double, disk_full;
static unsigned closes, opened, entered, chunks, wrote_zero, break_seen, put_count;
static uint64_t clock_us;
static jmp_buf recovery;
static int status;
static char *args[]={"HELLO.APP","test",NULL};
static struct {bool used;bool app;unsigned mode;size_t pos;} handles[12];
static int output(int c){++put_count;return c;}
static int key(void *p){(void)p;return 0;}
static int brk(void){int r=break_seen;break_seen=0;return r;}
static int mdx,mdy,mwheel,mbuttons;
static bool gfx_scope, gfx_open;
static unsigned gfx_closes, video_waits;
static bool audio_open, audio_held;
static unsigned audio_stops;
static void sample_fill(int16_t *p,uint32_t n){(void)p;(void)n;}
int frank_pcm_app_start(void (*fill)(int16_t *,uint32_t))
{assert(fill==sample_fill&&!audio_open);audio_open=true;return 44100;}
void frank_pcm_app_stop(void){if(audio_open){++audio_stops;audio_open=audio_held=false;}}
void frank_pcm_app_lock(void){assert(audio_open);audio_held=true;}
void frank_pcm_app_unlock(void){assert(audio_open);audio_held=false;}
static uint8_t framebuffer[320*240];
static int mouse_delta(int *x,int *y,int *wheel,int *buttons)
{
    *x=mdx;*y=mdy;*wheel=mwheel;*buttons=mbuttons;
    int changed=mdx||mdy||mwheel||mbuttons;mdx=mdy=mwheel=0;return changed;
}
int frank_gfx_run(int (*body)(void *),void *ctx)
{
    assert(!gfx_scope&&!gfx_open);gfx_scope=true;int rc=body(ctx);
    if(gfx_open)++gfx_closes;
    gfx_scope=gfx_open=false;return rc;
}
int frank_gfx_app_mode(int mode,int depth,pmapp_video *v)
{
    assert(gfx_scope);if(mode!=5||depth!=8||!v)return -1;
    gfx_open=true;*v=(pmapp_video){framebuffer,320,240,320,8,1};return 0;
}
int frank_gfx_app_palette(int start,int count,const uint8_t *rgb)
{
    assert(gfx_open&&start==0&&count==1&&rgb[0]==1);return 0;
}
void frank_gfx_app_wait(void){assert(gfx_open);++video_waits;}
void frank_gfx_app_size(int *w,int *h){*w=gfx_open?320:640;*h=gfx_open?240:480;}
uintptr_t frank_stdio_lookup(const char *name){assert(!strcmp(name,"putchar"));return (uintptr_t)output;}
uintptr_t frank_input_lookup(const char *name){
    if(!strcmp(name,"fk_mouse"))return (uintptr_t)mouse_delta;
    return !strcmp(name,"fk_key_get")?(uintptr_t)key:(uintptr_t)brk;
}
uintptr_t frank_elf_lookup(const char *name){(void)name;return missing_double?0:(uintptr_t)1;}
int frank_stdio_run(int (*body)(void *),void *ctx,const char *p){assert(p==args[0]);return body(ctx);}
int frank_input_run(int (*body)(void *),void *ctx){return body(ctx);}
int frank_input_app_keys_raw(uint8_t p[8]){memset(p,0,8);p[2]=4;return 1;}
int frank_input_app_keys_held(int p[7]){memset(p,0,7*sizeof(*p));p[0]='a';return 1;}
int frank_input_app_gamepad(int n,int *x,int *y){if(x)*x=128;if(y)*y=128;return n==1?128:-1;}
int frank_input_app_gamepad_axes(int n,int p[6]){p[0]=p[1]=p[2]=p[3]=128;p[4]=p[5]=0;return n==1?128:-1;}
uint64_t time_us_64(void){return clock_us;}
void busy_wait_us_32(uint32_t n){assert(n<=50000);clock_us+=n;}
uint32_t clock_get_hz(int n){(void)n;return 504000000;}
int cmos_rtc_get_date(CmosRtcDate *d){*d=(CmosRtcDate){2026,12,13,20,0,0};return 0;}
int cmos_rtc_set_date(const CmosRtcDate *d){return d->mon==12?0:-1;}
bool terminate_requested(void){return false;}
size_t psram_usable_size(void){return 8u<<20;}
size_t arm_native_app_psram_largest(void){return 8u<<20;}
void *arm_native_app_psram_alloc(size_t n){void *p=malloc(n);assert(p);++live;return p;}
void arm_native_app_free(void *p){assert(p&&live&&!audio_open);--live;free(p);}
void *arm_native_dos_alloc_low(size_t n){assert(n==FRANK_IO_CHUNK);++scratch_live;return malloc(n);}
void arm_native_dos_free_low(void *p){assert(scratch_live);--scratch_live;free(p);}
static bool file_name(const char *p){return !strcmp(p,renamed?"C:\\TEST\\FT_DIR\\two.txt":"C:\\TEST\\FT_DIR\\one.txt");}
int frank_fd_resolve(void *scratch,const char *p,char out[FRANK_PATH_MAX])
{
    assert(scratch);
    if (!strcmp(p,".")){strcpy(out,"C:\\TEST");return FRANK_ATTR_DIR;}
    if ((!strcmp(p,"C:\\TEST\\FT_DIR")||!strcmp(p,"C:\\TEST\\FT_DIR\\.")) && directory){strcpy(out,"C:\\TEST\\FT_DIR");return FRANK_ATTR_DIR;}
    if (file_name(p)&&exists){strcpy(out,p);return 0;}
    return -3;
}
int frank_fd_open_app(void *scratch,const char *p,unsigned m)
{
    assert(scratch);bool app=!strcmp(p,"HELLO.APP");
    if (!app && (!file_name(p)||(!exists && !(m&12u)))) return -2;
    if (!app && (m&12u)){exists=true;if (!(m&8u))data_size=0;}
    for (unsigned i=0;i<12;++i) if (!handles[i].used){
        handles[i].used=true;handles[i].app=app;handles[i].mode=m;handles[i].pos=0;
        ++opened;return (int)i+5;
    }
    return -4;
}
static unsigned idx(int h){assert(h>=5&&h<17&&handles[h-5].used);return (unsigned)h-5;}
int frank_fd_close(int h){handles[idx(h)].used=false;++closes;return 0;}
int frank_fd_commit(int h){(void)idx(h);return 0;}
long frank_fd_seek(int h,long off,int whence)
{
    unsigned i=idx(h);long base=whence==SEEK_SET?0:whence==SEEK_CUR?(long)handles[i].pos:
        handles[i].app?(long)sizeof image:(long)data_size;
    if (off+base<0)return -25;
    return (long)(handles[i].pos=(size_t)(off+base));
}
long frank_fd_read(void *scratch,int h,void *p,size_t n)
{
    assert(scratch&&n<=FRANK_IO_CHUNK);unsigned i=idx(h);assert(handles[i].mode&1);
    size_t end=handles[i].app?sizeof image:data_size,off=handles[i].pos;
    if (off>=end)return 0;
    if (n>end-off)n=end-off;
    memcpy(p,(handles[i].app?image:data)+off,n);handles[i].pos+=n;
    if (!handles[i].app)++chunks;
    return (long)n;
}
long frank_fd_write(void *scratch,int h,const void *p,size_t n)
{
    assert(scratch&&n<=FRANK_IO_CHUNK);unsigned i=idx(h);assert(!handles[i].app&&(handles[i].mode&2));
    size_t off=handles[i].pos;assert(off<=sizeof data&&n<=sizeof data-off);
    if (!n){if(disk_full&&off>data_size)return 0;if(off>data_size)memset(data+data_size,0,off-data_size);data_size=off;++wrote_zero;return 0;}
    memcpy(data+off,p,n);handles[i].pos+=n;if (handles[i].pos>data_size)data_size=handles[i].pos;
    ++chunks;return (long)n;
}
int frank_fd_remove(void *scratch,const char *p){assert(scratch);if (!file_name(p)||!exists)return -2;exists=false;return 0;}
int frank_fd_rename(void *scratch,const char *a,const char *b){assert(scratch);if(!exists||!file_name(a)||strcmp(b,"C:\\TEST\\FT_DIR\\two.txt"))return -2;renamed=true;return 0;}
int frank_fd_mkdir(void *scratch,const char *p){assert(scratch);assert(!strcmp(p,"C:\\TEST\\FT_DIR"));directory=true;return 0;}
int frank_fd_stat(void *scratch,const char *p,FrankFileInfo *out)
{
    char canon[FRANK_PATH_MAX];int rc=frank_fd_resolve(scratch,p,canon);if(rc<0)return rc;
    *out=(FrankFileInfo){.attr=(uint8_t)rc,.size=(uint32_t)data_size,.date=(46u<<9)|(12u<<5)|13u,.time=20u<<11};return 0;
}
int frank_fd_find(void *scratch,const char *dir,uint8_t state[FRANK_DTA_SIZE],FrankFileInfo *out)
{
    assert(scratch);if(dir){assert(!strcmp(dir,"C:\\TEST\\FT_DIR"));state[0]=0;}
    memset(out,0,sizeof *out);
    switch(state[0]++){
    case 0:strcpy(out->name,".");break;
    case 1:strcpy(out->name,"..");break;
    case 2:if(!exists)return -18;strcpy(out->name,renamed?"TWO.TXT":"ONE.TXT");out->size=(uint32_t)data_size;return 0;
    default:return -18;
    }out->attr=FRANK_ATTR_DIR;return 0;
}
_Noreturn void pmapp_leave(int code){status=code;longjmp(recovery,1);}
int pmapp_enter(int (*entry)(pmapp_start *),pmapp_start *s,void *top,void *limit)
{
    (void)entry;(void)top;(void)limit;++entered;
    const struct pmapp_services *v=s->svc;
    assert(s->argc==2 && s->argv==args && s->heap_size>(4u<<20));
    assert(v->version==1&&v->cpu_hz()==504000000&&v->psram_size()==(8u<<20));
    v->delay_us(123456);assert(v->micros()==clock_us);
    int date[6];v->datetime(date);assert(date[0]==2026&&date[1]==12&&v->datetime_set(date)==0);
    double a,b;assert(((double (*)(double,double))v->doubles[2])(2,9)==7);
    ((void (*)(double,double *,double *))v->doubles[42])(0,&a,&b);assert(a==0&&b==1);
    unsigned pc=put_count;v->con_puts("x");v->con_screen(0);v->con_putc('y');v->con_screen(1);assert(put_count==pc+1);
    assert(v->con_getc()==-1);break_seen=1;assert(v->poll()==1&&v->poll()==1&&v->break_take()==1&&v->poll()==0);
    uint8_t raw[8];int held[7],axes[6],lx,ly;
    assert(v->keys_raw(raw)==1&&raw[2]==4);
    assert(v->keys_held(held)==1&&held[0]=='a');
    assert(v->gamepad(1,&lx,&ly)==128&&lx==128&&ly==128);
    assert(v->gamepad_axes(1,axes)==128&&axes[3]==128&&axes[4]==0);
    assert(v->gamepad(3,NULL,NULL)==-1);
    assert(gfx_scope&&!gfx_open);int m[4];
    assert(v->mouse(m)==0&&m[0]==0&&m[1]==0&&m[2]==0&&m[3]==0);
    v->mouse_set(600,400);mdx=10;mdy=-5;mwheel=2;mbuttons=1;
    assert(v->mouse(m)==1&&m[0]==610&&m[1]==395&&m[2]==1&&m[3]==2);
    pmapp_video screen;assert(v->video_mode(5,8,&screen)==0&&screen.fb==framebuffer);
    mdx=INT_MAX;mdy=INT_MAX;mwheel=INT_MAX;
    assert(v->mouse(m)==1&&m[0]==319&&m[1]==239&&m[3]==INT_MAX);
    v->mouse_set(-10,10);mdx=-10;mdy=-20;mwheel=-5;mbuttons=0;
    assert(v->mouse(m)==1&&m[0]==0&&m[1]==0&&m[2]==0&&m[3]==INT_MAX-5);
    uint8_t rgb[3]={1,2,3};assert(v->video_palette(0,1,rgb)==0);v->video_wait();
    assert(gfx_open); /* cleanup after leave(), not before */
    assert(v->audio_start(sample_fill)==44100&&audio_open);
    v->audio_lock();assert(audio_held);v->audio_unlock();assert(!audio_held);
    assert(v->dir_make("FT_DIR")==0);assert(v->dir_change("FT_DIR")==0);
    char cwd[64];assert(v->dir_current(cwd,sizeof cwd)==0&&!strcmp(cwd,"C:/TEST/FT_DIR"));
    assert(v->file_open("one.txt",1)==-4);assert(v->file_open("one.txt",2)==-4);
    assert(v->file_open("one.txt",4)==-19);
    int h=v->file_open("one.txt",7);assert(h==0);
    for(unsigned i=0;i<sizeof pattern;++i)pattern[i]=(uint8_t)i;
    assert(v->file_write(h,pattern,sizeof pattern)==sizeof pattern&&v->file_size(h)==sizeof pattern);
    assert(v->file_tell(h)==sizeof pattern&&v->file_seek(h,0)==0);
    assert(v->file_read(h,received,sizeof received)==sizeof received&&!memcmp(received,pattern,sizeof pattern));
    assert(chunks>=6);assert(v->file_seek(h,100)==0);
    unsigned z=wrote_zero;assert(v->file_write(h,NULL,0)==0&&wrote_zero==z&&v->file_size(h)==sizeof pattern);
    assert(v->file_truncate(h)==0&&v->file_size(h)==100&&v->file_tell(h)==100);
    disk_full=true;assert(v->file_seek(h,200)==-7&&v->file_size(h)==100);disk_full=false;
    assert(v->file_seek(h,200)==0&&v->file_size(h)==200&&v->file_sync(h)==0);
    assert(v->file_close(h)==0&&v->file_close(h)==-9);
    h=v->file_open("one.txt",10);assert(h==0&&v->file_tell(h)==200);
    assert(v->file_seek(h,0)==0&&v->file_write(h,"X",1)==1&&v->file_size(h)==201);
    assert(v->file_close(h)==0);h=v->file_open("one.txt",1);assert(v->file_seek(h,9999)==0&&v->file_tell(h)==201);assert(v->file_close(h)==0);
    pmapp_stat st;assert(v->file_stat("one.txt",&st)==0&&st.size==201&&st.year==2026&&!st.is_dir);
    assert(v->file_rename("one.txt","two.txt")==0&&v->file_open("one.txt",1)==-4);
    int d=v->dir_open(".");assert(d==0);pmapp_dirent de;assert(v->dir_read(d,&de)==1&&!strcmp(de.name,"two.txt"));assert(v->dir_read(d,&de)==0&&v->dir_close(d)==0);
    assert(v->file_remove("two.txt")==0&&v->file_open("two.txt",1)==-4);
    h=v->file_open("two.txt",6);assert(h==0&&v->file_write(h,"ok",2)==2&&v->file_close(h)==0);
    h=v->file_open("two.txt",2);assert(h==0&&v->file_size(h)==2&&v->file_close(h)==0);
    for(unsigned i=0;i<8;++i)assert(v->file_open("two.txt",1)==(int)i);
    assert(v->file_open("two.txt",1)==-18); /* intentionally leave 8 handles open */
    assert(v->alloc(32));assert(v->alloc(32768)); /* runtime cleanup */
    int code=0;assert(pmapp_fdos_run(2,args,&code)==PMAPP_UNSUPPORTED);
    if(setjmp(recovery))return status;
    v->leave(42);return -1;
}
/* Simulate '.' resolution in the APP's virtual CWD for the directory test. */
static void build(void)
{
    memset(image,0,sizeof image);memcpy(image,"PICOIMG",8);
    pmapp_w16(image+8,1);pmapp_w16(image+10,1);image[12]=1;image[13]=1;
    pmapp_w16(image+14,0x2350);pmapp_w32(image+16,0x11000000);pmapp_w32(image+20,16);
    pmapp_w32(image+24,16);pmapp_w32(image+28,1);pmapp_w32(image+36,32);pmapp_w32(image+40,1);image[63]=3;
    pmapp_w32(image+68,0x11000000);pmapp_w32(image+80,4);
    pmapp_w32(image+44,pmapp_crc(0,image+64,sizeof image-64));
    if(bad_crc)image[64]^=1;
}
static void reset(void){assert(!live&&!scratch_live&&opened==closes&&!audio_open&&!audio_held);exists=renamed=directory=false;data_size=0;entered=chunks=wrote_zero=0;}
static int native_body(void *opaque)
{
    (void)opaque;
    assert(!scratch_live);
    const struct pmapp_services *v=pmapp_fdos_native_api();
    assert(v && v==pmapp_fdos_native_api() && scratch_live==1);
    assert(v->version==1 && v->size==sizeof(*v));
    assert(!v->leave && !v->alloc && !v->release && !v->pin_setup && !v->net_join);
    assert(v->doubles && v->doubles[DOS_PICOMITE_DOUBLE___aeabi_dadd] &&
           v->doubles[DOS_PICOMITE_DOUBLE_sincos]);
    assert(v->dir_make("FT_DIR")==0 && v->dir_change("FT_DIR")==0);
    int h=v->file_open("one.txt",DOS_PICOMITE_O_READ|DOS_PICOMITE_O_WRITE|DOS_PICOMITE_O_CREATE);
    assert(h==0 && v->file_write(h,"native",6)==6);
    assert(v->audio_start(sample_fill)==44100 && audio_open);
    /* Leave file open; native scope owns the handle and scratch. */
    return 17;
}
int main(void)
{
    int code=-1;build();reset();assert(pmapp_fdos_run(2,args,&code)==PMAPP_OK&&code==42&&entered==1);reset();
    bad_crc=true;build();assert(pmapp_fdos_run(2,args,&code)==PMAPP_CRC&&!entered);reset();
    bad_crc=false;missing_double=true;build();assert(pmapp_fdos_run(2,args,&code)==PMAPP_UNSUPPORTED&&!entered);reset();
    missing_double=false;assert(pmapp_fdos_run(2,args,&code)==PMAPP_OK&&code==42&&entered==1);reset();
    assert(!gfx_scope&&!gfx_open&&gfx_closes==2&&video_waits==2);
    assert(audio_stops==2);
    assert(!pmapp_fdos_native_api());
    assert(pmapp_fdos_native_run(native_body,NULL)==17);
    assert(!pmapp_fdos_native_api());reset();
    assert(pmapp_fdos_native_run(native_body,NULL)==17);reset();
    assert(audio_stops==4);
    puts("APP FDOS and native PicoMite services: OK");return 0;
}
