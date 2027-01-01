/* PicoMite APP services on top of the existing FDOS native process APIs.
 * The APP service table uses FatFs result numbers, not DOS error numbers.
 * Do not call the firmware's FatFs directly: DOS owns the disk and JFT. */
#include "pmapp_fdos.h"
#include "pmapp_runtime.h"
#include "frank_stdio.h"
#include "frank_input.h"
#include "frank_gfx.h"
#include "pmapp_gfx.h"
#include "pmapp_audio.h"
#include "exports.h"
#include "../../misc.h"
#ifdef PMAPP_FDOS_HOST_TEST
/* The regression links the actual runtime with a simulated FDOS disk and
 * timer/clock functions; the Pico SDK is not required on the host. */
extern uint64_t time_us_64(void);
extern void busy_wait_us_32(uint32_t);
enum {clk_sys};
extern uint32_t clock_get_hz(int);
#else
#include <pico/time.h>
#include <hardware/clocks.h>
#endif
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>

extern void *arm_native_dos_alloc_low(size_t);
extern void arm_native_dos_free_low(void *);
extern void *arm_native_app_psram_alloc(size_t);
extern size_t arm_native_app_psram_largest(void);
extern void arm_native_app_free(void *);
extern size_t psram_usable_size(void);
extern bool terminate_requested(void);

#define FILES 8u
#define DIRS 4u
#define SRAM_BLOCKS 67u /* runtime: 64 service blocks + stack, area and v2 SRAM */
#define KEEP_PSRAM (512u*1024u)
#define READ_BIT 1u
#define WRITE_BIT 2u
#define CREATE_BIT 4u
#define APPEND_BIT 8u

typedef struct { int dos; unsigned mode; bool used; } AppFile;
typedef struct {
    uint8_t dta[FRANK_DTA_SIZE];
    FrankFileInfo info;
    bool used, pending, done;
} AppDir;
typedef struct {
    void *scratch;
    AppFile file[FILES];
    AppDir dir[DIRS];
    void *sram[SRAM_BLOCKS];
    char cwd[FRANK_PATH_MAX];
    const char *error;
    bool console, interrupted, mouse_seen;
    int mx,my,mwheel;
    int image_fd, argc, *exit_code;
    char **argv;
    pmapp_result result;
    struct pmapp_services *native_api; /* NULL for a real APP image */
    const void **native_doubles;
} AppFDOS;
static AppFDOS *active;

/* DOS error.h -> PicoMite SDK's negative FatFs FRESULT. No direct passthrough
 * (in particular DOS -2 is FR_NO_FILE -4). */
