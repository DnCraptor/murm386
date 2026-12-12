/* Frank stdio ABI, following frank-dev src/api/prog.c and its SDK stdio.h.
 * The upstream FILE type is opaque; the implementation uses FDOS handles.
 * Frank API: Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>.
 */
#include "frank_stdio.h"
#include <pico.h>
#if defined(PICO_RP2350) && PICO_RP2350
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

extern void *arm_native_dos_alloc_low(size_t size);
extern void arm_native_dos_free_low(void *ptr);
extern void *arm_native_app_malloc(size_t size);
extern void arm_native_app_free(void *ptr);
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

/* Frank's errno values are an ABI, not the host newlib errno namespace. */
enum { FK_ENOENT=2, FK_EIO=5, FK_EBADF=9, FK_ENOMEM=12, FK_EACCES=13,
       FK_EEXIST=17, FK_EXDEV=18, FK_EINVAL=22, FK_EMFILE=24, FK_ENOSPC=28, FK_ENAMETOOLONG=36 };
typedef struct __fk_file {
    int handle, ungot;
    bool used, readable, writable, append, standard, eof, err;
} PFILE;
typedef struct {
    PFILE streams[3], files[8];
    void *scratch;
    char app_dir[FRANK_PATH_MAX];
} FrankStdio;
static FrankStdio *active;
/* The SDK imports the addresses of these variables, not their contents. */
static PFILE *fk_stdin, *fk_stdout, *fk_stderr;
static int fk_errno;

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
    bool plus=false, binary=false;
    for (const char *s=mode+1; *s; ++s) {
        if (*s=='+' && !plus) plus=true;
        else if (*s=='b' && !binary) binary=true;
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
static int p_vfprintf(PFILE *f,const char *fmt,va_list ap)
{
    char local[256];
    va_list copy;
    va_copy(copy,ap); int n=vsnprintf(local,sizeof local,fmt,copy); va_end(copy);
    if (n<0) return n;
    char *b=local;
    if ((size_t)n>=sizeof local) {
        b=arm_native_app_malloc((size_t)n+1u);
        if(!b)return fail(FK_ENOMEM);
        va_copy(copy,ap); int rc=vsnprintf(b,(size_t)n+1u,fmt,copy); va_end(copy);
        if(rc!=n){arm_native_app_free(b);return fail(FK_EIO);}
    }
    size_t wrote=p_fwrite(b,1,(size_t)n,f);
    if(b!=local)arm_native_app_free(b);
    return wrote==(size_t)n?n:-1;
}
static int p_fprintf(PFILE *f,const char *fmt,...) { va_list ap; va_start(ap,fmt); int n=p_vfprintf(f,fmt,ap); va_end(ap); return n; }
static int p_vprintf(const char *fmt,va_list ap) { return p_vfprintf(fk_stdout,fmt,ap); }
static int p_printf(const char *fmt,...) { va_list ap; va_start(ap,fmt); int n=p_vprintf(fmt,ap); va_end(ap); return n; }

int frank_stdio_run(int (*body)(void *),void *opaque,const char *program)
{
    FrankStdio ctx={0};
    if (program && *program) {
        size_t prefix=program[1]==':'?2u:0u;
        for(size_t i=0;program[i];++i) if(separator(program[i])) prefix=i+1;
        if(prefix<sizeof ctx.app_dir) memcpy(ctx.app_dir,program,prefix);
    }
    FrankStdio *saved=active;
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
    active=saved; fk_stdin=in; fk_stdout=out; fk_stderr=err; fk_errno=saved_errno;
    return rc;
}
#define X(n,f) {n,(void *)(f)}
static const struct { const char *name; void *addr; } exports[]={
    X("printf",p_printf),X("vprintf",p_vprintf),X("fprintf",p_fprintf),X("vfprintf",p_vfprintf),
    X("puts",p_puts),X("putchar",p_putchar),X("getchar",p_getchar),
    X("fopen",p_fopen),X("fclose",p_fclose),X("fread",p_fread),X("fwrite",p_fwrite),
    X("fgetc",p_fgetc),X("getc",p_fgetc),X("fputc",p_fputc),X("putc",p_fputc),
    X("ungetc",p_ungetc),X("fgets",p_fgets),X("fputs",p_fputs),
    X("fseek",p_fseek),X("ftell",p_ftell),X("rewind",p_rewind),
    X("feof",p_feof),X("ferror",p_ferror),X("clearerr",p_clearerr),X("fflush",p_fflush),
    X("remove",p_remove),X("unlink",p_remove),X("rename",p_rename),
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
