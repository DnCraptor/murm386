/* Frank DEV Commander for Murm386. SPDX-License-Identifier: GPL-3.0-or-later */
#include "run.h"
#include "lang.h"
#include "fs.h"
#include "screen.h"
#include "ui.h"
#include "ide.h"
#include <dos_spawn.h>
#include <dos.h>
#include <dos_mem.h>
#include <dos_yield.h>
#include <stdio.h>
#include <io.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

#define CAP DOS_SPAWN_PATH_CAP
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

static int spawn(const char *exe, const char *const *v, uint16_t env) {
    dos_spawn_result r;
    fflush(stdout);
    if (dos_spawnv_env(exe,v,env,&r)) {
        if (r.dos_error) printf("Cannot start %s (DOS error %u)\n",exe,r.dos_error);
        else printf("Invalid or oversized arguments for %s\n",exe);
        return -1;
    }
    if (r.termination_type) {
        printf("%s terminated (%u)\n",exe,r.termination_type);
        return -1;
    }
    return r.exit_code;
}

static int child(const char *exe, const char *const *args) {
    return spawn(exe,args,0);
}

/* The Frank libc supplies its own getenv. The loader consumes this
 * per-EXEC hint, leaving the parent DOS environment and argv untouched. */
static int script_child(const lang_t *l,const char *exe,const char **args) {
    if (!ext(exe,".elf")) return child(exe,args);
    unsigned kb=l->stack_kb<64 ? 64 : l->stack_kb;
    if (kb>512) { puts("Requested script stack exceeds 512 KiB"); return -1; }
    char *block=dos_alloc_low(32);
    if (!block) { puts("No memory for script environment"); return -1; }
    memset(block,0,32);
    snprintf(block,32,"FRANK_SCRIPT_KB=%u",kb);
    uint16_t seg=dos_ptr_segment(block);
    int rc=seg ? spawn(exe,args,seg) : -1;
    dos_free_low(block);
    return rc;
}

void dev_wait(int code, unsigned elapsed) {
    printf("\n[exit %d, %u.%03u s]  Press a key",code,elapsed/1000000,(elapsed/1000)%1000);
    fflush(stdout);
    screen_capture();
    kbd_key_t k;
    sys_key(&k,-1);
    putchar('\n');
    fflush(stdout);
    screen_capture();
}

static bool beside(char *out, const char *dir, const char *name) {
    int n=snprintf(out,CAP,"%s\\%s",dir,name);
    return n>0 && n<(int)CAP && !access(out,0);
}

static char bindir[CAP];
void dev_init(const char *program) {
    if (!program || dos_find_program(program,bindir)) { bindir[0]=0; return; }
    char *last=NULL;
    for (char *p=bindir;*p;p++) if (*p=='\\' || *p=='/') last=p;
    if (last) *last=0;
    else bindir[0]=0;
}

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
    if (!find_tool("FDMEDIA.COM",tool) || !dos_encode(path,file,sizeof file)) {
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

/* Normalize the supplied FRANK response file without editing it. TCC.COM
 * does not recognize # comments. A project cannot select the output name,
 * consume another response file or replace the requested build mode. */
static bool project(FILE *out,const char *name) {
    int fd = open(name,O_RDONLY|O_BINARY);
    if (fd < 0) return false;
    int len = filelength(fd);
    char *text = len>0 && len<=RSP_LIMIT ? malloc(len+1) : NULL;
    bool ok = text && read(fd,text,len)==len && !memchr(text,0,len);
    close(fd);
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
            printf("Unsupported project argument %s\n",arg);
            ok=false;
            break;
        }
        if (fputc('"',out)<0) ok=false;
        for (; ok && *arg; arg++) {
            if (*arg=='\\' && fputc('\\',out)<0) ok=false;
            if (fputc(*arg,out)<0) ok=false;
        }
        if (fputs("\"\n",out)<0) ok=false;
    }
    free(text);
    return ok;
}

static bool reserve(const char *near, const char *suffix, char *path, char *native) {
    int fd;
    if (fs_temp(near,path,suffix,&fd)) {
        printf("Cannot create .%s in the source directory\n",suffix);
        path[0]=0;
        return false;
    }
    if (close(fd) || !dos_encode(path,native,CAP)) {
        fs_unlink(path);
        path[0]=0;
        return false;
    }
    return true;
}