static int fail(int fr, const char *message)
{
    active->error=message;
    return -fr;
}
static int dos_error(int rc)
{
    if (rc>=0) return rc;
    switch (rc) {
    case -2: return fail(4,"file not found");
    case -3: return fail(5,"path not found");
    case -4: return fail(18,"too many open files");
    case -5: case -16: case -28: return fail(7,"access denied or disk full");
    case -6: return fail(9,"invalid handle");
    case -8: return fail(17,"not enough memory");
    case -15: return fail(11,"invalid drive");
    case -19: return fail(10,"write protected");
    case -80: return fail(8,"file exists");
    case -12: case -25: case -0x57: return fail(19,"invalid argument or seek");
    default: return fail(1,"DOS I/O error");
    }
}
static const char *io_error(void) { return active->error ? active->error : ""; }
static bool sep(char c) { return c=='/' || c=='\\'; }
static int path_of(const char *name, char out[FRANK_PATH_MAX])
{
    if (!name || !*name) return fail(6,"empty path");
    /* Drive-qualified names use DOS drive letters, not Frank's SD aliases.
     * A root-relative name stays on the APP's current drive. */
    size_t n=strlen(name), prefix=0;
    if (name[1]!=':') prefix=sep(name[0]) ? 2u : strlen(active->cwd);
    bool slash=prefix>2 && !sep(active->cwd[prefix-1]);
    if (prefix+(unsigned)slash>=FRANK_PATH_MAX || n>=FRANK_PATH_MAX-prefix-(unsigned)slash)
        return fail(6,"path too long");
    memcpy(out,active->cwd,prefix);
    if (slash) out[prefix++]='\\';
    memcpy(out+prefix,name,n+1);
    return 0;
}
static int resolve_dir(const char *name,char canon[FRANK_PATH_MAX])
{
    char path[FRANK_PATH_MAX];
    int rc=path_of(name,path);
    if (rc<0) return rc;
    rc=frank_fd_resolve(active->scratch,path,canon);
    if (rc<0) return dos_error(rc);
    if (!(rc&FRANK_ATTR_DIR)) return fail(5,"not a directory");
    return 0;
}
static AppFile *file_at(int h)
{
    return (unsigned)h<FILES && active->file[h].used ? &active->file[h] : NULL;
}
static int invalid_handle(void) { return fail(9,"invalid handle"); }
static int file_open(const char *name,int mode)
{
    unsigned m=(unsigned)mode;
    if ((m&~15u) || !(m&3u) || ((m&(CREATE_BIT|APPEND_BIT)) && !(m&WRITE_BIT)))
        return fail(19,"invalid open mode");
    unsigned i=0;
    while (i<FILES && active->file[i].used) ++i;
    if (i==FILES) return fail(18,"too many open files");
    char path[FRANK_PATH_MAX];
    int rc=path_of(name,path);
    if (rc<0) return rc;
    int h=frank_fd_open_app(active->scratch,path,m);
    if (h<0) return dos_error(h);
    if (m&APPEND_BIT) {
        long pos=frank_fd_seek(h,0,SEEK_END);
        if (pos<0) { frank_fd_close(h);return dos_error((int)pos); }
    }
    active->file[i]=(AppFile){h,m,true};
    return (int)i;
}
static int file_close(int h)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    int rc=frank_fd_close(f->dos);
    /* Keep failed closes tracked so cleanup can retry. */
    if (rc>=0) f->used=false;
    return dos_error(rc);
}
static int32_t file_read(int h,void *buf,uint32_t n)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    if (!(f->mode&READ_BIT)) return fail(7,"not open for reading");
    if (n>INT32_MAX || (!buf && n)) return fail(19,"invalid read size");
    uint32_t done=0;
    while (done<n) {
        uint32_t chunk=n-done;
        if (chunk>FRANK_IO_CHUNK) chunk=FRANK_IO_CHUNK;
        long rc=frank_fd_read(active->scratch,f->dos,(uint8_t *)buf+done,chunk);
        if (rc<0) return dos_error((int)rc);
        if ((unsigned long)rc>chunk) return fail(1,"invalid DOS read count");
        done+=(uint32_t)rc;
        if ((uint32_t)rc<chunk || terminate_requested()) break;
    }
    return (int32_t)done;
}
static int32_t file_write(int h,const void *buf,uint32_t n)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    if (!(f->mode&WRITE_BIT)) return fail(7,"not open for writing");
    if (n>INT32_MAX || (!buf && n)) return fail(19,"invalid write size");
    if (n && (f->mode&APPEND_BIT)) {
        long pos=frank_fd_seek(f->dos,0,SEEK_END);
        if (pos<0) return dos_error((int)pos);
    }
    /* DOS zero-byte writes truncate/extend. APP zero-byte writes must not. */
    uint32_t done=0;
    while (done<n) {
        uint32_t chunk=n-done;
        if (chunk>FRANK_IO_CHUNK) chunk=FRANK_IO_CHUNK;
        long rc=frank_fd_write(active->scratch,f->dos,(const uint8_t *)buf+done,chunk);
        if (rc<0) return dos_error((int)rc);
        if ((unsigned long)rc>chunk) return fail(1,"invalid DOS write count");
        done+=(uint32_t)rc;
        if ((uint32_t)rc<chunk || terminate_requested()) break;
    }
    return (int32_t)done;
}
static long file_size_dos(int h)
{
    long pos=frank_fd_seek(h,0,SEEK_CUR);
    if (pos<0) return pos;
    long size=frank_fd_seek(h,0,SEEK_END);
    long restored=frank_fd_seek(h,pos,SEEK_SET);
    return size<0 ? size : restored<0 ? restored : size;
}
static int32_t file_size(int h)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    long n=file_size_dos(f->dos);
    return n<0 ? dos_error((int)n) : (int32_t)n;
}
static int32_t file_tell(int h)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    long n=frank_fd_seek(f->dos,0,SEEK_CUR);
    return n<0 ? dos_error((int)n) : (int32_t)n;
}
static int file_seek(int h,uint32_t pos)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    if (pos>INT32_MAX) return fail(19,"seek beyond FDOS file range");
    long end=file_size_dos(f->dos);
    if (end<0) return dos_error((int)end);
    if (pos>(uint32_t)end && !(f->mode&WRITE_BIT)) pos=(uint32_t)end;
    long rc=frank_fd_seek(f->dos,(long)pos,SEEK_SET);
    if (rc<0) return dos_error((int)rc);
    if (pos>(uint32_t)end) {
        const uint8_t dummy=0;
        rc=frank_fd_write(active->scratch,f->dos,&dummy,0);
        if (rc<0) return dos_error((int)rc);
        /* rwblock may return zero even when extension ran out of clusters. */
        long actual=file_size_dos(f->dos);
        if (actual<0) return dos_error((int)actual);
        if ((uint32_t)actual!=pos) return fail(7,"file extension failed");
    }
    return 0;
}
static int file_truncate(int h)
{
    AppFile *f=file_at(h);
    if (!f) return invalid_handle();
    if (!(f->mode&WRITE_BIT)) return fail(7,"not open for writing");
    long pos=frank_fd_seek(f->dos,0,SEEK_CUR);
    if (pos<0) return dos_error((int)pos);
    const uint8_t dummy=0;
    long rc=frank_fd_write(active->scratch,f->dos,&dummy,0);
    if (rc<0) return dos_error((int)rc);
    long actual=file_size_dos(f->dos);
    if (actual<0) return dos_error((int)actual);
    return actual==pos ? 0 : fail(7,"file truncation failed");
}
static int file_sync(int h)
{
    AppFile *f=file_at(h);
    return f ? dos_error(frank_fd_commit(f->dos)) : invalid_handle();
}
static int file_remove(const char *name)
{
    char path[FRANK_PATH_MAX];int rc=path_of(name,path);
    return rc<0 ? rc : dos_error(frank_fd_remove(active->scratch,path));
}
static int file_rename(const char *from,const char *to)
{
    char a[FRANK_PATH_MAX],b[FRANK_PATH_MAX];
    int rc=path_of(from,a);if (rc<0) return rc;
    rc=path_of(to,b);return rc<0 ? rc : dos_error(frank_fd_rename(active->scratch,a,b));
}
static int file_stat(const char *name,pmapp_stat *out)
{
    if (!out) return fail(19,"null stat buffer");
    char path[FRANK_PATH_MAX];FrankFileInfo info;
    int rc=path_of(name,path);if (rc<0) return rc;
    rc=frank_fd_stat(active->scratch,path,&info);if (rc<0) return dos_error(rc);
    bool dir=(info.attr&FRANK_ATTR_DIR)!=0;
    *out=(pmapp_stat){.size=dir?0:info.size,.is_dir=dir};
    if (info.date) {
        out->year=(uint16_t)(1980+(info.date>>9));out->month=(info.date>>5)&15;
        out->day=info.date&31;out->hour=info.time>>11;
        out->minute=(info.time>>5)&63;out->second=(info.time&31)*2;
    }
    return 0;
}
static int dir_make(const char *name)
{
    char path[FRANK_PATH_MAX];int rc=path_of(name,path);
    return rc<0 ? rc : dos_error(frank_fd_mkdir(active->scratch,path));
}
static int dir_change(const char *name)
{
    char canon[FRANK_PATH_MAX];int rc=resolve_dir(name,canon);
    if (rc>=0) strcpy(active->cwd,canon);
    return rc;
}
static int dir_current(char *out,uint32_t size)
{
    size_t n=strlen(active->cwd);
    if (!out || n>=size) return fail(19,"cwd buffer too small");
    for (size_t i=0;i<=n;++i) out[i]=active->cwd[i]=='\\' ? '/' : active->cwd[i];
    return 0;
}
static AppDir *dir_at(int h)
{
    return (unsigned)h<DIRS && active->dir[h].used ? &active->dir[h] : NULL;
}
static int dir_open(const char *name)
{
    unsigned i=0;while (i<DIRS && active->dir[i].used) ++i;
    if (i==DIRS) return fail(18,"too many open directories");
    char canon[FRANK_PATH_MAX];int rc=resolve_dir(name,canon);if (rc<0) return rc;
    AppDir *d=&active->dir[i];memset(d,0,sizeof *d);
    rc=frank_fd_find(active->scratch,canon,d->dta,&d->info);
    if (rc<0 && rc!=-2 && rc!=-18) return dos_error(rc);
    d->used=true;d->pending=rc>=0;d->done=rc<0;
    return (int)i;
}
static int dir_read(int h,pmapp_dirent *out)
{
    AppDir *d=dir_at(h);if (!d) return invalid_handle();
    if (!out) return fail(19,"null directory buffer");
    if (d->done) return 0;
    for (;;) {
        if (!d->pending) {
            int rc=frank_fd_find(active->scratch,NULL,d->dta,&d->info);
            if (rc<0) {d->done=true;return rc==-18 || rc==-2 ? 0 : dos_error(rc);}
        }
        d->pending=false;
        /* SDK readdir supplies these itself; never duplicate them. */
        if (strcmp(d->info.name,".") && strcmp(d->info.name,"..")) break;
    }
    memset(out,0,sizeof *out);
    /* A name of 8.3 in capitals has no case of its own. The SDK expects small
     * letters there; preserve non-ASCII bytes unchanged. */
    if (!frank_fd_long_name(d->dta,out->name,sizeof out->name) || !strcmp(out->name,d->info.name))
      for (size_t i=0;i<sizeof d->info.name && d->info.name[i];++i) {
        char c=d->info.name[i];out->name[i]=c>='A' && c<='Z' ? (char)(c+'a'-'A') : c;
    }
    out->is_dir=(d->info.attr&FRANK_ATTR_DIR)!=0;out->size=out->is_dir?0:d->info.size;
    return 1;
}
static int dir_close(int h)
{
    AppDir *d=dir_at(h);if (!d) return invalid_handle();
    d->used=false;return 0;
}

