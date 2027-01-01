/* Frank stdio ABI, following frank-dev src/api/prog.c and its SDK stdio.h.
 * The upstream FILE type is opaque; the implementation uses FDOS handles.
 * Frank API: Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>.
 */
#include "frank_stdio.h"
#include "frank_text.h"
#include <pico.h>
#if defined(PICO_RP2350) && PICO_RP2350
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>
#include <errno.h>

extern void *arm_native_dos_alloc_low(size_t size);
extern void arm_native_dos_free_low(void *ptr);
extern void *arm_native_app_malloc(size_t size);
extern void arm_native_app_free(void *ptr);
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);
extern void *frank_threads_swap(void *next);     /* exports.c, threads.h */

/* Frank's errno values are an ABI, not the host newlib errno namespace. */
enum { FK_ENOENT=2, FK_EIO=5, FK_EBADF=9, FK_ENOMEM=12, FK_EACCES=13,
       FK_EEXIST=17, FK_EXDEV=18, FK_ENOTDIR=20, FK_EINVAL=22, FK_EMFILE=24, FK_ENOSPC=28, FK_ERANGE=34, FK_ENAMETOOLONG=36 };
typedef struct __fk_file {
    int handle, ungot;
    bool used, readable, writable, append, standard, eof, err;
} PFILE;
/* Match the Frank SDK ARM layout, not newlib's stat/dirent ABI. */
typedef struct { int32_t st_size, st_mode; int64_t st_mtime; } FrankStat;
typedef struct { char d_name[256]; uint8_t d_type; int32_t d_size; } FrankDirent;
_Static_assert(sizeof(FrankStat)==16 && offsetof(FrankStat,st_mtime)==8, "Frank stat ABI");
_Static_assert(sizeof(FrankDirent)==264 && offsetof(FrankDirent,d_size)==260, "Frank dirent ABI");
typedef struct __fk_dir {
    uint8_t state[FRANK_DTA_SIZE];
    bool used, pending, done;
    FrankFileInfo info;
    FrankDirent entry;
} PDIR;
typedef struct {
    PFILE streams[3], files[8];
    PDIR dirs[4];
    void *scratch;
    char app_dir[FRANK_PATH_MAX];
} FrankStdio;
static FrankStdio *active;
/* The SDK imports the addresses of these variables, not their contents. */
static PFILE *fk_stdin, *fk_stdout, *fk_stderr;
static int fk_errno;

/* Keep newlib's errno private to the firmware. A successful conversion
 * must not clear the application's previous errno (POSIX convention). */
static void conversion_errno(int saved)
{
    const int e = errno;
    errno = saved;
    if (e == ERANGE) fk_errno = FK_ERANGE;
    else if (e == EINVAL) fk_errno = FK_EINVAL;
    else if (e) fk_errno = FK_EIO;
}
static long long p_strtoll(const char *s, char **end, int base)
{
    int saved = errno; errno = 0;
    long long r = strtoll(s, end, base);
    conversion_errno(saved);
    return r;
}
static unsigned long long p_strtoull(const char *s, char **end, int base)
{
    int saved = errno; errno = 0;
    unsigned long long r = strtoull(s, end, base);
    conversion_errno(saved);
    return r;
}
static float p_strtof(const char *s, char **end)
{
    int saved = errno; errno = 0;
    float r = strtof(s, end);
    conversion_errno(saved);
    return r;
}
static long long p_atoll(const char *s) { return p_strtoll(s, NULL, 10); }
static long p_strtol(const char *s, char **end, int base)
{
    int saved = errno; errno = 0;
    long r = strtol(s, end, base);
    conversion_errno(saved);
    return r;
}
static unsigned long p_strtoul(const char *s, char **end, int base)
{
    int saved = errno; errno = 0;
    unsigned long r = strtoul(s, end, base);
    conversion_errno(saved);
    return r;
}
static double p_strtod(const char *s, char **end)
{
    int saved = errno; errno = 0;
    double r = strtod(s, end);
    conversion_errno(saved);
    return r;
}
static double p_atof(const char *s) { return p_strtod(s, NULL); }

