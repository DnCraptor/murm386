/* Frank DEV Commander for Murm386. SPDX-License-Identifier: GPL-3.0-or-later */
#include "rt.h"
#include "run.h"
#include "lang.h"
#include "fs.h"
#include "screen.h"
#include "ui.h"
#include "ide.h"

#define CAP PROGRAM_PATH
#define RSP_LIMIT 16384
#define NARGS 64

static bool ext(const char *file, const char *suffix) {
    const char *p = last_dot(file);
    return p && !strcasecmp(p,suffix);
}

static bool source(const char *p) {
    return ext(p,".c") || ext(p,".rsp") || ext(p,".s") || ext(p,".asm");
}

bool dev_file(const char *p) {
    return source(p) || ext(p,".o") || ext(p,".lua") || lang_by_path(p);
}

/* In-place tokenization compatible with the native loader. No shell
 * expansion when running a file from the panel or IDE. */
static int split(char *s, const char **v, int max) {
    int n = 0;
    while (*s) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (n == max) return -1;
        char *out = s;
        v[n++] = out;
        bool quoted = false;
        while (*s) {
            char c = *s++;
            if (c == '"') quoted = !quoted;
            else if (!quoted && (c == ' ' || c == '\t')) break;
            else *out++ = c;
        }
        if (quoted) return -1;
        *out = 0;
    }
    v[n] = NULL;
    return n;
}

struct run_state {
    char bindir[PROGRAM_PATH];
    bool last;                  /* FDC has nothing to do after the program */
    bool leaves;
    dev_back_t back;
};
#define S ((struct run_state *)fdc_block[FDC_RUN])
#define bindir (S->bindir)
FDC_STATE(struct run_state, FDC_RUN);
_Static_assert(sizeof S->back.cwd == FSX_PATH, "a path");

static int ended(const char *exe, const spawn_t *r, int bad) {
    if (bad) {
        if (r->error) fdc_printf("Cannot start %s (DOS error %u)\n",exe,r->error);
        else fdc_printf("Invalid or oversized arguments for %s\n",exe);
        return -1;
    }
    if (r->type) {
        fdc_printf("%s terminated (%u)\n",exe,r->type);
        return -1;
    }
    return r->code;
}

static int spawn(const char *exe, const char *const *v, uint16_t env) {
    spawn_t r;
    const int bad = dos_spawn(exe,v,env,&r);
    return ended(exe,&r,bad);
}

/* The program itself, not a tool for it: without FDC if it can be */
static int start(const char *exe, const char *const *v, uint16_t env) {
    if (S->last && fdc_leave(exe,v,env)) {
        S->leaves = true;
        return 0;
    }
    const int rc = spawn(exe,v,env);
    if (env) dos_free_low(env);
    return rc;
}

static int child(const char *exe, const char *const *args) {
    return spawn(exe,args,0);
}

/* The Frank libc supplies its own getenv. The loader consumes this
 * per-EXEC hint, leaving the parent DOS environment and argv untouched. */
static int script_child(const lang_t *l,const char *exe,const char **args) {
    if (!ext(exe,".elf")) return start(exe,args,0);
    unsigned kb=l->stack_kb<64 ? 64 : l->stack_kb;
    if (kb>512) { fdc_puts("Requested script stack exceeds 512 KiB"); return -1; }
    char block[32]={0};
    snprintf(block,sizeof block,"FRANK_SCRIPT_KB=%u",kb);
    uint16_t seg=dos_alloc_low(sizeof block);
    if (!seg) { fdc_puts("No memory for script environment"); return -1; }
    phys_write((uint32_t)seg<<4,block,sizeof block);
    return start(exe,args,seg);
}

void dev_wait(int code, unsigned elapsed) {
    fdc_printf("\n[exit %d, %u.%03u s]  Press a key",code,elapsed/1000000,(elapsed/1000)%1000);
    screen_capture();
    kbd_key_t k;
    sys_key(&k,-1);
    fdc_puts("");
    screen_capture();
}

