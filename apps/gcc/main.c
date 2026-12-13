/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dos.h"
#include "dos_mem.h"
#include "direct.h"
#include "io.h"
#include "native_process.h"

#define PATH_CAP 128u
#define TAIL_CAP 126u
#define MAX_PP 64u

static native_dos_process_requirements requirements = {
    .struct_size = sizeof(native_dos_process_requirements),
    .native_stack_size = 16u * 1024u,
};
native_dos_process_requirements *__native_dos_process_requirements(void)
{
    return &requirements;
}

/* Same synchronous DOS EXEC ABI as apps/win/core/dos_exec.c. */
typedef struct {
    uint8_t params[22];
    char path[PATH_CAP];
    uint8_t tail[128];
    uint8_t fcb[2][37];
    char canonical[PATH_CAP];
} exec_block;

static exec_block *block;
static uint16_t segment;
static int verbose;

static int dos_call(union REGS *r)
{
    struct SREGS s;
    segread(&s);
    s.ds = s.es = segment;
    int386x(0x21, r, r, &s);
    return !r->x.cflag;
}

static int canonical(const char *path, char out[PATH_CAP])
{
    if (!path || !*path || strlen(path) >= PATH_CAP) return -1;
    strcpy(block->path, path);
    memset(block->canonical, 0, sizeof block->canonical);
    union REGS r = {0};
    r.w.ax = 0x6000;
    r.w.si = offsetof(exec_block, path);
    r.w.di = offsetof(exec_block, canonical);
    if (!dos_call(&r) || !memchr(block->canonical, 0, PATH_CAP) ||
        block->canonical[1] != ':') return -1;
    strcpy(out, block->canonical);
    return 0;
}

static const char *base_name(const char *p)
{
    const char *b = p;
    for (; *p; ++p) if (*p == '/' || *p == '\\' || *p == ':') b = p + 1;
    return b;
}

static int beside(char out[PATH_CAP], const char *program, const char *name)
{
    size_t n = (size_t)(base_name(program) - program), m = strlen(name);
    if (n + m >= PATH_CAP) return -1;
    memcpy(out, program, n);
    memcpy(out + n, name, m + 1);
    return 0;
}

static int default_output(char out[PATH_CAP], const char *src, const char *ext)
{
    const char *base = base_name(src), *dot = NULL;
    for (const char *p = base; *p; ++p) if (*p == '.') dot = p;
    size_t n = dot ? (size_t)(dot - base) : strlen(base);
    char name[PATH_CAP];
    if (!n || n + strlen(ext) >= sizeof name) return -1;
    memcpy(name, base, n); strcpy(name + n, ext);
    return canonical(name, out);
}

static void farptr(uint8_t *p, unsigned offset)
{
    p[0] = (uint8_t)offset; p[1] = (uint8_t)(offset >> 8);
    p[2] = (uint8_t)segment; p[3] = (uint8_t)(segment >> 8);
}

/* Child argv parser strips double quotes, does not interpret backslashes.
 * Keep one leading space as DOS expects; reject unrepresentable arguments. */
static int make_tail(uint8_t tail[128], const char *const args[])
{
    size_t n = 0;
    for (; *args; ++args) {
        const char *p = *args;
        size_t len = strlen(p);
        int quote = !len || strchr(p, ' ') || strchr(p, '\t');
        if (strchr(p, '"') || strchr(p, '\n') || strchr(p, '\r') ||
            1u + len + 2u*(unsigned)quote > TAIL_CAP - n) return -1;
        tail[1 + n++] = ' ';
        if (quote) tail[1 + n++] = '"';
        memcpy(tail + 1 + n, p, len); n += len;
        if (quote) tail[1 + n++] = '"';
    }
    tail[0] = (uint8_t)n; tail[1+n] = '\r';
    return 0;
}

static int execute(const char *path, const char *const args[])
{
    if (strlen(path) >= sizeof block->path) return 1;
    memset(block, 0, sizeof *block);
    if (make_tail(block->tail, args)) {
        puts("gcc: child command exceeds DOS command tail (126 bytes)");
        return 1;
    }
    strcpy(block->path, path);
    farptr(block->params + 2, offsetof(exec_block, tail));
    farptr(block->params + 6, offsetof(exec_block, fcb[0]));
    farptr(block->params + 10, offsetof(exec_block, fcb[1]));
    if (verbose) printf("gcc: %s %.*s\n", path, (int)block->tail[0], block->tail+1);
    union REGS r = {0};
    unsigned si = offsetof(exec_block, tail) + 1;
    for (unsigned i = 0; i < 2; ++i) {
        r.w.ax = 0x2901;
        r.w.si = (uint16_t)si;
        r.w.di = (uint16_t)(offsetof(exec_block, fcb) + i * sizeof block->fcb[0]);
        dos_call(&r);
        si = r.w.si;
    }
    r = (union REGS){0}; r.w.ax = 0x4b00;
    r.w.dx = offsetof(exec_block, path);
    r.w.bx = offsetof(exec_block, params);
    if (!dos_call(&r)) {
        printf("gcc: cannot EXEC %s (DOS error %u)\n", path, (unsigned)r.w.ax);
        return 1;
    }
    r = (union REGS){0}; r.w.ax = 0x4d00;
    int386(0x21, &r, &r);
    if (r.x.cflag || r.h.ah || r.h.al) {
        printf("gcc: %s failed (termination %u, exit %u)\n", path,
               (unsigned)r.h.ah, (unsigned)r.h.al);
        return 1;
    }
    return 0;
}