/* Core services reuse the existing Frank contexts. Cooked key codes are
 * translated to MMBasic. Graphics reuse the native video lease. */
static void con_putc(int c)
{
    if (active->console) ((int (*)(int))frank_stdio_lookup("putchar"))(c);
}
static void con_puts(const char *s)
{
    if (s) while (*s) con_putc((uint8_t)*s++);
}
static void con_screen(int on) {active->console=on!=0;}
typedef struct {uint32_t code;uint8_t mods,hid,pad[2];} AppKey;
static int con_getc(void)
{
    AppKey k;
    if (!((int (*)(AppKey *))frank_input_lookup("fk_key_get"))(&k)) return -1;
    uint32_t c=k.code;
    if ((k.mods&2u) && c>='a' && c<='z') return (int)(c-'a'+1u);
    if (c<128) return (int)c;
    static const uint8_t mm[]={0x80,0x81,0x82,0x83,0x86,0x87,0x88,0x89,0x84,0x7f,
        0x91,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0x9b,0x9c,0,0x9d};
    unsigned i=c-0x110000u;
    return i<sizeof mm && mm[i] ? mm[i] : -1;
}
static int clamp_position(int64_t p,int extent)
{
    return p<0?0:p>=extent?extent-1:(int)p;
}
static int mouse_get(int m[4])
{
    if(!m)return 0;
    int dx=0,dy=0,wheel=0,buttons=0,w,h;
    if(((int (*)(int *,int *,int *,int *))frank_input_lookup("fk_mouse"))(&dx,&dy,&wheel,&buttons))
        active->mouse_seen=true;
    if(buttons)active->mouse_seen=true;
    frank_gfx_app_size(&w,&h);
    active->mx=clamp_position((int64_t)active->mx+dx,w);
    active->my=clamp_position((int64_t)active->my+dy,h);
    int64_t total=(int64_t)active->mwheel+wheel;
    active->mwheel=total>INT_MAX?INT_MAX:total<INT_MIN?INT_MIN:(int)total;
    if(!active->mouse_seen){memset(m,0,4*sizeof(*m));return 0;}
    m[0]=active->mx;m[1]=active->my;m[2]=buttons&7;m[3]=active->mwheel;
    return 1;
}
static void mouse_set(int x,int y)
{
    int w,h;frank_gfx_app_size(&w,&h);
    active->mx=clamp_position(x,w);active->my=clamp_position(y,h);
}
static int poll(void)
{
    if (((int (*)(void))frank_input_lookup("fk_break_requested"))()) active->interrupted=true;
    return active->interrupted || terminate_requested();
}
static int break_take(void)
{
    int seen=poll();active->interrupted=false;return seen;
}
static uint64_t micros(void) {return time_us_64();}
static void delay_us(uint32_t us)
{
    while (us) {
        uint32_t chunk=us>50000u ? 50000u : us;
        busy_wait_us_32(chunk);us-=chunk;
    }
}
static void datetime(int t[6])
{
    CmosRtcDate d;cmos_rtc_get_date(&d);
    t[0]=d.year;t[1]=d.mon;t[2]=d.day;t[3]=d.hour;t[4]=d.min;t[5]=d.sec;
}
static int datetime_set(const int t[6])
{
    CmosRtcDate d={t[0],t[1],t[2],t[3],t[4],t[5]};
    return cmos_rtc_set_date(&d)==0 ? 0 : -3;
}
static uint32_t cpu_hz(void) {return clock_get_hz(clk_sys);}
static uint32_t psram_size(void) {return (uint32_t)psram_usable_size();}
static double reverse_sub(double a,double b) {return b-a;}
static void app_sincos(double x,double *s,double *c) {*s=sin(x);*c=cos(x);}
static uintptr_t lookup_double(void *ctx,const char *name)
{
    (void)ctx;
    if (!strcmp(name,"__aeabi_drsub")) return (uintptr_t)reverse_sub;
    if (!strcmp(name,"sincos")) return (uintptr_t)app_sincos;
    return frank_elf_lookup(name);
}
static void *app_alloc(void *ctx,enum pmapp_memory kind,size_t n)
{
    AppFDOS *a=ctx;
    if (kind==PMAPP_PSRAM) return arm_native_app_psram_alloc(n);
    unsigned i=0;while (i<SRAM_BLOCKS && a->sram[i]) ++i;
    if (i==SRAM_BLOCKS) return NULL;
    return a->sram[i]=malloc(n);
}
static void app_free(void *ctx,void *p)
{
    AppFDOS *a=ctx;
    if (!p) return;
    for (unsigned i=0;i<SRAM_BLOCKS;++i) if (a->sram[i]==p) {
        a->sram[i]=NULL;free(p);return;
    }
    arm_native_app_free(p);
}
static int read_at(void *ctx,uint32_t off,void *dst,size_t n)
{
    AppFDOS *a=ctx;
    if (off>INT32_MAX || n>FRANK_IO_CHUNK) return -1;
    long rc=frank_fd_seek(a->image_fd,(long)off,SEEK_SET);
    if (rc!=(long)off) return -1;
    return frank_fd_read(a->scratch,a->image_fd,dst,n)==(long)n ? 0 : -1;
}
/* The APP loader and native DOS API share these actual service addresses.
 * APP runtime adds its own leave, heap and unsupported-service fallbacks. */