static int fail(int e) { fk_errno = e; return -1; }
static int dos_fail(int rc)
{
    switch (rc) {
    case -2: case -3: case -15: return fail(FK_ENOENT);
    case -4: return fail(FK_EMFILE);
    case -5: case -19: return fail(FK_EACCES);
    case -6: return fail(FK_EBADF);
    case -8: return fail(FK_ENOMEM);
    case -17: return fail(FK_EXDEV);
    case -28: return fail(FK_ENOSPC);
    case -80: return fail(FK_EEXIST);
    case -1: case -12: case -25: case -87: return fail(FK_EINVAL);
    default: return fail(FK_EIO);
    }
}
static int stream_fail(PFILE *f, int e) { if (f) f->err = true; return fail(e); }
static int stream_dos_fail(PFILE *f, int rc) { f->err = true; return dos_fail(rc); }
static bool valid(PFILE *f)
{
    if (!active || !f) return false;
    for (unsigned i=0; i<3; ++i) if (f == &active->streams[i]) return f->used;
    for (unsigned i=0; i<8; ++i) if (f == &active->files[i]) return f->used;
    return false;
}
static void *scratch(void)
{
    if (!active) { fail(FK_EBADF); return NULL; }
    if (!active->scratch) active->scratch = arm_native_dos_alloc_low(FRANK_IO_CHUNK);
    if (!active->scratch) fail(FK_ENOMEM);
    return active->scratch;
}
/* A relative filename is resolved from the directory in argv[0], as in
 * Frank's prog_cwd. Drive-qualified names remain explicit DOS paths. */
static bool separator(char c) { return c=='/' || c=='\\'; }
static const char *app_path(const char *path, char full[FRANK_PATH_MAX])
{
    if (!active || !path || !*path) { fail(FK_ENOENT); return NULL; }
    size_t prefix=0;
    if (!(path[1]==':')) {
        if (separator(path[0])) {
            if (active->app_dir[0] && active->app_dir[1]==':') prefix=2;
        } else prefix=strlen(active->app_dir);
    }
    size_t n=strlen(path);
    if (n>=FRANK_PATH_MAX-prefix) { fail(FK_ENAMETOOLONG); return NULL; }
    memcpy(full,active->app_dir,prefix);
    memcpy(full+prefix,path,n+1);
    return full;
}
static PFILE *p_fopen(const char *path, const char *mode)
{
    if (!active || !mode || !*mode || !strchr("rwa", *mode)) {
        fail(FK_EINVAL); return NULL;
    }
    /* Frank opens both text and binary files as byte streams. SDLPoP
       explicitly requests "rt" for its music names. */
    bool plus=false, format_seen=false;
    for (const char *s=mode+1; *s; ++s) {
        if (*s=='+' && !plus) plus=true;
        else if ((*s=='b' || *s=='t') && !format_seen) format_seen=true;
        else { fail(FK_EINVAL); return NULL; }
    }
    PFILE *f=NULL;
    for (unsigned i=0;i<8;++i) if (!active->files[i].used) { f=&active->files[i]; break; }
    if (!f) { fail(FK_EMFILE); return NULL; }
    void *buf=scratch();
    if (!buf) return NULL;
    char full[FRANK_PATH_MAX];
    if (!app_path(path,full)) return NULL;
    int h=frank_fd_open(buf,full,*mode,plus);
    if (h<0) { dos_fail(h); return NULL; }
    if (*mode=='a') {
        long pos=frank_fd_seek(h,0,SEEK_END);
        if (pos<0) { frank_fd_close(h); dos_fail((int)pos); return NULL; }
    }
    *f=(PFILE){.handle=h,.ungot=-1,.used=true,.readable=plus||*mode=='r',
                .writable=plus||*mode!='r',.append=*mode=='a'};
    return f;
}
static int p_fclose(PFILE *f)
{
    if (!valid(f)||f->standard) return fail(FK_EBADF);
    int rc=frank_fd_close(f->handle);
    f->used=false;
    return rc<0?dos_fail(rc):0;
}
static size_t p_fread(void *p,size_t size,size_t n,PFILE *f)
{
    if (!size||!n) return 0;
    if (!valid(f)) { fail(FK_EBADF); return 0; }
    if (!f->readable) { stream_fail(f,FK_EBADF); return 0; }
    if (n>SIZE_MAX/size) { stream_fail(f,FK_EINVAL); return 0; }
    void *buf=scratch();
    if (!buf) { f->err=true; return 0; }
    size_t total=size*n,done=0;
    unsigned char *d=p;
    if (f->ungot>=0) { d[done++]=(unsigned char)f->ungot; f->ungot=-1; }
    while (done<total) {
        size_t chunk=total-done;
        if (chunk>FRANK_IO_CHUNK) chunk=FRANK_IO_CHUNK;
        long rc=frank_fd_read(buf,f->handle,d+done,chunk);
        if (rc<0) { stream_dos_fail(f,(int)rc); break; }
        if ((size_t)rc>chunk) { stream_fail(f,FK_EIO); break; }
        done+=(size_t)rc;
        if (!rc || (!f->standard && (size_t)rc<chunk)) { f->eof=true; break; }
        if (terminate_requested()) { stream_fail(f,FK_EIO); break; }
        (void)arm_elf_yield();
    }
    return done/size;
}
/* Standard DOS streams use CRLF. Regular fopen streams stay binary, as in
 * Frank (FatFS does not distinguish text and binary modes). */