/* TCC's @file parser understands quoted tokens and escapes \\ and \". */
static int response_arg(FILE *f, const char *s)
{
    if (fputc('"', f) < 0) return -1;
    for (; *s; ++s) {
        if (*s == '\r' || *s == '\n') return -1;
        if ((*s == '\\' || *s == '"') && fputc('\\', f) < 0) return -1;
        if (fputc((unsigned char)*s, f) < 0) return -1;
    }
    return fputs("\"\n", f) < 0 ? -1 : 0;
}

/* TinyCC is a non-Windows build: use slash separators in paths it parses
 * itself and in its #line names. FDOS accepts both separators. */
static int response_path(FILE *f, const char *s)
{
    char path[PATH_CAP];
    if (strlen(s) >= sizeof path) return -1;
    strcpy(path, s);
    for (char *p = path; *p; ++p) if (*p == '\\') *p = '/';
    return response_arg(f, path);
}

static int response_file(const char *name, const char *inc, const char *src,
                         const char *dst, const char *const *pp, unsigned npp)
{
    FILE *f = fopen(name, "wb");
    if (!f) return -1;
    /* -P1 emits #line without TCC's include-stack flags (GCC 2.95 rejects
     * unmatched enter/leave markers). Keep source locations. */
    const char *const args[] = {"-E", "-P1", "-nostdinc", "-D__GCC295__",
        "-D__GNUC__=2", "-D__GNUC_MINOR__=95", "-I", NULL};
    int bad = 0;
    for (unsigned i = 0; args[i] && !bad; ++i) bad = response_arg(f, args[i]);
    if (!bad) bad = response_path(f, inc);
    for (unsigned i = 0; i < npp && !bad; ++i) {
        if (!strcmp(pp[i], "-I") || !strcmp(pp[i], "-include")) {
            bad = response_arg(f, pp[i]);
            if (!bad) { ++i; bad = i >= npp || response_path(f, pp[i]); }
        } else if (!strcmp(pp[i], "-D") || !strcmp(pp[i], "-U")) {
            bad = response_arg(f, pp[i]);
            if (!bad) { ++i; bad = i >= npp || response_arg(f, pp[i]); }
        } else if (!strncmp(pp[i], "-I", 2)) {
            bad = response_arg(f, "-I") || response_path(f, pp[i]+2);
        } else bad = response_arg(f, pp[i]);
    }
    if (!bad) bad = response_path(f, src) || response_arg(f, "-o") || response_path(f, dst);
    if (fclose(f)) bad = 1;
    return bad ? -1 : 0;
}

static uint16_t le16(const unsigned char *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)le16(p) | ((uint32_t)le16(p+2) << 16);
}
static int read_at(FILE *f, uint32_t size, uint32_t off, void *p, uint32_t n)
{
    return off <= size && n <= size - off && !fseek(f,(long)off,SEEK_SET) &&
           fread(p,1,n,f)==n;
}
/* fkas may legally assemble an empty input to ET_REL. Default executable
 * mode must not report success without a global Thumb main function. */