static const struct pmapp_services platform_services={
        .version=1,.size=sizeof(struct pmapp_services),
        .mem_copy=memcpy,.mem_fill=memset,.mem_move=memmove,
        .con_putc=con_putc,.con_puts=con_puts,.con_getc=con_getc,.con_screen=con_screen,
        .micros=micros,.delay_us=delay_us,.datetime=datetime,.datetime_set=datetime_set,
        .poll=poll,.break_take=break_take,.cpu_hz=cpu_hz,.psram_size=psram_size,.io_error=io_error,
        .file_open=file_open,.file_close=file_close,.file_read=file_read,.file_write=file_write,
        .file_seek=file_seek,.file_tell=file_tell,.file_size=file_size,.file_sync=file_sync,
        .file_truncate=file_truncate,.file_remove=file_remove,.file_rename=file_rename,.file_stat=file_stat,
        .dir_make=dir_make,.dir_open=dir_open,.dir_read=dir_read,.dir_close=dir_close,
        .dir_change=dir_change,.dir_current=dir_current,
        .keys_held=frank_input_app_keys_held,.keys_raw=frank_input_app_keys_raw,
        .gamepad=frank_input_app_gamepad,.gamepad_axes=frank_input_app_gamepad_axes,
        .video_mode=frank_gfx_app_mode,.video_palette=frank_gfx_app_palette,
        .video_wait=frank_gfx_app_wait,.mouse=mouse_get,.mouse_set=mouse_set,
        .audio_start=frank_pcm_app_start,.audio_stop=frank_pcm_app_stop,
        .audio_lock=frank_pcm_app_lock,.audio_unlock=frank_pcm_app_unlock
};