static size_t write_bytes(PFILE *f,const unsigned char *p,size_t len)
{
    if (!len) return 0;
    void *buf=scratch();
    if (!buf) { f->err=true; return 0; }
    size_t done=0;
    while (done<len) {
        size_t chunk=len-done;
        if (chunk>FRANK_IO_CHUNK) chunk=FRANK_IO_CHUNK;
        long rc=frank_fd_write(buf,f->handle,p+done,chunk);
        if (rc<0) { stream_dos_fail(f,(int)rc); break; }
        if ((size_t)rc>chunk) { stream_fail(f,FK_EIO); break; }
        done+=(size_t)rc;
        if ((size_t)rc<chunk) { stream_fail(f,FK_ENOSPC); break; }
        if (terminate_requested()) { stream_fail(f,FK_EIO); break; }
        (void)arm_elf_yield();
    }
    return done;
}
static size_t p_fwrite(const void *p,size_t size,size_t n,PFILE *f)
{
    if (!size||!n) return 0;
    if (!valid(f)) { fail(FK_EBADF); return 0; }
    if (!f->writable) { stream_fail(f,FK_EBADF); return 0; }
    if (n>SIZE_MAX/size) { stream_fail(f,FK_EINVAL); return 0; }
    if (f->append || f->ungot>=0) {
        long rc=frank_fd_seek(f->handle,f->append?0:-1,f->append?SEEK_END:SEEK_CUR);
        if (rc<0) { stream_dos_fail(f,(int)rc); return 0; }
        f->ungot=-1;
    }
    size_t len=size*n,done=0;
    const unsigned char *s=p;
    if (!f->standard) return write_bytes(f,s,len)/size;
    /* Only the actual cooked console uses the Frank terminal. Files,
       devices and pipes keep the existing DOS/CRLF path unchanged. */
    long console=frank_text_console_write(f->handle,s,len);
    if (console>=0) {
        if ((size_t)console!=len) stream_fail(f,FK_EIO);
        return (size_t)console/size;
    }
    /* Translate LF only on stdout/stderr. Preserve an explicit CRLF pair
       within a call, and retain the original byte-count contract. */
    while (done<len) {
        const unsigned char *lf=memchr(s+done,'\n',len-done);
        size_t count=lf?(size_t)(lf-(s+done)):len-done;
        size_t w=write_bytes(f,s+done,count);
        done+=w;
        if (w!=count || !lf) break;
        const unsigned char crlf[]={'\r','\n'};
        bool had_cr=done>0 && s[done-1]=='\r';
        size_t e=had_cr?1u:2u;
        if (write_bytes(f,crlf+(had_cr?1:0),e)!=e) break;
        ++done;
    }
    return done/size;
}
static int p_fgetc(PFILE *f) { unsigned char c; return p_fread(&c,1,1,f)==1?c:EOF; }
static int p_fputc(int c,PFILE *f) { unsigned char b=(unsigned char)c; return p_fwrite(&b,1,1,f)==1?b:EOF; }
static int p_ungetc(int c,PFILE *f)
{
    if (!valid(f)||!f->readable||c==EOF||f->ungot>=0) return EOF;
    f->ungot=(unsigned char)c; f->eof=false; return f->ungot;
}
static char *p_fgets(char *s,int n,PFILE *f)
{
    if (!s||n<=0) { fail(FK_EINVAL); return NULL; }
    if (n==1) { *s=0; return s; }
    int i=0;
    while (i<n-1) { int c=p_fgetc(f); if(c==EOF) break; s[i++]=(char)c; if(c=='\n') break; }
    if (!i) return NULL;
    s[i]=0; return s;
}
static int p_fputs(const char *s,PFILE *f) { size_t n=strlen(s); return p_fwrite(s,1,n,f)==n?0:EOF; }
static int p_putchar(int c) { return p_fputc(c,fk_stdout); }
static int p_getchar(void) { return p_fgetc(fk_stdin); }
static int p_puts(const char *s) { return p_fputs(s,fk_stdout)==EOF?EOF:p_putchar('\n'); }
static int p_fseek(PFILE *f,long offset,int whence)
{
    if (!valid(f)||f->standard) return fail(FK_EBADF);
    if (whence==SEEK_CUR && f->ungot>=0) {
        if (offset==LONG_MIN) return fail(FK_EINVAL);
        --offset;
    }
    long rc=frank_fd_seek(f->handle,offset,whence);
    if(rc<0) return stream_dos_fail(f,(int)rc);
    f->ungot=-1; f->eof=false; return 0;
}
static long p_ftell(PFILE *f)
{
    if (!valid(f)||f->standard) return fail(FK_EBADF);
    long rc=frank_fd_seek(f->handle,0,SEEK_CUR);
    if(rc<0) return stream_dos_fail(f,(int)rc);
    return rc-(f->ungot>=0);
}
static void p_rewind(PFILE *f) { if(p_fseek(f,0,SEEK_SET)==0) f->err=false; }
static int p_feof(PFILE *f) { return !valid(f)||f->eof; }
static int p_ferror(PFILE *f) { return !valid(f)||f->err; }
static void p_clearerr(PFILE *f) { if(valid(f)) f->err=f->eof=false; }
static int p_fflush(PFILE *f)
{
    if (!active) return fail(FK_EBADF);
    if (!f) {
        int rc=0;
        for(unsigned i=0;i<8;++i) if(active->files[i].used && p_fflush(&active->files[i])) rc=-1;
        return rc;
    }
    if (!valid(f)) return fail(FK_EBADF);
    if (f->standard||!f->writable) return 0;
    int rc=frank_fd_commit(f->handle);
    return rc<0?stream_dos_fail(f,rc):0;
}
static int p_remove(const char *path)
{
    char full[FRANK_PATH_MAX];
    if (!app_path(path,full)) return -1;
    void *b=scratch(); if(!b)return -1;
    int rc=frank_fd_remove(b,full); return rc<0?dos_fail(rc):0;
}
static int p_rename(const char *from,const char *to)
{
    char a[FRANK_PATH_MAX],b[FRANK_PATH_MAX];
    if (!app_path(from,a)||!app_path(to,b)) return -1;
    void *buf=scratch(); if(!buf)return -1;
    int rc=frank_fd_rename(buf,a,b); return rc<0?dos_fail(rc):0;
}
/* The DOS timestamp represents local civil time, as does Frank's API.
 * Do not involve the firmware's timezone or the newlib time_t ABI. */