static int tcc(const char *path,const char *input,const char *output,enum build_mode mode,const char *extra) {
    char tool[CAP],inc[CAP],rsp[FSX_PATH],file[CAP],at[CAP+1];
    if (!find_tool("TCC.COM",tool)) { puts("TCC.COM not found on PATH"); return -1; }
    if (!headers(tool,inc)) { puts("Cannot find FK.H. Set GCC_INCLUDE to the Frank headers directory."); return -1; }
    if (!reserve(path,"RSP",rsp,file)) return -1;
    FILE *out = fopen(file,"wb");
    int rc=-1;
    if (out) {
        bool ok = fprintf(out,"-nostdinc -nostdlib -D__FRANKDEV__ -D__RP2350__ -I\"%s\"\n%s\n",
                          inc,mode==COMPILE ? "-c" : "-r -static -Wl,-d")>0;
        if (extra && fprintf(out,"%s\n",extra)<0) ok=false;
        if (ext(input,".rsp")) ok=ok && project(out,input);
        else if (fprintf(out,"\"%s\"\n",input)<0) ok=false;
        if (fprintf(out,"-o \"%s\"\n",output)<0) ok=false;
        if (fclose(out)) ok=false;
        if (ok) {
            snprintf(at,sizeof at,"@%s",fsx_name(file));
            const char *av[]={at,NULL};
            rc=child(tool,av);
        } else puts("Cannot prepare TCC response file");
    } else puts("Cannot open TCC response file");
    fs_unlink(rsp);
    return rc;
}

/* Save both DOS handles before redirecting compiler messages. The program
 * itself always inherits the original handles, including on a failed build. */
static int handle(unsigned ah,int from,int to) {
    union REGS r={0};
    r.h.ah=ah; r.w.bx=from; r.w.cx=to;
    int386(0x21,&r,&r);
    return r.x.cflag ? -1 : r.w.ax;
}
typedef struct { int file, out, err; char path[FSX_PATH]; } capture_t;
static void stop_capture(capture_t *c,char *messages,size_t cap) {
    fflush(stdout);
    fflush(stderr);
    if (c->out>=0) { handle(0x46,c->out,1); close(c->out); }
    if (c->err>=0) { handle(0x46,c->err,2); close(c->err); }
    if (c->file>=0) {
        if (messages && cap && lseek(c->file,0,0)==0) {
            int n=read(c->file,messages,cap-1);
            if (n>=0) messages[n]=0;
        }
        close(c->file);
        fs_unlink(c->path);
    }
}
static bool start_capture(capture_t *c,const char *near) {
    c->file=c->out=c->err=-1;
    fflush(stdout);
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
        if (!find_tool("FKAS.COM",tool)) { puts("FKAS.COM not found"); return -1; }
        const char *av[]={"--standalone",file,"-o",out,NULL};
        return child(tool,av+(mode==COMPILE));
    }
    if (l && l->to_c) {
        if (!interpreter(l,tool)) { printf("Missing translator %s\n",l->elf ? l->elf : l->id); return -1; }
        char tmp[FSX_PATH],native[CAP],script[CAP];
        if (!dos_encode(path,script,sizeof script) || !reserve(path,"C",tmp,native)) return -1;
        const char *av[]={script,native,NULL};
        int rc=script_child(l,tool,av);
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
    if (!dos_encode(path,native,CAP) || access(native,0)) { puts("Cannot open source"); return -1; }
    const char *name=fsx_name(native);
    const lang_t *l=lang_by_path(native);
    if (!source(native) && !(l && (l->to_c || l->gcc))) {
        puts("Use Ctrl+F9 to run a script");
        return -1;
    }
    if (mode==COMPILE && ext(name,".rsp")) { puts("Select a source or use F9 for a project"); return -1; }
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
        if (mode==RUN && rc && *msg) puts(msg);
    }
    if (!rc) {
        unsigned char check[4];
        int f=open(exe,O_RDONLY|O_BINARY);
        if (f<0 || read(f,check,4)!=4 || memcmp(check,"\177ELF",4)) {
            puts("Compiler did not produce an ELF");
            rc=-1;
        }
        if (f>=0) close(f);
    }
    if (!rc && mode!=RUN) {
        rc=fs_publish(tmp,dst);
        if (!rc) {
            if (msg && !*msg) snprintf(msg,cap,"Built %s",fsx_name(dst));
            return 0;
        }
        printf("Cannot install output (%d)\n",rc);
    }
    if (!rc) rc=child(exe,args);
    fs_unlink(tmp);
    return rc;
}