static int run_body(void *ctx)
{
    AppFDOS *a=ctx;
    long size=file_size_dos(a->image_fd);
    if (size<0 || size>INT32_MAX) {a->result=PMAPP_IO;return 0;}
    pmapp_plan p;
    a->result=pmapp_probe(read_at,a,(uint32_t)size,&p);
    if (a->result!=PMAPP_OK) return 0;
    /* The stack may need PSRAM too. Budget for it even when SRAM is free.
     * Keep the upstream 512 KiB reserve for service allocations, plus slack
     * for alignment and FDOS heap granularity. Never borrow guest RAM. */
    uint32_t reserve;
    if (pmapp_add(p.stack_size,p.image_align,&reserve) ||
        pmapp_add(reserve,KEEP_PSRAM+4096u,&reserve)) {a->result=PMAPP_MEMORY;return 0;}
    size_t largest=arm_native_app_psram_largest();
    if (largest<=reserve || largest-reserve<p.min_area) {a->result=PMAPP_MEMORY;return 0;}
    uint32_t area=(uint32_t)(largest-reserve)&~7u;
    const pmapp_host host={.ctx=a,.alloc=app_alloc,.free=app_free,.lookup_double=lookup_double,
        .services=platform_services};
    a->result=pmapp_run(&host,read_at,a,(uint32_t)size,area,a->argc,a->argv,a->exit_code);
    return 0;
}
static int gfx_body(void *ctx) {return frank_gfx_run(run_body,ctx);}
static int input_body(void *ctx) {return frank_input_run(gfx_body,ctx);}
pmapp_result pmapp_fdos_run(int argc,char **argv,int *exit_code)
{
    if ((active && !active->native_api) || argc<1 || !argv || !argv[0] || !exit_code || terminate_requested() ||
        !arm_native_app_psram_largest()) return PMAPP_UNSUPPORTED;
    AppFDOS a={.argc=argc,.argv=argv,.exit_code=exit_code,.console=true,.result=PMAPP_IO};
    a.scratch=arm_native_dos_alloc_low(FRANK_IO_CHUNK);
    if (!a.scratch) return PMAPP_MEMORY;
    int rc=frank_fd_resolve(a.scratch,".",a.cwd);
    if (rc<0 || !(rc&FRANK_ATTR_DIR) || strlen(a.cwd)<3 || a.cwd[1]!=':') goto done;
    a.image_fd=frank_fd_open_app(a.scratch,argv[0],READ_BIT);
    if (a.image_fd<0) goto done;
    AppFDOS *saved=active;
    active=&a;
    frank_stdio_run(input_body,&a,argv[0]);
    /* The APP is now off PSP, and the runtime stopped callbacks before freeing
     * code. DOS owns the final close on a terminate request. */
    if (!terminate_requested()) {
        for (unsigned i=0;i<FILES;++i) if (a.file[i].used) frank_fd_close(a.file[i].dos);
        frank_fd_close(a.image_fd);
    }
    active=saved;
 done:
    arm_native_dos_free_low(a.scratch);
    return a.result;
}

