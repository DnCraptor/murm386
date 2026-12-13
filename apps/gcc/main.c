/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dos.h"
#include "dos_mem.h"
#include "dos_spawn.h"
#include "direct.h"
#include "io.h"
#include "native_process.h"

#define PATH_CAP DOS_SPAWN_PATH_CAP
#define MAX_PP 64u

static native_dos_process_requirements requirements = {
    .struct_size = sizeof(native_dos_process_requirements),
    .native_stack_size = 16u * 1024u,
};
native_dos_process_requirements *__native_dos_process_requirements(void)
{
    return &requirements;
}

static int verbose;

static int canonical(const char *path, char out[PATH_CAP])
{
    return dos_canonical_path(path, out);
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

static int execute(const char *path, const char *const args[])
{
    if (verbose) {
        printf("gcc: %s", path);
        for (unsigned i = 0; args[i]; ++i) printf(" [%s]", args[i]);
        puts("");
    }
    /* Match the DOS EXEC command-tail accounting, so long TEMP paths
     * fail with an actionable message rather than an opaque local error. */
    size_t tail_len = 0;
    for (unsigned i = 0; args[i]; ++i) {
        const char *a = args[i];
        size_t len = strlen(a);
        tail_len += 1u + len + ((!len || strchr(a, ' ') || strchr(a, '\t')) ? 2u : 0u);
    }
    if (tail_len > 126u) {
        printf("gcc: DOS command tail too long (%u bytes); use a shorter TEMP path\n",
               (unsigned)tail_len);
        return 1;
    }
    dos_spawn_result result;
    if (dos_spawnv(path, args, &result)) {
        printf("gcc: cannot EXEC %s (DOS error %u; 0 = local failure)\n",
               path, (unsigned)result.dos_error);
        return 1;
    }
    if (result.termination_type || result.exit_code) {
        printf("gcc: %s failed (termination %u, exit %u)\n", path,
               (unsigned)result.termination_type, (unsigned)result.exit_code);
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

/* Honor the DOS environment. Keep the private directory and CC1's file
 * names short: two absolute file names must fit in the 126-byte tail. */
static int temp_dir(char drive, char out[PATH_CAP])
{
    char value[PATH_CAP], root[PATH_CAP];
    int rc = dos_getenv_copy("TEMP", value, sizeof value);
    if (rc < 0) { puts("gcc: invalid or oversized TEMP"); return -1; }
    if (rc || !*value) {
        rc = dos_getenv_copy("TMP", value, sizeof value);
        if (rc < 0) { puts("gcc: invalid or oversized TMP"); return -1; }
    }
    if (rc || !*value)
        snprintf(value, sizeof value, "%c:\\TEMP", drive);
    if (canonical(value, root)) {
        printf("gcc: invalid temporary path: %s\n", value);
        return -1;
    }
    size_t n = strlen(root);
    while (n > 3 && (root[n-1]=='\\' || root[n-1]=='/')) root[--n]=0;
    if (n <= 3 || n + sizeof "\\G0\\U000.O" > PATH_CAP) {
        printf("gcc: TEMP must be a non-root directory with a short path: %s\n", root);
        return -1;
    }
    if (access(root,0) && mkdir(root,0)) {
        printf("gcc: cannot create TEMP directory: %s\n", root);
        return -1;
    }
    static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    /* G0..GZ, H0..HZ, ..., F0..FZ. Never reuse an existing directory. */
    for (unsigned i = 0; i < 26u * 36u; ++i) {
        memcpy(out, root, n); out[n] = '\\';
        out[n+1] = 'A' + (6u + i / 36u) % 26u;
        out[n+2] = digits[i % 36u]; out[n+3] = 0;
        if (access(out,0) == 0) continue;
        if (mkdir(out, 0) == 0) return 0;
        printf("gcc: cannot create temporary directory: %s\n", out);
        return -1;
    }
    printf("gcc: no free temporary directory name in %s\n", root);
    return -1;
}
static void remove_dir(const char *path)
{
    char *low = dos_alloc_low(PATH_CAP);
    if (!low) { printf("gcc: could not remove temporary directory %s\n", path); return; }
    uint16_t seg = dos_ptr_segment(low);
    if (seg) {
        strcpy(low, path);
        union REGS r = {0}; r.h.ah = 0x3a;
        struct SREGS sr;
        segread(&sr); sr.ds = seg;
        int386x(0x21, &r, &r, &sr);
        if (r.x.cflag) printf("gcc: could not remove temporary directory %s\n", path);
    }
    dos_free_low(low);
}

#define MAX_LINK_ITEMS 64u
#define MAX_DRIVER_ARGS 256u
#define MAX_RESPONSE_BYTES 16384u

enum input_kind { INPUT_C, INPUT_ASM, INPUT_OBJECT, INPUT_ARCHIVE, INPUT_LIBDIR, INPUT_LIBRARY };
struct link_item {
    enum input_kind kind;
    char path[PATH_CAP];
    char object[PATH_CAP]; /* only for temporary output from C or ASM */
};
/* Kept in the driver's own BSS, not on the small native process stack. */
static struct link_item items[MAX_LINK_ITEMS];

/* Only the additional optimization switches of the pinned GCC 2.95.3
 * Thumb compiler. Do not forward arbitrary CC1 options (e.g. output paths). */
static const char *const cc1_opt_names[] = {
    "cse-follow-jumps", "cse-skip-blocks", "expensive-optimizations",
    "rerun-cse-after-loop", "force-mem"
};
#define CC1_OPT_COUNT (sizeof cc1_opt_names / sizeof cc1_opt_names[0])

static int cc1_opt_index(const char *arg)
{
    if (strncmp(arg,"-f",2)) return -1;
    const char *name=arg+2;
    if (!strncmp(name,"no-",3)) name+=3;
    for (unsigned i=0; i<CC1_OPT_COUNT; ++i)
        if (!strcmp(name,cc1_opt_names[i])) return (int)i;
    return -1;
}

/* Four of the five upstream workarounds are already OFF at -O1 in the
 * pinned Thumb backend. Omit their redundant spelling only when extra
 * switches were requested, to make room in the DOS command tail. */
static unsigned cc1_build_args(const char **args, const char *opt,
                               int show_progress, int quiet,
                               const char *const extra[CC1_OPT_COUNT],
                               const char *ip, const char *sp)
{
    unsigned n=0;
    int have_extra=0;
    for (unsigned i=0; i<CC1_OPT_COUNT; ++i)
        if (extra[i]) have_extra=1;
    if (!show_progress) args[n++]="-quiet";
    args[n++]=opt;
    if (strcmp(opt,"-O0")) {
        if (strcmp(opt,"-O1") || !have_extra) {
            args[n++]="-fno-gcse"; args[n++]="-fno-strength-reduce";
            args[n++]="-fno-rerun-loop-opt"; args[n++]="-fno-regmove";
        }
        args[n++]="-fno-caller-saves";
    }
    for (unsigned i=0; i<CC1_OPT_COUNT; ++i)
        if (extra[i]) args[n++]=extra[i];
    if (quiet) args[n++]="-w";
    args[n++]=ip; args[n++]="-o"; args[n++]=sp; args[n]=NULL;
    return n;
}

static int usage(void)
{
    puts("Usage: gcc [-O0|-O1|-O2|-O3|-Os] [-E|-S|-c] [-I dir] [-D name] [-U name] [-w] [-v] input... [-L dir] [-l name] [-o output]");
    puts("Inputs: .c, .s, .o, .a; -E/-S/-c take one input. Default links a standalone Frank ELF.");
    puts("Multiple inputs default to a.elf. @file expands quoted whitespace-separated options (one file, no nesting).");
    puts("Tools TCC, CC1 and FKAS: current directory, then PATH. Set GCC_INCLUDE for Frank headers.");
    puts("CC1 options: -f[no-]cse-follow-jumps, cse-skip-blocks, expensive-optimizations,");
    puts("             rerun-cse-after-loop, force-mem (each with -f or -fno-).");
    return 1;
}

static int input_type(const char *path, enum input_kind *kind)
{
    const char *ext = NULL;
    for (const char *p = base_name(path); *p; ++p) if (*p == '.') ext = p;
    if (!ext) return -1;
    if (!strcasecmp(ext, ".c")) *kind = INPUT_C;
    else if (!strcasecmp(ext, ".s")) *kind = INPUT_ASM;
    else if (!strcasecmp(ext, ".o")) *kind = INPUT_OBJECT;
    else if (!strcasecmp(ext, ".a")) *kind = INPUT_ARCHIVE;
    else return -1;
    return 0;
}

static int find_headers(const char *driver, char inc[PATH_CAP])
{
    char probe[PATH_CAP], env_inc[PATH_CAP];
    int irc = dos_getenv_copy("GCC_INCLUDE", env_inc, sizeof env_inc);
    if (irc < 0) { puts("gcc: invalid or oversized GCC_INCLUDE"); return 1; }
    if (!irc && *env_inc) {
        if (canonical(env_inc, inc)) { puts("gcc: invalid GCC_INCLUDE path"); return 1; }
    } else {
        snprintf(inc, PATH_CAP, "%c:\\GCC\\INCLUDE", driver[0]);
        if (snprintf(probe, sizeof probe, "%s\\FK.H", inc) >= (int)sizeof probe) return 1;
        if (access(probe, 0) && beside(inc, driver, "INCLUDE")) return 1;
    }
    if (snprintf(probe, sizeof probe, "%s\\FK.H", inc) >= (int)sizeof probe || access(probe, 0)) {
        printf("gcc: Frank headers not found in %s; set GCC_INCLUDE\n", inc); return 1;
    }
    return 0;
}

static int link_response(const char *name, const char *out, unsigned count)
{
    FILE *f = fopen(name, "wb");
    if (!f) return -1;
    /* Keep relocations and unresolved Frank imports. Allocate COMMON only
     * after merging all translation units; never inject a DOS CRT/libc. */
    const char *const flags[] = {"-r", "-nostdlib", "-static", "-Wl,-d", "-o", NULL};
    int bad = 0;
    for (unsigned i = 0; flags[i] && !bad; ++i) bad = response_arg(f, flags[i]);
    if (!bad) bad = response_path(f, out);
    for (unsigned i = 0; i < count && !bad; ++i) {
        const struct link_item *it = &items[i];
        if (it->kind == INPUT_LIBRARY)
            bad = response_arg(f, "-l") || response_arg(f, it->path);
        else if (it->kind == INPUT_LIBDIR)
            bad = response_arg(f, "-L") || response_path(f, it->path);
        else
            bad = response_path(f, it->object[0] ? it->object : it->path);
    }
    if (fclose(f)) bad = 1;
    return bad ? -1 : 0;
}

static int run(int argc, char **argv)
{
    const char *opt = "-O2", *output = NULL;
    const char *cc1_extra[CC1_OPT_COUNT] = {0};
    const char *pp[MAX_PP]; unsigned npp = 0, count = 0, files = 0;
    unsigned cfiles = 0, asmfiles = 0, libs = 0;
    int stop = 0, quiet = 0;
    verbose = 0;
    memset(items, 0, sizeof items);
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
        else if (!strncmp(a,"-f",2)) {
            int index=cc1_opt_index(a);
            if (index<0) { printf("gcc: unsupported CC1 option: %s\n",a); return 1; }
            cc1_extra[index]=a; /* last occurrence wins */
        }
        else if (!strncmp(a,"-I",2) || !strncmp(a,"-D",2) || !strncmp(a,"-U",2) || !strcmp(a,"-include")) {
            if (npp >= MAX_PP - 1) return usage();
            pp[npp++] = a;
            if (!a[2] || !strcmp(a,"-include")) {
                if (i+1 >= argc) return usage();
                pp[npp++] = argv[++i];
            }
        } else if (!strncmp(a,"-L",2) || !strncmp(a,"-l",2)) {
            if (count == MAX_LINK_ITEMS) return usage();
            const char *value = a+2;
            if (!*value && i+1 < argc) value = argv[++i];
            if (!*value || strlen(value) >= PATH_CAP) return usage();
            struct link_item *it = &items[count++];
            it->kind = a[1]=='L' ? INPUT_LIBDIR : INPUT_LIBRARY;
            if (it->kind == INPUT_LIBDIR) {
                if (canonical(value, it->path)) { printf("gcc: invalid library directory: %s\n", value); return 1; }
            } else strcpy(it->path, value);
            ++libs;
        } else if (a[0]!='-' && a[0]!='@') {
            if (count == MAX_LINK_ITEMS) return usage();
            struct link_item *it = &items[count++];
            if (input_type(a, &it->kind)) { printf("gcc: unsupported input: %s\n", a); return 1; }
            if (canonical(a, it->path) || access(it->path,0)) {
                printf("gcc: input not found or invalid: %s\n", a); return 1;
            }
            ++files;
            if (it->kind == INPUT_C) ++cfiles;
            if (it->kind == INPUT_ASM) ++asmfiles;
        } else return usage();
    }
    if (!files) return usage();
    if (stop && (files != 1 || libs ||
        ((stop=='E' || stop=='S') ? cfiles != 1 : cfiles+asmfiles != 1))) return usage();

    char dst[PATH_CAP], driver[PATH_CAP];
    char cc1[PATH_CAP] = {0}, tcc[PATH_CAP] = {0}, fkas[PATH_CAP] = {0}, inc[PATH_CAP];
    const char *ext = stop=='E' ? ".i" : stop=='S' ? ".s" : stop=='c' ? ".o" : ".elf";
    unsigned first = 0;
    while (items[first].kind == INPUT_LIBDIR || items[first].kind == INPUT_LIBRARY) ++first;
    /* Preserve the old fast path for exactly one C or assembly file. */
    int link = !stop && (files != 1 || libs || cfiles+asmfiles != 1);
    if (canonical(argv[0], driver) ||
        (output ? canonical(output, dst) :
         files == 1 ? default_output(dst, items[first].path, ext) : canonical("a.elf", dst))) {
        puts("gcc: cannot canonicalize output or executable path"); return 1;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (items[i].kind <= INPUT_ARCHIVE && !strcasecmp(items[i].path, dst)) {
            puts("gcc: output must differ from every input"); return 1;
        }
    }
    if (!strcasecmp(driver,dst)) { puts("gcc: output must differ from compiler"); return 1; }
    if ((cfiles || link) && dos_find_program("TCC", tcc)) {
        puts("gcc: TCC not found in current directory/PATH"); return 1;
    }
    if (cfiles && stop!='E' && dos_find_program("CC1", cc1)) {
        puts("gcc: CC1 not found in current directory/PATH"); return 1;
    }
    if ((cfiles || asmfiles) && stop!='E' && stop!='S' && dos_find_program("FKAS", fkas)) {
        puts("gcc: FKAS not found in current directory/PATH"); return 1;
    }
    if (cfiles && find_headers(driver, inc)) return 1;
    if ((*tcc && !strcasecmp(dst,tcc)) || (*cc1 && !strcasecmp(dst,cc1)) ||
        (*fkas && !strcasecmp(dst,fkas))) {
        puts("gcc: output must not overwrite a compiler tool"); return 1;
    }
    char tmp[PATH_CAP], ip[PATH_CAP], sp[PATH_CAP], op[PATH_CAP], rp[PATH_CAP], at[PATH_CAP+1];
    if (temp_dir(items[first].path[0],tmp)) { puts("gcc: cannot create temporary directory"); return 1; }
    /* CC1 and FKAS accept explicit input/output names without extensions. */
    strcpy(ip,tmp); strcat(ip,"\\I"); strcpy(sp,tmp); strcat(sp,"\\S");
    strcpy(op,tmp); strcat(op,"\\A.O"); strcpy(rp,tmp); strcat(rp,"\\A.RSP");
    snprintf(at,sizeof at,"@%s",rp);
    const char *const targs[] = {at,NULL};
    int rc = 1;
    for (unsigned i = 0; i < count; ++i) {
        struct link_item *it = &items[i];
        if (it->kind != INPUT_C && it->kind != INPUT_ASM) continue;
        const char *assembly = it->path;
        if (it->kind == INPUT_C) {
            remove(ip); remove(sp);
            if (response_file(rp,inc,it->path,ip,pp,npp)) { puts("gcc: cannot write preprocessor response file"); goto done; }
            printf("gcc: preprocess %s\n",it->path);
            if (execute(tcc,targs)) goto done;
            if (stop=='E') { rc = publish(ip,dst)!=0; goto done; }
            const char *cargs[11u + CC1_OPT_COUNT + 1u];
            cc1_build_args(cargs,opt,verbose,quiet,cc1_extra,ip,sp);
            printf("gcc: compile %s %s\n",opt,it->path);
            int cc_rc = execute(cc1,cargs);
            if (verbose) puts("");
            if (cc_rc) goto done;
            if (stop=='S') { rc = publish(sp,dst)!=0; goto done; }
            assembly = sp;
        }
        const char *aargs[6]; unsigned n=0;
        if (!stop && !link) aargs[n++]="--standalone";
        strcpy(it->object, tmp);
        snprintf(it->object + strlen(tmp), PATH_CAP - strlen(tmp), "\\U%03u.O", i);
        aargs[n++]=assembly; aargs[n++]="-o"; aargs[n++]=it->object; aargs[n]=NULL;
        printf("gcc: assemble %s\n",it->path);
        if (execute(fkas,aargs)) goto done;
        if (!link) {
            if (!stop && !has_main(it->object)) { puts("gcc: no global Thumb main in assembled ELF"); goto done; }
            rc = publish(it->object,dst)!=0;
            goto done;
        }
    }
    if (link_response(rp,op,count)) { puts("gcc: cannot write linker response file"); goto done; }
    puts("gcc: link");
    if (execute(tcc,targs)) goto done;
    if (!has_main(op)) { puts("gcc: no global Thumb main in linked ELF"); goto done; }
    rc = publish(op,dst)!=0;
done:
    remove(rp); remove(ip); remove(sp); remove(op);
    for (unsigned i=0; i<count; ++i) if (items[i].object[0]) remove(items[i].object);
    remove_dir(tmp);
    if (!rc) printf("gcc: %s\n",dst);
    else puts("gcc: failed");
    return rc;
}

/* DOS command tails are limited to 126 bytes. Accept one bounded response
 * file; use DOS-style literal backslashes and double quotes for spaces. */
static int expand_response(const char *name, char **storage, char **args, int *argc)
{
    FILE *f = fopen(name,"rb");
    if (!f) return -1;
    if (fseek(f,0,SEEK_END)) { fclose(f); return -1; }
    long size = ftell(f);
    if (size < 0 || (unsigned long)size > MAX_RESPONSE_BYTES || fseek(f,0,SEEK_SET)) { fclose(f); return -1; }
    char *buf = malloc((size_t)size+1);
    if (!buf) { fclose(f); return -1; }
    int bad = fread(buf,1,(size_t)size,f)!=(size_t)size;
    if (fclose(f)) bad=1;
    if (bad || memchr(buf,0,(size_t)size)) { free(buf); return -1; }
    buf[size]=0; *storage=buf;
    char *r=buf, *w=buf;
    while (*r) {
        while (*r==' ' || *r=='\t' || *r=='\r' || *r=='\n') ++r;
        /* Frank response files allow comments at token boundaries. */
        if (*r=='#') {
            while (*r && *r!='\r' && *r!='\n') ++r;
            continue;
        }
        if (!*r) break;
        if (*argc >= (int)MAX_DRIVER_ARGS-1) return -1;
        char *start=w;
        int quoted=0;
        while (*r) {
            char ch=*r++;
            if (ch=='"') { quoted=!quoted; continue; }
            if (!quoted && (ch==' ' || ch=='\t' || ch=='\r' || ch=='\n')) break;
            *w++=ch;
        }
        if (quoted || w==start || *start=='@') return -1;
        /* w can equal r only when r points just after a delimiter. */
        *w++=0;
        args[(*argc)++]=start;
    }
    return 0;
}

int main(int argc, char **argv)
{
    char *args[MAX_DRIVER_ARGS], *storage=NULL;
    int n=0, rc=1;
    for (int i=0;i<argc;++i) {
        if (i && argv[i][0]=='@') {
            if (storage || !argv[i][1] || expand_response(argv[i]+1,&storage,args,&n)) {
                puts("gcc: cannot expand response file (one file, 16 KiB maximum, no nested @files)"); goto done;
            }
        } else {
            if (n >= (int)MAX_DRIVER_ARGS-1) { puts("gcc: too many arguments"); goto done; }
            args[n++]=argv[i];
        }
    }
    args[n]=NULL;
    rc=run(n,args);
done:
    free(storage);
    return rc;
}