static bool beside(char *out, const char *dir, const char *name) {
    int n=snprintf(out,CAP,"%s\\%s",dir,name);
    return n>0 && n<(int)CAP && fdc_file(out);
}


/* Programs that FDC starts are in PATH, or where the archive of the programs
 * has FDLUA.COM and FDMEDIA.COM: C:\FDC, on the disk that DOS came from. */
void dev_init(void) {
    regs_t r={.ax=0x3305};
    fdc_int(0x21,&r);
    const unsigned drive=lo(r.dx);
    snprintf(bindir,sizeof bindir,"%c:\\FDC",drive && drive<=FSX_DRIVES ? 'A'+(int)drive-1 : 'C');
}

const char *dev_dir(void) { return bindir; }

static bool find_tool(const char *name,char *out) {
    return (*bindir && beside(out,bindir,name)) || !dos_find_program(name,out);
}

static bool media(const char *name) {
    static const char *const suff[]={".bmp",".gif",".png",".jpg",".jpeg",".jpe",".tga",
                                    ".wav",".mp3",".flac",".fla",".mod",NULL};
    for (int i=0;suff[i];++i) if (ext(name,suff[i])) return true;
    return false;
}

void dev_view(const char *path) {
    char tool[CAP],file[CAP];
    if (!media(path)) { cmdr_view(path); return; }
    if (!find_tool("FDMEDIA.COM",tool) || !fs_native(path,file,sizeof file)) {
        if (!ui_msg(&UI_DIALOG,"FDMEDIA.COM unavailable","Open in text/hex viewer?","View|Cancel"))
            cmdr_view(path);
        return;
    }
    const char *av[]={file,NULL};
    screen_user(true);
    unsigned start=dos_yield();
    int rc=child(tool,av);
    if (rc) dev_wait(rc,dos_yield()-start);
    else screen_capture();
}

static bool interpreter(const lang_t *l, char out[CAP]) {
    if (l->gcc) return find_tool("FKAS.COM",out);
    if (!l->elf || !l->elf[0]) return false;
    const char *file = l->elf;
    if (strchr(file,':') || file[0] == '/' || file[0] == '\\')
        return !dos_find_program(file,out);
    /* EXEC takes an SFN. The stock MicroPython ELF exceeds eight letters. */
    if (!strcasecmp(file,"micropython.elf")) {
        if (beside(out,lang_dir(),"MICROP~1.ELF") || beside(out,lang_dir(),"MICROPY.ELF") ||
            !dos_find_program("MICROP~1.ELF",out) || !dos_find_program("MICROPY.ELF",out)) return true;
        return false;
    }
    return beside(out,lang_dir(),file) || find_tool(file,out);
}

static bool headers(const char *tcc, char *inc) {
    char dir[CAP], probe[CAP];
    int env = dos_getenv_copy("GCC_INCLUDE",inc,CAP);
    if (env < 0) return false;
    if (!env && *inc) {
        if (!beside(probe,inc,"FK.H")) return false;
    } else {
        strcpy(dir,tcc);
        char *end = dir;
        for (char *p=dir; *p; p++) if (*p=='\\' || *p=='/') end=p;
        *end=0;
        snprintf(inc,CAP,"%c:\\GCC\\INCLUDE",tcc[0]);
        if (!beside(probe,inc,"FK.H") &&
            (snprintf(inc,CAP,"%s\\INCLUDE",dir)>=(int)CAP || !beside(probe,inc,"FK.H"))) return false;
    }
    for (char *p=inc; *p; p++) if (*p=='\\') *p='/';
    return true;
}

/* A text file for the compiler */
typedef struct { int fd, n; bool bad; char b[1024]; } out_t;
static void put_rest(out_t *o) {
    if (o->n && fdc_write(o->fd,o->b,o->n)!=o->n) o->bad=true;
    o->n=0;
}
static void put_char(out_t *o,char c) {
    if (o->n==(int)sizeof o->b) put_rest(o);
    o->b[o->n++]=c;
}
static void put(out_t *o,const char *s) { while (*s) put_char(o,*s++); }