static int execute(const char *path,const lang_t *l,enum build_mode mode,
                   const char **args,char *msg,size_t cap) {
    char tool[CAP],script[CAP];
    if (path && !dos_encode(path,script,CAP)) return -1;
    if (path && (source(path) || (l && (l->gcc || l->to_c)))) {
        char cwd[FSX_PATH],dir[FSX_PATH];
        strcpy(dir,path);
        fsx_parent(dir);
        if (!fs_cwd(-1,cwd) || !fs_chdir(dir)) { puts("Cannot enter source directory"); return -1; }
        int rc=build_here(path,mode,args,msg,cap);
        if (!fs_chdir(cwd)) puts("Cannot restore working directory");
        return rc;
    }
    if (mode!=RUN) { puts("Use Ctrl+F9 to run a script"); return -1; }
    if (path && (ext(path,".elf") || ext(path,".o") || ext(path,".app"))) return child(script,args);
    if (!l && path && ext(path,".lua")) l=lang_by_cmd("lua");
    if (!l) { puts("No Frank language registered for this extension"); return -1; }
    if (!path && !l->repl) { printf("%s FILE [args]\n",l->id); return -1; }
    if (!interpreter(l,tool)) {
        printf("Cannot find %s in %s or PATH\n",l->elf ? l->elf : l->id,lang_dir());
        return -1;
    }
    if (path) {
        if (access(script,0)) { printf("Cannot open %s\n",script); return -1; }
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
    printf("Languages in %s\n",lang_dir());
    for (int i=0; lang_get(i); i++) {
        const lang_t *l=lang_get(i);
        char tool[CAP];
        printf("%-9s %-19s %3uK %s\n",l->id,l->ext,l->stack_kb,
               interpreter(l,tool) ? tool : "(not installed)");
    }
    puts("Stack values are requests from languages.ini. The DOS loader controls the actual stack.");
}

/* Return false for ordinary commands. FCOM receives their original command tail. */
bool dev_dispatch(const char *native,const char *dir) {
    for (const char *p=native; *p; ++p) if (*p=='<' || *p=='>' || *p=='|') return false;
    char copy[123],path[FSX_PATH],word[FSX_PATH];
    const char *v[NARGS+3];
    strcpy(copy,native);
    int n=split(copy,v+1,NARGS);
    if (n<1) return false;
    const char *cmd=v[1];
    bool run=!strcasecmp(cmd,"run"), edit=!strcasecmp(cmd,"edit"), view=!strcasecmp(cmd,"view") || !strcasecmp(cmd,"play");
    if (!strcasecmp(cmd,"lang") && n==1) { languages(); dev_wait(0,0); return true; }
    const lang_t *l=lang_by_cmd(cmd);
    static const char *const tools[]={"TCC.COM","GCC.COM","FKAS.COM"};
    for (unsigned i=0;i<sizeof tools/sizeof tools[0];i++) {
        size_t len=strlen(tools[i])-4;
        if (!strcasecmp(cmd,tools[i]) || (strlen(cmd)==len && !strncasecmp(cmd,tools[i],len))) {
            char exe[CAP];
            if (!find_tool(tools[i],exe)) return false;
            unsigned start=dos_yield();
            int rc=child(exe,v+2);
            dev_wait(rc,dos_yield()-start);
            return true;
        }
    }
    if (!run && !edit && !view && !l && !dev_file(cmd) && !ext(cmd,".elf") && !ext(cmd,".app")) return false;
    int idx=run || edit || view || l ? 2 : 1;
    const char *file=v[idx];
    if (file) {
        dos_decode(file,word);
        if (!fsx_join(dir,word,path)) {
            ui_msg(&UI_ERROR,"File","Invalid DOS file name","OK"); return true;
        }
    }
    if (run && file && !last_dot(fsx_name(path))) {
        static const char *const suffix[]={".ELF",".APP",".C",".RSP",".LUA",NULL};
        for (int i=0;suffix[i];++i) {
            char candidate[FSX_PATH];
            int len=snprintf(candidate,sizeof candidate,"%s%s",word,suffix[i]);
            if (len>0 && len<(int)sizeof candidate && fsx_join(dir,candidate,path) && fsx_exists(path))
                break;
            if (!suffix[i+1]) { puts("Program not found"); dev_wait(-1,0); return true; }
        }
    }
    if (edit) {
        ide_edit(file ? path : NULL,dir);
        return true;
    }
    if (file && (view || (run && media(path)))) { dev_view(path); return true; }
    int rc=-1;
    unsigned start=dos_yield();
    if (!file && !l) puts("Specify a file name");
    else {
        if (!l) l=lang_by_path(path);
        rc=execute(file ? path : NULL,l,RUN,v+idx+(file!=NULL),NULL,0);
    }
    dev_wait(rc,dos_yield()-start);
    return true;
}