#define NATIVE_DOUBLE_NAME(n) #n,
static const char *const native_double_names[]={PMAPP_DOUBLE_LIST(NATIVE_DOUBLE_NAME)};
#undef NATIVE_DOUBLE_NAME
#define NATIVE_DOUBLE_COUNT (sizeof(native_double_names)/sizeof(native_double_names[0]))

const struct pmapp_services *pmapp_fdos_native_api(void)
{
    AppFDOS *a=active;
    if (!a || !a->native_api || terminate_requested()) return NULL;
    if (!a->scratch) {
        a->scratch=arm_native_dos_alloc_low(FRANK_IO_CHUNK);
        if (!a->scratch) return NULL;
        int rc=frank_fd_resolve(a->scratch,".",a->cwd);
        if (rc<0 || !(rc&FRANK_ATTR_DIR) || strlen(a->cwd)<3 || a->cwd[1]!=':') {
            arm_native_dos_free_low(a->scratch);a->scratch=NULL;return NULL;
        }
        *a->native_api=platform_services;
        for (unsigned i=0;i<NATIVE_DOUBLE_COUNT;++i)
            a->native_doubles[i]=(const void *)lookup_double(NULL,native_double_names[i]);
        a->native_api->doubles=a->native_doubles;
    }
    return a->native_api;
}

int pmapp_fdos_native_run(int (*body)(void *),void *opaque)
{
    struct pmapp_services svc={0};
    const void *doubles[NATIVE_DOUBLE_COUNT];
    AppFDOS a={.console=true,.image_fd=-1,.native_api=&svc,.native_doubles=doubles};
    AppFDOS *saved=active;active=&a;
    int rc=body(opaque);
    /* Same resource ordering as APP: no callback after process teardown. */
    if (a.scratch) {
        frank_pcm_app_stop();
        if (!terminate_requested())
            for (unsigned i=0;i<FILES;++i) if (a.file[i].used) frank_fd_close(a.file[i].dos);
        arm_native_dos_free_low(a.scratch);
    }
    active=saved;return rc;
}