/* Normalize the supplied FRANK response file without editing it. TCC.COM
 * does not recognize # comments. A project cannot select the output name,
 * consume another response file or replace the requested build mode. */
static bool project(out_t *out,const char *name) {
    int fd = fdc_open(name);
    if (fd < 0) return false;
    int len = fdc_length(fd);
    char *text = len>0 && len<=RSP_LIMIT ? malloc(len+1) : NULL;
    bool ok = text && fdc_read(fd,text,len)==len && !memchr(text,0,len);
    fdc_close(fd);
    if (!ok) { free(text); return false; }
    text[len]=0;
    bool quote=false;
    for (char *p=text; *p; p++) {
        if (!quote && *p=='#') {
            while (*p && *p!='\n') *p++=' ';
            if (!*p) break;
        }
        if (*p=='"') quote=!quote;
        if (*p=='\r' || *p=='\n') *p=' ';
    }
    const char *words[257];
    int n=split(text,words,256);
    ok = n>0;
    for (int i=0; ok && i<n; ++i) {
        const char *arg=words[i];
        if (!*arg || *arg=='@' || (*arg=='-' &&
            strncmp(arg,"-D",2) && strncmp(arg,"-U",2) && strncmp(arg,"-I",2) &&
            strcmp(arg,"-include") && strcmp(arg,"-w") && strncmp(arg,"-std=",5))) {
            fdc_printf("Unsupported project argument %s\n",arg);
            ok=false;
            break;
        }
        put_char(out,'"');
        for (; *arg; arg++) {
            if (*arg=='\\') put_char(out,'\\');
            put_char(out,*arg);
        }
        put(out,"\"\n");
    }
    free(text);
    return ok;
}

static bool reserve(const char *near, const char *suffix, char *path, char *native) {
    int fd;
    if (fs_temp(near,path,suffix,&fd)) {
        fdc_printf("Cannot create .%s in the source directory\n",suffix);
        path[0]=0;
        return false;
    }
    if (fdc_close(fd) || !fs_native(path,native,CAP)) {
        fs_unlink(path);
        path[0]=0;
        return false;
    }
    return true;
}

static int tcc(const char *path,const char *input,const char *output,enum build_mode mode,const char *extra) {
    char tool[CAP],inc[CAP],rsp[FSX_PATH],file[CAP],at[CAP+1];
    if (!find_tool("TCC.COM",tool)) { fdc_puts("TCC.COM not found on PATH"); return -1; }
    if (!headers(tool,inc)) { fdc_puts("Cannot find FK.H. Set GCC_INCLUDE to the Frank headers directory."); return -1; }
    if (!reserve(path,"RSP",rsp,file)) return -1;
    out_t *out=calloc(1,sizeof *out);
    int rc=-1;
    if (out && (out->fd=fdc_create(file))>=0) {
        put(out,"-nostdinc -nostdlib -D__FRANKDEV__ -D__RP2350__ -I\"");
        put(out,inc);
        put(out,mode==COMPILE ? "\"\n-c\n" : "\"\n-r -static -Wl,-d\n");
        if (extra) { put(out,extra); put(out,"\n"); }
        bool ok=true;
        if (ext(input,".rsp")) ok=project(out,input);
        else { put(out,"\""); put(out,input); put(out,"\"\n"); }
        put(out,"-o \"");
        put(out,output);
        put(out,"\"\n");
        put_rest(out);
        if (out->bad) ok=false;
        if (fdc_close(out->fd)) ok=false;
        if (ok) {
            snprintf(at,sizeof at,"@%s",fsx_name(file));
            const char *av[]={at,NULL};
            rc=child(tool,av);
        } else fdc_puts("Cannot prepare TCC response file");
    } else fdc_puts("Cannot open TCC response file");
    free(out);
    fs_unlink(rsp);
    return rc;
}