static int64_t fat_seconds(uint16_t date, uint16_t time)
{
    static const unsigned days_before[]={0,31,59,90,120,151,181,212,243,273,304,334};
    unsigned y=1980u+(date>>9), m=(date>>5)&15u, d=date&31u;
    unsigned h=time>>11, min=(time>>5)&63u, sec=(time&31u)*2;
    if (!m||m>12||!d||d>31||h>23||min>59||sec>59) return 0;
    int64_t days=(int64_t)(y-1970u)*365;
    unsigned last=y-1;
    days+=(last/4-last/100+last/400)-(1969/4-1969/100+1969/400);
    days+=days_before[m-1]+d-1;
    if(m>2 && y%4==0 && (y%100!=0 || y%400==0)) ++days;
    return days*86400+h*3600+min*60+sec;
}
static int p_stat(const char *path, FrankStat *st)
{
    char full[FRANK_PATH_MAX];
    if(!app_path(path,full))return -1;
    void *b=scratch();if(!b)return -1;
    FrankFileInfo info;
    int rc=frank_fd_stat(b,full,&info);if(rc<0)return dos_fail(rc);
    if(st) {
        st->st_size=(info.attr&FRANK_ATTR_DIR)?0:(int32_t)info.size;
        st->st_mode=(info.attr&FRANK_ATTR_DIR)?0040000:0100000;
        st->st_mtime=fat_seconds(info.date,info.time);
    }
    return 0;
}
static int p_access(const char *path,int mode) { (void)mode;return p_stat(path,NULL); }
static int p_mkdir(const char *path,int mode)
{
    (void)mode;
    char full[FRANK_PATH_MAX];if(!app_path(path,full))return -1;
    void *b=scratch();if(!b)return -1;
    int rc=frank_fd_mkdir(b,full);return rc<0?dos_fail(rc):0;
}
static int p_rmdir(const char *path)
{
    char full[FRANK_PATH_MAX];if(!app_path(path,full))return -1;
    void *b=scratch();if(!b)return -1;
    int rc=frank_fd_rmdir(b,full);return rc<0?dos_fail(rc):0;
}
static int resolve_dir(const char *path,char canon[FRANK_PATH_MAX])
{
    void *b=scratch();if(!b)return -1;
    int rc=frank_fd_resolve(b,path,canon);
    if(rc<0)return dos_fail(rc);
    return (rc&FRANK_ATTR_DIR)?0:fail(FK_ENOTDIR);
}
static int p_chdir(const char *path)
{
    char full[FRANK_PATH_MAX],canon[FRANK_PATH_MAX];
    if(!app_path(path,full)||resolve_dir(full,canon)<0)return -1;
    size_t n=strlen(canon);
    if(!n||n+2>sizeof active->app_dir)return fail(FK_ENAMETOOLONG);
    if(!separator(canon[n-1]))canon[n++]='\\';
    canon[n]=0;memcpy(active->app_dir,canon,n+1);
    return 0;
}
static char *p_getcwd(char *out,size_t n)
{
    char canon[FRANK_PATH_MAX];
    if(!active||!out){fail(FK_EINVAL);return NULL;}
    if(resolve_dir(active->app_dir[0]?active->app_dir:".",canon)<0)return NULL;
    size_t len=strlen(canon);
    if(len>=n){fail(FK_ERANGE);return NULL;}
    /* Frank accepts drive-qualified paths, with '/' or '\\'. */
    for(size_t i=0;i<=len;++i)out[i]=canon[i]=='\\'?'/':canon[i];
    return out;
}
static bool dir_valid(PDIR *d)
{
    if(active && d)for(unsigned i=0;i<4;++i)if(d==&active->dirs[i])return d->used;
    return false;
}
static PDIR *p_opendir(const char *path)
{
    char full[FRANK_PATH_MAX],canon[FRANK_PATH_MAX];
    if(!app_path(path,full))return NULL;
    PDIR *d=NULL;
    for(unsigned i=0;i<4;++i)if(!active->dirs[i].used){d=&active->dirs[i];break;}
    if(!d){fail(FK_EMFILE);return NULL;}
    if(resolve_dir(full,canon)<0)return NULL;
    void *b=scratch();if(!b)return NULL;
    memset(d,0,sizeof *d);
    int rc=frank_fd_find(b,canon,d->state,&d->info);
    if(rc<0 && rc!=-18 && rc!=-2){dos_fail(rc);return NULL;}
    d->used=true;d->done=rc<0;d->pending=rc>=0;
    return d;
}
static FrankDirent *p_readdir(PDIR *d)
{
    if(!dir_valid(d)){fail(FK_EBADF);return NULL;}
    if(d->done)return NULL;
    void *b=scratch();if(!b)return NULL;
    for(;;) {
        if(!d->pending){
            int rc=frank_fd_find(b,NULL,d->state,&d->info);
            if(rc<0){d->done=true;if(rc!=-18)dos_fail(rc);return NULL;}
        }
        d->pending=false;
        /* FatFS readdir does not return '.' or '..'. */
        if(strcmp(d->info.name,".") && strcmp(d->info.name,".."))break;
    }
    memset(&d->entry,0,sizeof d->entry);
    if(!frank_fd_long_name(d->state,d->entry.d_name,sizeof d->entry.d_name))
        memcpy(d->entry.d_name,d->info.name,sizeof d->info.name);
    d->entry.d_type=(d->info.attr&FRANK_ATTR_DIR)?4:8;
    d->entry.d_size=(d->info.attr&FRANK_ATTR_DIR)?0:(int32_t)d->info.size;
    return &d->entry;
}
static int p_closedir(PDIR *d)
{
    if(!dir_valid(d))return fail(FK_EBADF);
    d->used=false;return 0;
}
static char *p_strdup(const char *str)
{
    size_t n=strlen(str)+1;
    char *d=arm_native_app_malloc(n);
    if(!d){fail(FK_ENOMEM);return NULL;}
    return memcpy(d,str,n);
}
#include "format.h"     /* frank_vsnprintf(): %e, %f, %g as C has them */
static int p_vsnprintf(char *out,size_t n,const char *fmt,va_list ap) { return frank_vsnprintf(out,n,fmt,ap); }
static int p_snprintf(char *out,size_t n,const char *fmt,...) { va_list ap; va_start(ap,fmt); int r=frank_vsnprintf(out,n,fmt,ap); va_end(ap); return r; }
static int p_vsprintf(char *out,const char *fmt,va_list ap) { return frank_vsnprintf(out,(size_t)INT_MAX,fmt,ap); }
static int p_sprintf(char *out,const char *fmt,...) { va_list ap; va_start(ap,fmt); int r=frank_vsnprintf(out,(size_t)INT_MAX,fmt,ap); va_end(ap); return r; }
static int p_vfprintf(PFILE *f,const char *fmt,va_list ap)
{
    char local[256];
    va_list copy;
    va_copy(copy,ap); int n=frank_vsnprintf(local,sizeof local,fmt,copy); va_end(copy);
    if (n<0) return n;
    char *b=local;
    if ((size_t)n>=sizeof local) {
        b=arm_native_app_malloc((size_t)n+1u);
        if(!b)return fail(FK_ENOMEM);
        va_copy(copy,ap); int rc=frank_vsnprintf(b,(size_t)n+1u,fmt,copy); va_end(copy);
        if(rc!=n){arm_native_app_free(b);return fail(FK_EIO);}
    }
    size_t wrote=p_fwrite(b,1,(size_t)n,f);
    if(b!=local)arm_native_app_free(b);
    return wrote==(size_t)n?n:-1;
}
static int p_fprintf(PFILE *f,const char *fmt,...) { va_list ap; va_start(ap,fmt); int n=p_vfprintf(f,fmt,ap); va_end(ap); return n; }
static int p_vprintf(const char *fmt,va_list ap) { return p_vfprintf(fk_stdout,fmt,ap); }
static int p_printf(const char *fmt,...) { va_list ap; va_start(ap,fmt); int n=p_vprintf(fmt,ap); va_end(ap); return n; }