static int has_main(const char *name)
{
    FILE *f = fopen(name,"rb");
    if (!f) return 0;
    int ok = 0;
    if (fseek(f,0,SEEK_END)) goto done;
    long length = ftell(f);
    if (length < 52 || (uint64_t)length > INT32_MAX) goto done;
    uint32_t size = (uint32_t)length;
    unsigned char h[52], sh[40], st[40], sym[16];
    if (!read_at(f,size,0,h,sizeof h) || memcmp(h,"\177ELF\1\1\1",7) ||
        le16(h+16)!=1 || le16(h+18)!=40 || le16(h+46)!=40) goto done;
    uint32_t table=le32(h+32), count=le16(h+48);
    if (!count || table>size || count>(size-table)/40u) goto done;
    for (uint32_t i=1; i<count; ++i) {
        if (!read_at(f,size,table+40u*i,sh,40)) goto done;
        if (le32(sh+4)!=2) continue;
        uint32_t off=le32(sh+16), bytes=le32(sh+20), link=le32(sh+24);
        if (link>=count || le32(sh+36)!=16 || bytes%16 || off>size || bytes>size-off ||
            !read_at(f,size,table+40u*link,st,40) || le32(st+4)!=3) goto done;
        uint32_t strings=le32(st+16), len=le32(st+20);
        if (strings>size || len>size-strings) goto done;
        for (uint32_t j=0;j<bytes;j+=16) {
            if (!read_at(f,size,off+j,sym,16)) goto done;
            uint32_t index=le32(sym), sec=le16(sym+14);
            if (sym[12]!=0x12 || !sec || sec>=count || !(le32(sym+4)&1) ||
                index>len || len-index<5) continue;
            char id[5];
            if (!read_at(f,size,strings+index,id,5)) goto done;
            if (!memcmp(id,"main",5)) { ok=1; goto done; }
        }
    }
done:
    fclose(f);
    return ok;
}

static int publish(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    if (fseek(in, 0, SEEK_END)) { fclose(in); return -1; }
    long size = ftell(in);
    if (size <= 0 || fseek(in, 0, SEEK_SET)) { fclose(in); return -1; }
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[512];
    int bad = 0;
    while (size > 0) {
        size_t n = size > (long)sizeof buf ? sizeof buf : (size_t)size;
        if (fread(buf, 1, n, in) != n || fwrite(buf, 1, n, out) != n) { bad = 1; break; }
        size -= (long)n;
    }
    if (fclose(in)) bad = 1;
    if (fclose(out)) bad = 1;
    if (bad) remove(dst);
    return bad ? -1 : 0;
}

/* Private temporary directory with short absolute paths for cc1. */
static int temp_dir(char drive, char out[PATH_CAP])
{
    for (unsigned i = 0; i < 1000; ++i) {
        snprintf(out, PATH_CAP, "%c:\\G%04u", drive, i);
        if (access(out,0) == 0) continue;
        if (mkdir(out, 0) == 0) return 0;
        return -1;
    }
    return -1;
}
static void remove_dir(const char *path)
{
    strcpy(block->path, path);
    union REGS r = {0}; r.h.ah = 0x3a;
    r.w.dx = offsetof(exec_block, path);
    if (!dos_call(&r)) printf("gcc: could not remove temporary directory %s\n", path);
}

static int usage(void)
{
    puts("Usage: gcc [-O0|-O1|-O2|-O3|-Os] [-E|-S|-c] [-I dir] [-D name] [-U name] [-w] [-v] input.c [-o output]");
    puts("Single C translation unit: default emits standalone Frank ELF; -c emits a linkable object.");
    puts("Place CC1.EXE (or CC1.ELF), FKAS.COM and INCLUDE beside GCC.COM; TCC.COM beside GCC.COM or in \\TCC.");
    return 1;
}