/* Save both DOS handles before redirecting compiler messages. The program
 * itself always inherits the original handles, including on a failed build. */
static int handle(unsigned ah,int from,int to) {
    regs_t r={.ax=(uint16_t)(ah<<8),.bx=(uint16_t)from,.cx=(uint16_t)to};
    fdc_int(0x21,&r);
    return r.carry ? -1 : r.ax;
}
typedef struct { int file, out, err; char path[FSX_PATH]; } capture_t;
static void stop_capture(capture_t *c,char *messages,size_t cap) {
    if (c->out>=0) { handle(0x46,c->out,1); fdc_close(c->out); }
    if (c->err>=0) { handle(0x46,c->err,2); fdc_close(c->err); }
    if (c->file>=0) {
        if (messages && cap && fdc_seek(c->file,0,0)==0) {
            int n=fdc_read(c->file,messages,cap-1);
            if (n>=0) messages[n]=0;
        }
        fdc_close(c->file);
        fs_unlink(c->path);
    }
}
static bool start_capture(capture_t *c,const char *near) {
    c->file=c->out=c->err=-1;
    if (fs_temp(near,c->path,"LOG",&c->file)) return false;
    c->out=handle(0x45,1,0); c->err=handle(0x45,2,0);
    if (c->out>=0 && c->err>=0 && handle(0x46,c->file,1)>=0 && handle(0x46,c->file,2)>=0) return true;
    stop_capture(c,NULL,0);
    return false;
}

static int compile(const char *path,const char *file,enum build_mode mode,
                   const lang_t *l,const char *out) {
    char tool[CAP];
    if ((l && l->gcc) || ext(file,".s") || ext(file,".asm")) {
        if (!find_tool("FKAS.COM",tool)) { fdc_puts("FKAS.COM not found"); return -1; }
        const char *av[]={"--standalone",file,"-o",out,NULL};
        return child(tool,av+(mode==COMPILE));
    }
    if (l && l->to_c) {
        if (!interpreter(l,tool)) { fdc_printf("Missing translator %s\n",l->elf ? l->elf : l->id); return -1; }
        char tmp[FSX_PATH],native[CAP],script[CAP];
        if (!fs_native(path,script,sizeof script) || !reserve(path,"C",tmp,native)) return -1;
        const char *av[]={script,native,NULL};
        const bool last=S->last;
        S->last=false;
        int rc=script_child(l,tool,av);
        S->last=last;
        if (!rc) rc=tcc(path,fsx_name(native),out,mode,l->cflags);
        fs_unlink(tmp);
        return rc;
    }
    return tcc(path,file,out,mode,NULL);
}

/* Work in the source directory even for "run other\game.rsp". Relative
 * assets then resolve next to argv[0] in the Frank ABI. */
static int build_here(const char *path,enum build_mode mode,const char **args,
                      char *msg,size_t cap) {
    char native[CAP],tmp[FSX_PATH],exe[CAP],dst[FSX_PATH];
    if (!fs_native(path,native,CAP) || !fdc_file(path)) { fdc_puts("Cannot open source"); return -1; }
    const char *name=fsx_name(native);
    const lang_t *l=lang_by_path(path);
    if (!source(path) && !(l && (l->to_c || l->gcc))) {
        fdc_puts("Use Ctrl+F9 to run a script");
        return -1;
    }
    if (mode==COMPILE && ext(name,".rsp")) { fdc_puts("Select a source or use F9 for a project"); return -1; }
    const char *suffix=mode==COMPILE ? "O" : "ELF";
    strcpy(dst,path);
    char *d=(char *)last_dot(dst);
    if (!d || d-dst+5>FSX_PATH) return -1;
    strcpy(d+1,suffix);
    if (mode!=RUN && fsx_exists(dst)) {
        int answer=ui_msg(&UI_DIALOG,"Build","Replace the existing output file?","Replace|Cancel");
        screen_user(true);
        if (answer!=0) { snprintf(msg,cap,"Build cancelled"); return 1; }
    }
    if (!reserve(dst,suffix,tmp,exe)) return -1;
    capture_t c;
    bool capture=msg && start_capture(&c,path);
    int rc=compile(path,name,mode,l,fsx_name(exe));
    if (capture) {
        stop_capture(&c,msg,cap);
        if (mode==RUN && rc && *msg) fdc_puts(msg);
    }
    if (!rc) {
        unsigned char check[4];
        int f=fdc_open(exe);
        if (f<0 || fdc_read(f,check,4)!=4 || memcmp(check,"\177ELF",4)) {
            fdc_puts("Compiler did not produce an ELF");
            rc=-1;
        }
        if (f>=0) fdc_close(f);
    }
    if (!rc && mode!=RUN) {
        rc=fs_publish(tmp,dst);
        if (!rc) {
            if (msg && !*msg) snprintf(msg,cap,"Built %s",fsx_name(dst));
            return 0;
        }
        fdc_printf("Cannot install output (%d)\n",rc);
    }
    if (!rc) rc=start(exe,args,0);
    if (S->leaves) strcpy(S->back.tmp,tmp);
    else fs_unlink(tmp);
    return rc;
}