/* Frank IDE error-location callback: on DOS report it to the child's
 * stderr instead of keeping an IDE navigation buffer. No forced exit. */
static void p_error_at(const char *file, int line, const char *msg)
{
    if (line > 0)
        (void)p_fprintf(fk_stderr, "%s:%d: %s\n", file ? file : "?", line, msg ? msg : "error");
    else
        (void)p_fprintf(fk_stderr, "%s\n", msg ? msg : "error");
}

int frank_stdio_run(int (*body)(void *),void *opaque,const char *program)
{
    FrankStdio ctx={0};
    if (program && *program) {
        size_t prefix=program[1]==':'?2u:0u;
        for(size_t i=0;program[i];++i) if(separator(program[i])) prefix=i+1;
        if(prefix<sizeof ctx.app_dir) memcpy(ctx.app_dir,program,prefix);
    }
    FrankStdio *saved=active;
    void *threads=frank_threads_swap(NULL);     /* (exports.c: the program's own) */
    PFILE *in=fk_stdin,*out=fk_stdout,*err=fk_stderr;
    int saved_errno=fk_errno;
    for(unsigned i=0;i<3;++i) ctx.streams[i]=(PFILE){.handle=(int)i,.ungot=-1,.used=true,.readable=i==0,.writable=i!=0,.standard=true};
    active=&ctx; fk_stdin=&ctx.streams[0]; fk_stdout=&ctx.streams[1]; fk_stderr=&ctx.streams[2]; fk_errno=0;
    int rc=body(opaque);
    /* DOS exec_release_child also closes every JFT entry and frees its MCBs.
       Never call DOS again after a DOS terminate request (including TSR). */
    if (!terminate_requested()) {
        for(unsigned i=0;i<8;++i) if(ctx.files[i].used) (void)p_fclose(&ctx.files[i]);
    }
    if(ctx.scratch) arm_native_dos_free_low(ctx.scratch);
    (void)frank_threads_swap(threads);
    active=saved; fk_stdin=in; fk_stdout=out; fk_stderr=err; fk_errno=saved_errno;
    return rc;
}
#define X(n,f) {n,(void *)(f)}
static const struct { const char *name; void *addr; } exports[]={
    X("printf",p_printf),X("vprintf",p_vprintf),X("fprintf",p_fprintf),X("vfprintf",p_vfprintf),
    X("sprintf",p_sprintf),X("snprintf",p_snprintf),X("vsprintf",p_vsprintf),X("vsnprintf",p_vsnprintf),
    X("fk_error_at",p_error_at),
    X("puts",p_puts),X("putchar",p_putchar),X("getchar",p_getchar),
    X("fopen",p_fopen),X("fclose",p_fclose),X("fread",p_fread),X("fwrite",p_fwrite),
    X("fgetc",p_fgetc),X("getc",p_fgetc),X("fputc",p_fputc),X("putc",p_fputc),
    X("ungetc",p_ungetc),X("fgets",p_fgets),X("fputs",p_fputs),
    X("fseek",p_fseek),X("ftell",p_ftell),X("rewind",p_rewind),
    X("feof",p_feof),X("ferror",p_ferror),X("clearerr",p_clearerr),X("fflush",p_fflush),
    X("remove",p_remove),X("unlink",p_remove),X("rename",p_rename),
    X("stat",p_stat),X("mkdir",p_mkdir),X("rmdir",p_rmdir),X("access",p_access),
    X("opendir",p_opendir),X("readdir",p_readdir),X("closedir",p_closedir),
    X("chdir",p_chdir),X("getcwd",p_getcwd),X("strdup",p_strdup),
    X("strtol",p_strtol),X("strtoul",p_strtoul),X("strtod",p_strtod),X("atof",p_atof),
    X("strtoll",p_strtoll),X("strtoull",p_strtoull),X("strtof",p_strtof),X("atoll",p_atoll),
    X("__fk_stdin",&fk_stdin),X("__fk_stdout",&fk_stdout),X("__fk_stderr",&fk_stderr),X("errno",&fk_errno),
};
#undef X
uintptr_t frank_stdio_lookup(const char *name)
{
    if(name)for(size_t i=0;i<sizeof exports/sizeof exports[0];++i)
        if(!strcmp(name,exports[i].name))return (uintptr_t)exports[i].addr;
    return 0;
}
#else
uintptr_t frank_stdio_lookup(const char *name) { (void)name;return 0; }
int frank_stdio_run(int (*body)(void *),void *opaque,const char *program) { (void)program; return body(opaque); }
#endif