static int run(int argc, char **argv)
{
    const char *opt = "-O2", *input = NULL, *output = NULL;
    const char *pp[MAX_PP]; unsigned npp = 0;
    int stop = 0, quiet = 0;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(); return 0; }
        if (!strcmp(a,"-o") && i+1 < argc && !output) output = argv[++i];
        else if (!strcmp(a,"-E") || !strcmp(a,"-S") || !strcmp(a,"-c")) {
            if (stop && stop != a[1]) return usage();
            stop = a[1];
        } else if (!strcmp(a,"-O0") || !strcmp(a,"-O1") || !strcmp(a,"-O2") || !strcmp(a,"-O3") || !strcmp(a,"-Os")) opt = a;
        else if (!strcmp(a,"-v")) verbose = 1;
        else if (!strcmp(a,"-w")) quiet = 1;
        else if (!strcmp(a,"-g")) { /* upstream ignores debug information */ }
        else if (!strncmp(a,"-I",2) || !strncmp(a,"-D",2) || !strncmp(a,"-U",2) || !strcmp(a,"-include")) {
            if (npp >= MAX_PP - 1) return usage();
            pp[npp++] = a;
            if (!a[2] || !strcmp(a,"-include")) {
                if (i+1 >= argc) return usage();
                pp[npp++] = argv[++i];
            }
        } else if (a[0]!='-' && !input) input = a;
        else return usage();
    }
    if (!input) return usage();
    size_t inlen = strlen(input);
    if (inlen < 3 || input[inlen-2] != '.' ||
        (input[inlen-1] != 'c' && input[inlen-1] != 'C')) return usage();

    char src[PATH_CAP], dst[PATH_CAP], driver[PATH_CAP];
    char cc1[PATH_CAP], tcc[PATH_CAP], fkas[PATH_CAP], inc[PATH_CAP], probe[PATH_CAP];
    const char *ext = stop=='E' ? ".i" : stop=='S' ? ".s" : stop=='c' ? ".o" : ".elf";
    if (canonical(input, src) || canonical(argv[0], driver) ||
        (output ? canonical(output, dst) : default_output(dst, src, ext))) {
        puts("gcc: cannot canonicalize input, output or executable path"); return 1;
    }
    if (!strcasecmp(src, dst) || !strcasecmp(driver,dst)) {
        puts("gcc: output must differ from input and compiler"); return 1;
    }
    if (beside(cc1,driver,"CC1.EXE") || beside(tcc,driver,"TCC.COM") ||
        beside(fkas,driver,"FKAS.COM") || beside(inc,driver,"INCLUDE") ||
        beside(probe,driver,"INCLUDE\\FK.H")) return 1;
    if (access(cc1,0) && beside(cc1,driver,"CC1.ELF")) return 1;
    if (access(tcc,0)) snprintf(tcc,sizeof tcc,"%c:\\TCC\\TCC.COM",driver[0]);
    if (access(src,0) || access(tcc,0) || access(probe,0) ||
        (stop!='E' && access(cc1,0)) || (stop!='E' && stop!='S' && access(fkas,0))) {
        printf("gcc: missing input or tool/header (input=%s, tcc=%s, cc1=%s, fkas=%s, include=%s)\n",src,tcc,cc1,fkas,inc);
        return 1;
    }
    if (!strcasecmp(dst,cc1) || !strcasecmp(dst,tcc) || !strcasecmp(dst,fkas)) {
        puts("gcc: output must not overwrite a compiler tool"); return 1;
    }
    char tmp[PATH_CAP], ip[PATH_CAP], sp[PATH_CAP], op[PATH_CAP], rp[PATH_CAP], at[PATH_CAP+1];
    if (temp_dir(src[0],tmp)) { puts("gcc: cannot create temporary directory"); return 1; }
    strcpy(ip,tmp); strcat(ip,"\\A.I"); strcpy(sp,tmp); strcat(sp,"\\A.S");
    strcpy(op,tmp); strcat(op,"\\A.O"); strcpy(rp,tmp); strcat(rp,"\\A.RSP");
    snprintf(at,sizeof at,"@%s",rp);
    int rc = 1;
    if (response_file(rp,inc,src,ip,pp,npp)) { puts("gcc: cannot write preprocessor response file"); goto done; }
    const char *const targs[] = {at,NULL};
    puts("gcc: preprocess");
    if (execute(tcc,targs)) goto done;
    if (stop=='E') { rc = publish(ip,dst)!=0; goto done; }
    /* Keep all five upstream optimizer workarounds. The optional explicit
     * -fomit-frame-pointer is omitted to fit the 126-byte DOS command tail. */
    const char *cargs[16]; unsigned n = 0;
    cargs[n++]="-quiet"; cargs[n++]=opt;
    if (strcmp(opt,"-O0")) {
        cargs[n++]="-fno-gcse";
        cargs[n++]="-fno-strength-reduce";
        cargs[n++]="-fno-rerun-loop-opt";
        cargs[n++]="-fno-regmove";
        cargs[n++]="-fno-caller-saves";
    }
    if (quiet) cargs[n++]="-w";
    cargs[n++]=ip; cargs[n++]="-o"; cargs[n++]=sp; cargs[n]=NULL;
    puts("gcc: compile");
    if (execute(cc1,cargs)) goto done;
    if (stop=='S') { rc = publish(sp,dst)!=0; goto done; }
    const char *aargs[6]; n=0;
    if (stop!='c') aargs[n++]="--standalone";
    aargs[n++]=sp; aargs[n++]="-o"; aargs[n++]=op; aargs[n]=NULL;
    puts("gcc: assemble");
    if (execute(fkas,aargs)) goto done;
    if (stop!='c' && !has_main(op)) { puts("gcc: no global Thumb main in assembled ELF"); goto done; }
    rc = publish(op,dst)!=0;
done:
    remove(rp); remove(ip); remove(sp); remove(op); remove_dir(tmp);
    if (!rc) printf("gcc: %s\n",dst);
    else puts("gcc: failed");
    return rc;
}

int main(int argc, char **argv)
{
    block = dos_alloc_low(sizeof *block);
    if (!block) { puts("gcc: no low memory for DOS EXEC"); return 1; }
    segment = dos_ptr_segment(block);
    int rc = segment ? run(argc,argv) : 1;
    dos_free_low(block);
    return rc;
}