static int execute(const char *path,const lang_t *l,enum build_mode mode,
                   const char **args,char *msg,size_t cap) {
    char tool[CAP],script[CAP];
    if (path && !fs_native(path,script,CAP)) return -1;
    if (path && (source(path) || (l && (l->gcc || l->to_c)))) {
        char cwd[FSX_PATH],dir[FSX_PATH];
        strcpy(dir,path);
        fsx_parent(dir);
        if (!fs_cwd(-1,cwd) || !fs_chdir(dir)) { fdc_puts("Cannot enter source directory"); return -1; }
        int rc=build_here(path,mode,args,msg,cap);
        if (S->leaves) strcpy(S->back.cwd,cwd);
        else if (!fs_chdir(cwd)) fdc_puts("Cannot restore working directory");
        return rc;
    }
    if (mode!=RUN) { fdc_puts("Use Ctrl+F9 to run a script"); return -1; }
    if (path && (ext(path,".elf") || ext(path,".o") || ext(path,".app"))) return start(script,args,0);
    if (!l && path && ext(path,".lua")) l=lang_by_cmd("lua");
    if (!l) { fdc_puts("No Frank language registered for this extension"); return -1; }
    if (!path && !l->repl) { fdc_printf("%s FILE [args]\n",l->id); return -1; }
    if (!interpreter(l,tool)) {
        fdc_printf("Cannot find %s in %s or PATH\n",l->elf ? l->elf : l->id,lang_dir());
        return -1;
    }
    if (path) {
        if (!fdc_file(path)) { fdc_printf("Cannot open %s\n",script); return -1; }
        *--args=script; /* callers reserve slot 0 */
    }
    return script_child(l,tool,args);
}

int dev_build(const char *path,enum build_mode mode,const char *args,char *msg,size_t cap) {
    char line[128];
    const char *v[NARGS+2];
    if (!dos_encode(args,line,sizeof line) || split(line,v+1,NARGS)<0) {
        snprintf(msg,cap,"Invalid program arguments");
        return -1;
    }
    screen_user(true);
    unsigned start=dos_yield();
    int rc=execute(path,lang_by_path(path),mode,v+1,msg,cap);
    if (mode==RUN || (rc && !*msg)) dev_wait(rc,dos_yield()-start);
    else screen_capture();
    return rc;
}

static void languages(void) {
    fdc_printf("Languages in %s\n",lang_dir());
    for (int i=0; lang_get(i); i++) {
        const lang_t *l=lang_get(i);
        char tool[CAP];
        fdc_printf("%-9s %-19s %3uK %s\n",l->id,l->ext,l->stack_kb,
               interpreter(l,tool) ? tool : "(not installed)");
    }
    fdc_puts("Stack values are requests from languages.ini. The DOS loader controls the actual stack.");
}

dev_back_t *dev_state(void) { return &S->back; }

/* After the program */
static int finish(int rc, unsigned began) {
    if (S->leaves) {
        S->back.wait=true;
        S->back.start=began;
        return LEAVES;
    }
    dev_wait(rc,dos_yield()-began);
    return DONE;
}

bool dev_back(void) {
    dev_back_t *b=&S->back;
    const spawn_t *r=fdc_result();
    if (b->wait) dev_wait(ended("the program",r,r->error),dos_yield()-b->start);
    if (*b->tmp) fs_unlink(b->tmp);
    if (*b->cwd && !fs_chdir(b->cwd)) fdc_puts("Cannot restore working directory");
    const bool waited=b->wait;
    memset(b,0,sizeof *b);
    return waited;
}

static int foreground(const char *exe, const char *const *args) {
    const unsigned began=dos_yield();
    S->last=true;
    const int rc=start(exe,args,0);
    S->last=false;
    return finish(rc,began);
}

/* FCOM receives the original command tail of ordinary commands. */
int dev_dispatch(const char *native,const char *dir) {
    for (const char *p=native; *p; ++p) if (*p=='<' || *p=='>' || *p=='|') return NOT_MINE;
    char copy[123],path[FSX_PATH],word[FSX_PATH];
    const char *v[NARGS+3];
    strcpy(copy,native);
    int n=split(copy,v+1,NARGS);
    if (n<1) return NOT_MINE;
    const char *cmd=v[1];
    bool run=!strcasecmp(cmd,"run"), edit=!strcasecmp(cmd,"edit"), view=!strcasecmp(cmd,"view") || !strcasecmp(cmd,"play");
    if (!strcasecmp(cmd,"lang") && n==1) { languages(); dev_wait(0,0); return DONE; }
    const lang_t *l=lang_by_cmd(cmd);
    static const char *const tools[]={"TCC.COM","GCC.COM","FKAS.COM"};
    for (unsigned i=0;i<sizeof tools/sizeof tools[0];i++) {
        size_t len=strlen(tools[i])-4;
        if (!strcasecmp(cmd,tools[i]) || (strlen(cmd)==len && !strncasecmp(cmd,tools[i],len))) {
            char exe[CAP];
            if (!find_tool(tools[i],exe)) return NOT_MINE;
            return foreground(exe,v+2);
        }
    }
    if (!run && !edit && !view && !l && !dev_file(cmd) && !ext(cmd,".elf") && !ext(cmd,".app")) return NOT_MINE;
    int idx=run || edit || view || l ? 2 : 1;
    const char *file=v[idx];
    if (file) {
        dos_decode(file,word);
        if (!fsx_join(dir,word,path)) {
            ui_msg(&UI_ERROR,"File","Invalid DOS file name","OK"); return DONE;
        }
        fs_real(path);
    }
    if (run && file && !last_dot(fsx_name(path))) {
        static const char *const suffix[]={".ELF",".APP",".C",".RSP",".LUA",NULL};
        for (int i=0;suffix[i];++i) {
            char candidate[FSX_PATH];
            int len=snprintf(candidate,sizeof candidate,"%s%s",word,suffix[i]);
            if (len>0 && len<(int)sizeof candidate && fsx_join(dir,candidate,path) && fsx_exists(path))
                break;
            if (!suffix[i+1]) { fdc_puts("Program not found"); dev_wait(-1,0); return DONE; }
        }
    }
    if (edit) {
        ide_edit(file ? path : NULL,dir);
        return DONE;
    }
    if (file && (view || (run && media(path)))) { dev_view(path); return DONE; }
    int rc=-1;
    const unsigned began=dos_yield();
    if (!file && !l) fdc_puts("Specify a file name");
    else {
        if (!l) l=lang_by_path(path);
        S->last=true;
        rc=execute(file ? path : NULL,l,RUN,v+idx+(file!=NULL),NULL,0);
        S->last=false;
    }
    return finish(rc,began);
}
